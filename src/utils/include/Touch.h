#pragma once
#include <SDL2/SDL.h>

// Touch (and mouse) support. Screens stay gamepad-driven; touch is translated:
//   - while drawing, screens register what can be tapped: AddItem(rect, id)
//     ends up in Screen::handleTap(id); AddButton(rect, button) presses that
//     gamepad button (the footer hints do this, so Back / Select / Search ...
//     are tappable everywhere);
//   - swipes become D-pad presses (MenuApplication::handleTouch).
// Coordinates are the UI's (SCREEN_W x 720; SDL scales touch/mouse events to it).
namespace Touch {

// Start of a frame: forget last frame's targets (MenuSystem::render).
void BeginFrame();
// Later targets win (drawn on top).
void AddItem(const SDL_Rect& rect, int id);
void AddButton(const SDL_Rect& rect, int button);
// A dialog covering the screen: nothing registered before it can be tapped.
void Block();
// The screen's main scrollbar track (drawn this frame): a finger on it drags the
// list (Screen::scrollToFraction). The hit area is wider than the bar itself.
void AddScrollbar(const SDL_Rect& track);
bool ScrollbarAt(int x, int y, SDL_Rect& track);

struct Hit {
    enum Kind { None, Item, Button } kind = None;
    int value = 0;
};
Hit HitTest(int x, int y);
// Where the last HitTest was (the tap a handleTap is for).
SDL_Point LastTap();

}  // namespace Touch
