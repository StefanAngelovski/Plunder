#pragma once
// The Guide menu: the app's top-level navigation, a panel sliding in from the left over
// the current screen (opened with the controller's Guide button, Esc on Home, or a swipe
// from the left edge). MenuSystem owns it; this class only keeps focus and draws.
#include <functional>
#include <string>
#include <vector>
#include <SDL2/SDL.h>

namespace ui {

struct MenuItem {
    std::string label;
    Uint32 icon;                          // a UiUtils::Icon codepoint
    std::function<std::string()> badge;   // text of the pill at the right ("" = none); may be empty
    std::function<void()> open;           // what the item does (after the stack is cleared to Home)
};

class GuideMenu {
public:
    static constexpr int kTouchScrim = 9000;   // Touch::AddItem ids: the scrim, then the items
    static constexpr int kTouchItem = 9001;

    void setItems(std::vector<MenuItem> items) { items_ = std::move(items); focus_ = 0; }
    // The line under "Plunder" ("2 downloading · 64%", "" = none).
    void setStatus(std::function<std::string()> status) { status_ = std::move(status); }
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
