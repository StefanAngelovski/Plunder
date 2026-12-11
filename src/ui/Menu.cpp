#include "Menu.h"
#include <algorithm>
#include "Components.h"
#include "Effects.h"
#include "Layout.h"
#include "LayoutMath.h"
#include "Tokens.h"
#include "Type.h"
#include "../app/ControllerButtons.h"
#include "../utils/include/Theme.h"
#include "../utils/include/Touch.h"

namespace ui {
using namespace UiUtils;

namespace {
constexpr int kTouchPanel = GuideMenu::kTouchScrim - 1;   // taps on the panel's empty parts do nothing

struct PanelSizes { int w, itemH, pad, logo, gap; };

PanelSizes sizesFor(SizeClass cls) {
    switch (cls) {
        case SizeClass::Compact: return {280, 44, 18, 36, 4};
        case SizeClass::TV: return {380, 68, 30, 56, 8};
        case SizeClass::Portrait: return {std::min(340, SCREEN_W - 56), 56, 20, 40, 6};   // most of 420 units
        default: return {300, 54, 24, 44, 6};
    }
}

const ThemeColors& T() { return Theme::getInstance().colors(); }
}  // namespace

void GuideMenu::draw(SDL_Renderer* r) {
    const LayoutInfo& L = Layout();
    const PanelSizes s = sizesFor(L.cls);
    const SDL_Color accent = T().accentPrimary, hi = T().textPrimary;
    const SDL_Color soft = WithAlpha(hi, 173), lo = Mix(T().textSecondary, hi, 0.45f);
    const bool fx = EffectsOn(), showFocus = !TouchMode();

    // Scrim over the screen below, stronger without the blur the mockup has.
    DrawScrim(r, fx ? 150 : 190);
    Touch::Block();
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, kTouchScrim);

    const SDL_Rect panel{0, 0, s.w, SCREEN_H};
    if (fx) DrawShadow(r, SDL_Rect{panel.x - 40, panel.y, panel.w + 40, panel.h}, 0, 40, 150, 0);
    FillRoundedRect(r, panel, 0, WithAlpha(T().cardBackground, 245));
    FillRoundedRect(r, SDL_Rect{panel.w - 1, 0, 1, SCREEN_H}, 0, WithAlpha(hi, 24));
    Touch::AddItem(panel, kTouchPanel);

    // Header: the logo tile, "Plunder" and the downloads status.
    const int x = s.pad, w = panel.w - 2 * s.pad;
    int y = s.pad + (L.cls == SizeClass::Portrait ? 8 : 4);
    FillRoundedRect(r, SDL_Rect{x, y, s.logo, s.logo}, s.logo * 14 / 44,
                    Mix(accent, SDL_Color{255, 255, 255, 255}, 0.12f));
    TTF_Font* logoF = GetFont(s.logo / 2, Weight::ExtraBold);
    const SDL_Color ink{4, 32, 28, 255};
    DrawText(r, logoF, "P", x + (s.logo - TextWidth(logoF, "P")) / 2, y + (s.logo - TextHeight(logoF)) / 2, ink);
    TTF_Font* nameF = GetFont(SpecFor(Style::Heading, L.cls).size - 3, Weight::ExtraBold);
    TTF_Font* capF = Font(Style::Caption);
    const std::string status = status_ ? status_() : "";
    const int tx = x + s.logo + 12, tw = w - s.logo - 12;
    const int blockH = TextHeight(nameF) + (status.empty() ? 0 : TextHeight(capF) + 2);
    int ty = y + (s.logo - blockH) / 2;
    DrawText(r, nameF, Ellipsize(nameF, "Plunder", tw), tx, ty, hi);
    if (!status.empty()) DrawText(r, capF, Ellipsize(capF, status, tw), tx, ty + TextHeight(nameF) + 2, lo);
    y += s.logo + (L.cls == SizeClass::Compact ? 14 : 20);

    // Footer: the explanation (when there is room) and the A / B hints.
    const int d = Kit().glyph;
    const int footY = SCREEN_H - s.pad - d;   // top of the hint row
    TTF_Font* hintF = Font(Style::Label);
    std::vector<std::string> note;
    if (L.cls != SizeClass::Compact)
        note = WrapText(capF, "Opens with the Guide button (Xbox, PlayStation or Home button), Esc on a keyboard, or a swipe from the left edge.", w);
    int noteH = (int)note.size() * (TextHeight(capF) + 3);
    const int count = (int)items_.size();

