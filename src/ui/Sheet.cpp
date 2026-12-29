#include "Sheet.h"
#include <algorithm>
#include <cmath>
#include "Components.h"
#include "Layout.h"
#include "LayoutMath.h"
#include "Tokens.h"
#include "Type.h"
#include "../utils/include/Theme.h"
#include "../utils/include/Touch.h"
#include "../utils/include/UiUtils.h"

namespace ui {
using namespace UiUtils;

namespace {
const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
bool portrait() { return Layout().cls == SizeClass::Portrait; }
int pad() { return SheetPad(); }
int headH(const std::string& subtitle) {
    int h = TextHeight(Font(Style::Heading));
    if (!subtitle.empty()) h += space::s1 + TextHeight(Font(Style::Caption));
    return h + space::s4;
}
// A field row's label column: the label's width, kept to at most 40% of the row.
int labelW(const std::string& label, int rowW) {
    return std::min(TextWidth(Font(Style::Body, Weight::Bold), label), rowW * 2 / 5);
}
}  // namespace

int SheetPad() {
    const SizeClass c = Layout().cls;
    return c == SizeClass::Compact || c == SizeClass::Portrait ? space::s5 : space::s6;
}

SDL_Rect SheetPanel(const std::string& subtitle, int contentH, int lift) {
    const LayoutInfo& L = Layout();
    const int p = pad();
    const int top = kOverlayPillBottom + space::s2;   // below the downloads pill (a tall sheet ran under it)
    const int bottom = std::max(top, SCREEN_H - L.footerH - std::max(0, lift));
    const int w = portrait() ? SCREEN_W : std::min(SCREEN_W - 2 * L.marginX, L.cls == SizeClass::TV ? 860 : 680);
    const int h = std::min(bottom - top, p + headH(subtitle) + std::max(0, contentH) + p);
    // Landscape: centred over the area above the footer; Portrait: resting on the footer.
    const int y = portrait() ? bottom - h : std::max(top, top + (bottom - top - h) / 2);
    return SDL_Rect{(SCREEN_W - w) / 2, y, w, h};
}

SDL_Rect Sheet(SDL_Renderer* r, const std::string& title, const std::string& subtitle, int contentH, int outsideTouchId,
               int panelTouchId, int lift) {
    const LayoutInfo& L = Layout();
    DrawScrim(r);
    Touch::Block();
    if (outsideTouchId >= 0) Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, outsideTouchId);
    const SDL_Rect panel = SheetPanel(subtitle, contentH, lift);
    const int rad = radius::xl;
    if (portrait() && lift <= 0) {
        // A bottom sheet: square bottom corners, cut where the footer starts.
        ClipTo(r, SDL_Rect{0, panel.y - space::s6, SCREEN_W, panel.h + space::s6}, SDL_Rect{0, 0, SCREEN_W, SCREEN_H - L.footerH});
        DrawPanel(r, SDL_Rect{panel.x, panel.y, panel.w, panel.h + rad}, rad);
        SDL_RenderSetClipRect(r, nullptr);
    } else {
        DrawPanel(r, panel, rad);
    }
    if (panelTouchId >= 0) Touch::AddItem(panel, panelTouchId);
    const int p = pad();
    TTF_Font* tf = Font(Style::Heading);
    int y = panel.y + p;
    DrawText(r, tf, Ellipsize(tf, title, panel.w - 2 * p), panel.x + p, y, T().textPrimary);
    y += TextHeight(tf);
    if (!subtitle.empty()) {
        TTF_Font* sf = Font(Style::Caption);
        DrawText(r, sf, Ellipsize(sf, subtitle, panel.w - 2 * p), panel.x + p, y + space::s1, lo());
        y += space::s1 + TextHeight(sf);
    }
    y += space::s4;
    return SDL_Rect{panel.x + p, y, panel.w - 2 * p, std::max(0, panel.y + panel.h - p - y)};
}

int SheetRowHeight() { return Kit().buttonH; }
int SheetRowGap() { return space::s2; }
int SheetRowsHeight(int rows) { return rows <= 0 ? 0 : rows * (SheetRowHeight() + SheetRowGap()) - SheetRowGap(); }

void SheetField(SDL_Renderer* r, SDL_Rect row, const std::string& label, const std::string& value, bool focused,
                int touchId, FieldEnd end, bool placeholder) {
    const int inset = ListRowTextInset(row.h);
    const int lw = labelW(label, row.w);
    // The row's own title is the label; the value takes the rest of the row.
    const int trailing = std::max(0, row.w - 2 * inset - lw - space::s4);
    ListRow(r, row, nullptr, label, "", {}, -1, focused, touchId, "", trailing);
    TTF_Font* vf = Font(Style::Body);
    const int chevron = end == FieldEnd::Chevron ? row.h * 2 / 5 : 0;
    const int right = row.x + row.w - inset - (chevron ? chevron + space::s1 : 0);
    const int maxW = std::max(0, trailing - (chevron ? chevron + space::s1 : 0));
    const std::string shown = Ellipsize(vf, value, maxW);
    const int vw = TextWidth(vf, shown);
    const int vy = row.y + (row.h - TextHeight(vf)) / 2;
    DrawText(r, vf, shown, right - vw, vy, placeholder ? lo() : T().textPrimary);
    if (chevron) DrawIcon(r, Icon::ChevronRight, row.x + row.w - inset - chevron / 2, row.y + row.h / 2, chevron, lo());
    if (end == FieldEnd::Caret && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{right + 2, row.y + row.h / 4, 2, row.h / 2}, 0, T().accentPrimary);
}

