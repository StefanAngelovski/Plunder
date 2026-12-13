#pragma once
#include <SDL2/SDL.h>
#include "../utils/include/Theme.h"

namespace ui {

// Design tokens: the spacing steps and corner radii the kit components use, and the
// glass/panel colours derived from the current theme (functions, as the theme can change).
namespace space {
constexpr int s1 = 4, s2 = 8, s3 = 12, s4 = 16, s5 = 24, s6 = 32, s7 = 48;
}
namespace radius {
constexpr int sm = 10, md = 14, lg = 18, xl = 24;
}

// Status tones: a failure, and something waiting on the user.
inline SDL_Color Danger() { return SDL_Color{239, 93, 93, 255}; }
inline SDL_Color Warning() { return SDL_Color{245, 196, 81, 255}; }

inline SDL_Color WithAlphaTok(SDL_Color c, Uint8 a) { c.a = a; return c; }

// Translucent surface over a backdrop (blurred art or plain gradient).
inline SDL_Color GlassFill() { return WithAlphaTok(Theme::getInstance().colors().cardBackground, 170); }
inline SDL_Color GlassBorder() { return WithAlphaTok(Theme::getInstance().colors().textPrimary, 40); }
// Opaque panel (dialogs, sheets).
inline SDL_Color PanelFill() { return WithAlphaTok(Theme::getInstance().colors().cardBackground, 255); }
inline SDL_Color PanelBorder() { return WithAlphaTok(Theme::getInstance().colors().textPrimary, 28); }
inline SDL_Color Scrim() { return WithAlphaTok(Theme::getInstance().colors().backgroundDark, 170); }

}  // namespace ui