    // Items: as tall as the room allows, up to the class's size; the note goes first when short.
    const int room = footY - y - 12;
    int itemH = s.itemH;
    if (count > 0 && count * (itemH + s.gap) > room - noteH) { note.clear(); noteH = 0; }
    if (count > 0) itemH = std::max(32, std::min(itemH, (room - (note.empty() ? 0 : noteH)) / count - s.gap));
    const int iconSize = itemH * 22 / 54 + 4;
    TTF_Font* itemF = GetFont(SpecFor(Style::Body, L.cls).size + 1, Weight::SemiBold);
    for (int i = 0; i < count; ++i) {
        const MenuItem& it = items_[i];
        const SDL_Rect row{x, y, w, itemH};
        const bool foc = showFocus && i == focus_;
        const int rad = itemH * 14 / 54;
        if (foc) {
            if (fx) DrawGlow(r, row, rad, 24, WithAlpha(accent, 100));
            FillRoundedRect(r, row, rad, WithAlpha(accent, 41));
            StrokeRoundedRect(r, row, rad, 1, WithAlpha(accent, 178));
        }
        const SDL_Color fg = foc ? hi : soft;
        const int ix = row.x + 16 + iconSize / 2;
        DrawIcon(r, it.icon, ix, row.y + itemH / 2, iconSize, foc ? Mix(accent, hi, 0.4f) : fg);
        int right = row.x + row.w - 12;
        const std::string badge = it.badge ? it.badge() : "";
        if (!badge.empty()) {
            TTF_Font* bf = GetFont(SpecFor(Style::Caption, L.cls).size, Weight::Bold);
            const int bh = TextHeight(bf) + 6, bw = std::max(bh, TextWidth(bf, badge) + 18);
            const SDL_Rect pill{right - bw, row.y + (itemH - bh) / 2, bw, bh};
            FillRoundedRect(r, pill, bh / 2, WithAlpha(accent, 46));
            DrawText(r, bf, badge, pill.x + (bw - TextWidth(bf, badge)) / 2, pill.y + (bh - TextHeight(bf)) / 2, Mix(accent, hi, 0.4f));
            right = pill.x - 8;
        }
        const int lx = row.x + 16 + iconSize + 14;
        DrawText(r, itemF, Ellipsize(itemF, it.label, right - lx), lx, row.y + (itemH - TextHeight(itemF)) / 2, fg);
        Touch::AddItem(row, kTouchItem + i);
        y += itemH + s.gap;
    }

    int ny = footY - 12 - noteH;
    for (const auto& line : note) { DrawText(r, capF, line, x, ny, lo); ny += TextHeight(capF) + 3; }
    // A Go, B Close (tappable hints would only duplicate the items and the scrim; hidden with a finger).
    if (!TouchMode()) {
        const int cy = footY + d / 2;
        int hx = x;
        for (const char* h : {"A", "B"}) {
            const std::string label = h[0] == 'A' ? "Go" : "Close";
            DrawHintGlyph(r, h, hx, cy, d);
            hx += d + d / 3;
            hx += DrawText(r, hintF, label, hx, cy - TextHeight(hintF) / 2, soft) + d * 2 / 3;
        }
    }
}

int GuideMenu::handleButton(int button) {
    if (!open_) return -1;
    if (button == BUTTON_DPAD_UP) focus_ = MenuStep(focus_, (int)items_.size(), -1);
    else if (button == BUTTON_DPAD_DOWN) focus_ = MenuStep(focus_, (int)items_.size(), 1);
    else if (button == BUTTON_A) return items_.empty() ? -1 : ClampFocus(focus_, (int)items_.size());
    else if (button == BUTTON_B || button == BUTTON_GUIDE) close();
    return -1;
}

int GuideMenu::handleTap(int id) {
    if (!open_) return -1;
    if (id == kTouchScrim) { close(); return -1; }
    const int i = id - kTouchItem;
    if (i >= 0 && i < (int)items_.size()) { focus_ = i; return i; }
    return -1;
}

}  // namespace ui