bool SheetSegmentedFits(const std::string& label, const std::vector<std::string>& options, int rowW) {
    if (options.size() < 2 || options.size() > 4) return false;
    const int inset = ListRowTextInset(SheetRowHeight());
    return SegmentedWidth(options) <= rowW - 2 * inset - labelW(label, rowW) - space::s4;
}

void SheetSegmented(SDL_Renderer* r, SDL_Rect row, const std::string& label, const std::vector<std::string>& options,
                    int selected, bool focused, int touchIdBase) {
    const int inset = ListRowTextInset(row.h);
    const int sw = SegmentedWidth(options);
    // The row lights up when focused; Left / Right move the selection itself.
    ListRow(r, row, nullptr, label, "", {}, -1, focused, -1, "", std::max(0, row.w - 2 * inset - labelW(label, row.w) - space::s4));
    Segmented(r, row.x + row.w - inset / 2 - sw, row.y + (row.h - Kit().segmentedH) / 2, options, selected, false, -1,
              touchIdBase);
}

int SheetOptionsHeight(int count, int maxRows) { return SheetRowsHeight(std::max(1, std::min(count, maxRows))); }

bool SheetScroll::scrollBy(int dyPixels) {
    // Kept within the last drawn range (the next draw clamps it too: before the first draw
    // the range isn't known yet).
    offset = std::max(0.0f, offset - (float)dyPixels);
    if (maxScroll > 0.0f) offset = std::min(offset, maxScroll);
    reveal = false;
    dragged = true;
    return true;
}

bool SheetScroll::scrollToFraction(float fraction) {
    if (maxScroll <= 0.0f) return false;
    offset = std::max(0.0f, std::min(1.0f, fraction)) * maxScroll;
    reveal = false;
    dragged = true;
    return true;
}

int SheetScrollbarW() { return space::s4; }

void SheetList(SDL_Renderer* r, SDL_Rect area, int count, int rowH, int& cursor, SheetScroll& scroll,
               const std::function<void(int index, SDL_Rect row, bool whole)>& drawRow) {
    const int gap = SheetRowGap(), step = rowH + gap;
    const ListWindow w = ListWindowFor(count, rowH, gap, area.h, scroll.offset, cursor, scroll.reveal && cursor >= 0);
    scroll.offset = w.offset;
    scroll.maxScroll = w.maxScroll;
    scroll.reveal = false;
    if (scroll.dragged && cursor >= 0) cursor = KeepInWindow(cursor, w);
    scroll.dragged = false;
    const bool bar = w.maxScroll > 0.0f;
    const int rowW = area.w - (bar ? SheetScrollbarW() : 0);
    // The focus ring's glow may spill sideways; rows are cut at the area's top and bottom only.
    const SDL_Rect clip{area.x - space::s3, area.y, area.w + 2 * space::s3, area.h};
    const int off = (int)std::lround(w.offset);
    for (int i = w.first; i <= w.last; ++i) {
        const SDL_Rect row{area.x, area.y + i * step - off, rowW, rowH};
        const bool whole = row.y >= area.y && row.y + row.h <= area.y + area.h;
        ClipTo(r, clip, clip);
        drawRow(i, row, whole);
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (bar) {
        const SDL_Rect track{area.x + area.w - space::s2, area.y, space::s2, area.h};
        const int contentH = count * step - gap;
        DrawScrollbar(r, track.x, track.y, track.h, (float)area.h / std::max(1, contentH), w.offset / w.maxScroll);
        Touch::AddScrollbar(track);
    }
}

void SheetOptions(SDL_Renderer* r, SDL_Rect area, const std::vector<std::string>& options, int& cursor, int chosen,
                  int touchIdBase, SheetScroll& scroll) {
    const int rowH = SheetRowHeight();
    TTF_Font* vf = Font(Style::Body);
    SheetList(r, area, (int)options.size(), rowH, cursor, scroll, [&](int idx, SDL_Rect row, bool whole) {
        const bool on = idx == chosen;
        const int check = on ? rowH * 2 / 5 : 0;
        const int id = touchIdBase >= 0 ? touchIdBase + idx : -1;
        ListRow(r, row, nullptr, "", "", {}, -1, idx == cursor, whole ? id : -1, "");
        if (!whole && id >= 0) TouchIn(row, area, id);
        const int inset = ListRowTextInset(rowH);
        const int textW = row.w - 2 * inset - (check ? check + space::s2 : 0);
        DrawText(r, vf, Ellipsize(vf, options[idx], textW), row.x + inset, row.y + (rowH - TextHeight(vf)) / 2,
                 on || idx == cursor ? T().textPrimary : lo());
        if (check) DrawIcon(r, Icon::Check, row.x + row.w - inset - check / 2, row.y + rowH / 2, check, T().accentPrimary);
    });
}

}  // namespace ui
