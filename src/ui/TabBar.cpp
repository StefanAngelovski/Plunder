#include "TabBar.h"
#include <algorithm>
#include "Components.h"
#include "Layout.h"
#include "Tokens.h"
#include "Type.h"
#include "../utils/include/Theme.h"
#include "../utils/include/Touch.h"

namespace ui {
using namespace UiUtils;

int TabBarHeight() { return Layout().tabBarH; }

void TabBar::draw(SDL_Renderer* r, const std::vector<MenuItem>& items, int active) {
    const int h = TabBarHeight();
    if (h <= 0 || tabs_.empty()) return;
    const ThemeColors& T = Theme::getInstance().colors();
    const SDL_Color accent = T.accentPrimary;
    const SDL_Color idle = Mix(T.textSecondary, T.textPrimary, 0.25f);

    // The bar: the page colour at 88% with a hairline on top (HomePhone mockup). The bottom 18
    // units are padding above the system gesture area.
    const SDL_Rect bar{0, SCREEN_H - h, SCREEN_W, h};
    FillRoundedRect(r, bar, 0, WithAlpha(Mix(T.background, SDL_Color{0, 0, 0, 255}, 0.5f), 224));
    FillRoundedRect(r, SDL_Rect{0, bar.y, SCREEN_W, 1}, 0, WithAlpha(T.textPrimary, 20));

    const int n = (int)tabs_.size(), cellW = SCREEN_W / n, bodyH = h - 18;
    TTF_Font* f = Font(Style::Caption, Weight::SemiBold);   // the tab's name
    for (int i = 0; i < n; ++i) {
        const SDL_Rect cell{i * cellW, bar.y, cellW, h};
        const int mi = tabs_[i].menuIndex;
        if (mi < 0 || mi >= (int)items.size()) continue;
        const MenuItem& it = items[mi];
        const SDL_Color c = i == active ? accent : idle;
        const int blockH = 24 + 4 + TextHeight(f), top = bar.y + (bodyH - blockH) / 2;
        const int cx = cell.x + cellW / 2;
        DrawIcon(r, it.icon, cx, top + 12, 24, c);
        const std::string label = Ellipsize(f, tabs_[i].label, cellW - 8);
        DrawText(r, f, label, cx - TextWidth(f, label) / 2, top + 28, c);
        const std::string badge = it.badge ? it.badge() : "";
        if (!badge.empty()) {   // a pill at the icon's top right
            TTF_Font* bf = Font(Style::Caption, Weight::Bold);
            const int bh = TextHeight(bf) + 2, bw = std::max(bh, TextWidth(bf, badge) + 8);
            const SDL_Rect pill{cx + 4, top - 3, bw, bh};
            FillRoundedRect(r, pill, bh / 2, accent);
            DrawText(r, bf, badge, pill.x + (bw - TextWidth(bf, badge)) / 2, pill.y + (bh - TextHeight(bf)) / 2, SDL_Color{4, 32, 28, 255});
        }
        Touch::AddItem(cell, kTouchTab + i);
    }
}

int TabBar::handleTap(int id) const {
    const int i = id - kTouchTab;
    if (i < 0 || i >= (int)tabs_.size() || TabBarHeight() <= 0) return -1;
    return tabs_[i].menuIndex;
}

}  // namespace ui
