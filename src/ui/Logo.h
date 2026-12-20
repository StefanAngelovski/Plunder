#pragma once
// Plunder's logo (res/logo.png: the app icon's tile, cropped), drawn in the top bar and the Guide
// menu's header. Without the file it falls back to the old badge: a rounded accent tile with a "P".
#include <SDL2/SDL.h>

namespace ui {
void DrawLogo(SDL_Renderer* renderer, const SDL_Rect& box);
}  // namespace ui
