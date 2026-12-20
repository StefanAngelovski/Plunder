#pragma once
// The Guide menu: the app's top-level navigation, a panel on the left, over
// the current screen (opened with the controller's Guide button, Esc on Home, or a swipe
// from the left edge). MenuSystem owns it; this class only keeps focus and draws.
#include <functional>
#include <string>
#include <vector>
#include <SDL2/SDL.h>

namespace ui {

// Touch ids are one int space for the whole frame. Ranges in use:
//   below 1 << 20       screens' own rows, items and buttons (index * 10 + n, 100000+, 1000000+)
//   1 << 20 ...         FilterBar (GridModel::FilterTap*)
//   2000000 ...         GlobalSearchController (its items, chips, options)
//   3000000 ...         ListScreen's controls
//   kChromeTapBase ...  the app's own chrome over every screen: the Guide menu, the tab bar
//   0x7F000000 ...      the on-screen keyboard's keys (KeyboardMath::kTapKeys)
// MenuSystem checks the tab bar's ids before the screen's, so they must never meet a screen's
// (static_asserts in MenuSystem.cpp and ListScreen.cpp keep the order).
constexpr int kChromeTapBase = 0x7E000000;

struct MenuItem {
    std::string label;
    Uint32 icon;                          // a UiUtils::Icon codepoint
    std::function<std::string()> badge;   // text of the pill at the right ("" = none); may be empty
    std::function<void()> open;           // what the item does (after the stack is cleared to Home)
};

class GuideMenu {
public:
    // Touch::AddItem ids (the chrome's range, see kChromeTapBase): the panel, the scrim, then the items.
    static constexpr int kTouchScrim = kChromeTapBase + 1;
    static constexpr int kTouchItem = kChromeTapBase + 2;
    static constexpr int kMaxItems = 100;   // ids up to kTouchItem + kMaxItems

    void setItems(std::vector<MenuItem> items) { items_ = std::move(items); focus_ = 0; }
    // The line under "Plunder" ("2 downloading · 64%", "" = none).
    void setStatus(std::function<std::string()> status) { status_ = std::move(status); }
    std::string status() const { return status_ ? status_() : std::string(); }
    const std::vector<MenuItem>& items() const { return items_; }
    bool isOpen() const { return open_; }
    void open() { open_ = true; focus_ = 0; }
    void close() { open_ = false; }
    int focus() const { return focus_; }

    // Draws over everything drawn so far (and takes the touches); call only while open.
    void draw(SDL_Renderer* renderer);
    // A gamepad button (BUTTON_* of ControllerButtons.h) went down. Returns the index of the
    // item to open, or -1 (the menu closes itself on B and Guide).
    int handleButton(int button);
    // A tap on an id registered by draw(). Returns the item to open or -1 (the scrim closes).
    int handleTap(int id);

private:
    std::vector<MenuItem> items_;
    std::function<std::string()> status_;
    bool open_ = false;
    int focus_ = 0;
};

}  // namespace ui
