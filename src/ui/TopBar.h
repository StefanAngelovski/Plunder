#pragma once
// The top bar: on a PC window in landscape, the Guide menu's destinations across the top of every
// screen (Home, Rom Sites, Search, Downloads, Library, Artwork as tabs; the clock, the downloads
// status, Settings and Exit on the right). Like the portrait tab bar it names the menu's items by
// index; MenuSystem owns it, draws the screens below it and opens a tapped item the way the menu does.
#include <functional>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "Menu.h"
#include "TabBar.h"

namespace ui {

// Height of the bar in units, 0 while hidden (not a PC window in landscape).
int TopBarHeight();

class TopBar {
public:
    // Touch::AddItem ids: the chrome's range, after the tab bar's.
    static constexpr int kTouchTab = TabBar::kTouchTab + 40;
    static constexpr int kMaxTabs = 40;
    // The downloads status pill (opens Downloads).
    static constexpr int kTouchStatus = kTouchTab + kMaxTabs;
    // Windows' minimise, maximise / restore and close, at the right end (Platform::OwnTitleBar).
    static constexpr int kTouchMinimise = kTouchStatus + 1;
    static constexpr int kTouchMaximise = kTouchStatus + 2;
    static constexpr int kTouchClose = kTouchStatus + 3;

    // The tabs on the left, then the round buttons on the right (each a menu item by index).
    void setTabs(std::vector<TabSpec> tabs, std::vector<int> buttons) { tabs_ = std::move(tabs); buttons_ = std::move(buttons); }
    // The downloads status ("1 downloading · 62%", "" = none) and the menu item it opens.
    void setStatus(std::function<std::string()> status, int menuIndex) { status_ = std::move(status); statusItem_ = menuIndex; }

    // Draws across the top of the window and registers the taps; does nothing while hidden.
    // `active` is the menu item whose screen is up (-1 = none).
    void draw(SDL_Renderer* renderer, const std::vector<MenuItem>& items, int active);
    // A tap on an id registered by draw(): the Guide menu item to open, or -1.
    int handleTap(int id) const;
    // A tap on the window buttons (Windows): minimises, maximises / restores or closes; true = it was one.
    bool handleWindowTap(int id) const;

    // Keyboard / D-pad focus (Up from the top of a screen, MenuSystem): one of the tabs, then the
    // round buttons, ringed. focus() starts on `menuItem`'s slot (the first if it has none).
    bool focused() const { return focus_ >= 0; }
    void focus(int menuItem);
    void blur() { focus_ = -1; }
    void step(int delta);       // Left (-1) / Right (+1)
    int focusedItem() const;    // the menu item under the focus, or -1

private:
    int slots() const { return (int)(tabs_.size() + buttons_.size()); }
    int focus_ = -1;   // the focused slot (tabs, then buttons), -1 = none
    std::vector<TabSpec> tabs_;
    std::vector<int> buttons_;
    std::function<std::string()> status_;
    int statusItem_ = -1;
};

}  // namespace ui
