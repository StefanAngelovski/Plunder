#pragma once
// The portrait tab bar: one-tap navigation along the bottom of every screen on a phone held
// upright without a controller. It reuses the Guide menu's destinations (a tab names one of
// the menu's items); MenuSystem owns it and opens the tapped item the way the menu does.
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "Menu.h"

namespace ui {

// Height of the bar in units, 0 while hidden (not Portrait, or a controller is connected).
// Screens lay out above it: Layout().footerH already includes it.
int TabBarHeight();

struct TabSpec {
    std::string label;   // the tab's own (short) label
    int menuIndex;       // the Guide menu item it stands for (icon, badge and action come from there)
};

class TabBar {
public:
    // Touch::AddItem ids, one per tab: the chrome's range (kChromeTapBase), after the Guide menu's.
    static constexpr int kTouchTab = GuideMenu::kTouchItem + GuideMenu::kMaxItems;

    void setTabs(std::vector<TabSpec> tabs) { tabs_ = std::move(tabs); }
    const std::vector<TabSpec>& tabs() const { return tabs_; }

    // Draws over the bottom of the screen and registers the taps; does nothing while hidden.
    // `active` is the highlighted tab (-1 = none).
    void draw(SDL_Renderer* renderer, const std::vector<MenuItem>& items, int active);
    // A tap on an id registered by draw(): the Guide menu item to open, or -1.
    int handleTap(int id) const;

private:
    std::vector<TabSpec> tabs_;
};

}  // namespace ui
