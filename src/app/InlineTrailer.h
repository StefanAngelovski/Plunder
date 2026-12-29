#pragma once
// The one trailer that may play inside a game card (the game grid, any cover shape: it fills the card).
// A screen calls Want() every frame it draws the focused card with a trailer ready; MenuSystem::render
// calls EndFrame() once the frame is drawn. The view shows when a request is new and hides on the first
// frame with no request: focus moved, scrolled, a dialog opened, another screen on top (it stops
// drawing), effects off. EndFrame also hides it while the Guide menu is open. Hide() is for events
// (app paused, window resized). Everything is a no-op where Platform::CanPlayInlineTrailers() is false.
#include <string>
#include <SDL2/SDL.h>
#include "../ui/InlineTrailerMath.h"

namespace InlineTrailer {

struct Request {
    std::string key;                  // the game (a change restarts the player)
    SDL_Rect art{0, 0, 0, 0};         // the card's cover, in layout units
    int radius = 0;                   // its corner radius, in units
    std::string url, youtubeId;
};

bool Supported();
void Want(SDL_Renderer* renderer, const Request& request);
void EndFrame(bool menuOpen);
void Hide();
// The app is in the background (SDL_APP_WILLENTERBACKGROUND ... DIDENTERFOREGROUND): no trailers.
void SetBackgrounded(bool backgrounded);
bool Backgrounded();

}  // namespace InlineTrailer
