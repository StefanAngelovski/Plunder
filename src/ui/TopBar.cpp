#include "TopBar.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include "Components.h"
#include "Logo.h"
#include "Layout.h"
#include "LayoutMath.h"
#include "Tokens.h"
#include "Type.h"
#include "../utils/include/Theme.h"
#include "../utils/include/Touch.h"

namespace ui {
using namespace UiUtils;

int TopBarHeight() { return Layout().topBarH; }

namespace {
std::string clockNow() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    return buf;
}

// The mouse in canvas units (the bar is drawn with the whole window as the viewport), or {-1, -1}.
SDL_Point mouseAt(SDL_Renderer* r) {
    if (!SDL_GetMouseFocus()) return {-1, -1};   // the pointer is outside the window
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    float sx = 1, sy = 1;
    SDL_Rect vp{0, 0, 0, 0};
    SDL_RenderGetScale(r, &sx, &sy);
    SDL_RenderGetViewport(r, &vp);
    return {(int)(mx / std::max(0.01f, sx)) - vp.x, (int)(my / std::max(0.01f, sy)) - vp.y};
}
}  // namespace

void TopBar::focus(int menuItem) {
    focus_ = 0;
    for (int s = 0; s < slots(); ++s)
        if (s < (int)tabs_.size() ? tabs_[s].menuIndex == menuItem : buttons_[s - tabs_.size()] == menuItem) focus_ = s;
}

void TopBar::step(int delta) { focus_ = TopBarStep(focus_, delta, slots()); }

int TopBar::focusedItem() const {
    if (focus_ < 0 || focus_ >= slots()) return -1;
    return focus_ < (int)tabs_.size() ? tabs_[focus_].menuIndex : buttons_[focus_ - tabs_.size()];
}

void TopBar::draw(SDL_Renderer* r, const std::vector<MenuItem>& items, int active) {
    const int h = TopBarHeight();
    if (h <= 0 || tabs_.empty()) return;
    const ThemeColors& T = Theme::getInstance().colors();
    const SDL_Color accent = T.accentPrimary, onAccent{4, 32, 28, 255};
    const SDL_Color idle = Mix(T.textSecondary, T.textPrimary, 0.45f);
    const int W = SCREEN_W, M = Layout().marginX, cy = h / 2;
    const SDL_Point mouse = mouseAt(r);
    auto hovered = [&](const SDL_Rect& b) { return SDL_PointInRect(&mouse, &b); };

    // The bar: the page colour, darker, with a hairline under it (the desktop Home mockup).
    FillRoundedRect(r, SDL_Rect{0, 0, W, h}, 0, Mix(T.background, SDL_Color{0, 0, 0, 255}, 0.55f));
    FillRoundedRect(r, SDL_Rect{0, h - 1, W, 1}, 0, WithAlpha(T.textPrimary, 22));

    // Sizes, then what fits (PlanTopBar): tab names, then the wordmark.
    TTF_Font* tf = Font(Style::Label, Weight::SemiBold);
    TTF_Font* wf = Font(Style::Subheading, Weight::Bold);
    const int pillH = h * 40 / 60, iconSz = pillH / 2, padX = pillH * 2 / 5, tabGap = 4, btnD = pillH;
    const int badgeSz = h * 34 / 60, wordmarkW = 10 + TextWidth(wf, "Plunder");
    const std::string status = status_ ? status_() : "";
    const std::string clock = clockNow();
    TTF_Font* cf = Font(Style::Label);
    const int statusW = status.empty() ? 0 : PillWidth(status, accent);
    int rightW = TextWidth(cf, clock) + space::s3 + (int)buttons_.size() * (btnD + space::s2);
    if (statusW) rightW += statusW + space::s2;
    std::vector<int> labelW(tabs_.size(), 0);
    int labelled = 0, iconOnly = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        const int mi = tabs_[i].menuIndex;
        const std::string badge = mi >= 0 && mi < (int)items.size() && items[mi].badge ? items[mi].badge() : "";
        const int badgeW = badge.empty() ? 0 : 8 + std::max(20, TextWidth(Font(Style::Caption, Weight::Bold), badge) + 10);
        labelW[i] = TextWidth(tf, tabs_[i].label);
        labelled += padX + iconSz + 8 + labelW[i] + badgeW + padX + tabGap;
        iconOnly += pillH + badgeW + tabGap;
    }
    const int fixedW = 2 * M + badgeSz + space::s4 + space::s4 + rightW;
    const TopBarPlan plan = PlanTopBar(W, fixedW, labelled, iconOnly, wordmarkW);

    // Left: the badge and the wordmark.
    int x = M;
    const SDL_Rect logo{x, cy - badgeSz / 2, badgeSz, badgeSz};
    DrawLogo(r, logo);
    x += badgeSz;
    if (plan.wordmark) {
        DrawText(r, wf, "Plunder", x + 10, cy - TextHeight(wf) / 2, T.textPrimary);
        x += wordmarkW;
    }
    x += space::s4;

    // The tabs: an icon and the name, the current one lit; Downloads carries its count.
    for (size_t i = 0; i < tabs_.size() && (int)i < kMaxTabs; ++i) {
        const int mi = tabs_[i].menuIndex;
        if (mi < 0 || mi >= (int)items.size()) continue;
        const MenuItem& it = items[mi];
        const std::string badge = it.badge ? it.badge() : "";
        TTF_Font* bf = Font(Style::Caption, Weight::Bold);
        const int bh = std::max(20, TextHeight(bf) + 4), bw = badge.empty() ? 0 : std::max(bh, TextWidth(bf, badge) + 10);
        const int w = plan.labels ? padX + iconSz + 8 + labelW[i] + (bw ? 8 + bw : 0) + padX : pillH + (bw ? 8 + bw : 0);
        const SDL_Rect b{x, cy - pillH / 2, w, pillH};
        const bool on = mi == active;
        const SDL_Color c = on ? accent : hovered(b) ? T.textPrimary : idle;
        if (on) FillRoundedRect(r, b, pillH / 2, WithAlpha(accent, 46));
        else if (hovered(b)) FillRoundedRect(r, b, pillH / 2, WithAlpha(T.textPrimary, 16));
        int cx = plan.labels ? b.x + padX + iconSz / 2 : b.x + pillH / 2;
        DrawIcon(r, it.icon, cx, cy, iconSz, c);
        int after = cx + iconSz / 2;
        if (plan.labels) {
            DrawText(r, tf, tabs_[i].label, after + 8, cy - TextHeight(tf) / 2, c);
            after += 8 + labelW[i];
        }
        if (bw) {
            const SDL_Rect pill{after + 8, cy - bh / 2, bw, bh};
            FillRoundedRect(r, pill, bh / 2, accent);
            DrawText(r, bf, badge, pill.x + (bw - TextWidth(bf, badge)) / 2, pill.y + (bh - TextHeight(bf)) / 2, onAccent);
        }
        if (focus_ == (int)i) DrawFocusRing(r, b, pillH / 2, accent, 2, 2);
        Touch::AddItem(SDL_Rect{b.x, 0, b.w, h}, kTouchTab + (int)i);
        x += w + tabGap;
    }

    // Right, from the edge: the round buttons (Settings, Exit), the status pill, the clock.
    int right = W - M;
    for (int k = (int)buttons_.size() - 1; k >= 0; --k) {
        const int mi = buttons_[k];
        if (mi < 0 || mi >= (int)items.size()) continue;
        const SDL_Rect b{right - btnD, cy - btnD / 2, btnD, btnD};
        const bool on = mi == active;
        FillCircle(r, b.x + btnD / 2, cy, btnD / 2, on ? WithAlpha(accent, 46) : WithAlpha(T.textPrimary, hovered(b) ? 34 : 18));
        DrawIcon(r, items[mi].icon, b.x + btnD / 2, cy, iconSz, on ? accent : T.textPrimary);
        if (focus_ == (int)tabs_.size() + k) DrawFocusRing(r, b, btnD / 2, accent, 2, 2);
        Touch::AddItem(SDL_Rect{b.x - 4, 0, btnD + 8, h}, kTouchTab + (int)tabs_.size() + k);
        right = b.x - space::s2;
    }
    if (statusW) {
        const SDL_Rect pr = Pill(r, right - statusW, cy - Kit().pillH / 2, status, accent);
        Touch::AddItem(SDL_Rect{pr.x - 4, 0, pr.w + 8, h}, kTouchStatus);
        right = pr.x - space::s3;
    } else {
        right -= space::s2;
    }
    DrawText(r, cf, clock, right - TextWidth(cf, clock), cy - TextHeight(cf) / 2, Mix(T.textSecondary, T.textPrimary, 0.3f));
}

int TopBar::handleTap(int id) const {
    if (TopBarHeight() <= 0) return -1;
    if (id == kTouchStatus) return statusItem_;
    const int i = id - kTouchTab;
    if (i < 0 || i >= kMaxTabs) return -1;
    if (i < (int)tabs_.size()) return tabs_[i].menuIndex;
    const int k = i - (int)tabs_.size();
    return k < (int)buttons_.size() ? buttons_[k] : -1;
}

}  // namespace ui
