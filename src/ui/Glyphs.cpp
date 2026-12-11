#include "Glyphs.h"
#include <cstdlib>
#include <cstring>

namespace ui {

PadStyle PadStyleFor(SDL_GameControllerType type, bool builtIn) {
    switch (type) {
        case SDL_CONTROLLER_TYPE_PS3:
        case SDL_CONTROLLER_TYPE_PS4:
        case SDL_CONTROLLER_TYPE_PS5: return PadStyle::PlayStation;
        case SDL_CONTROLLER_TYPE_XBOX360:
        case SDL_CONTROLLER_TYPE_XBOXONE: return PadStyle::Xbox;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return PadStyle::Nintendo;
        case SDL_CONTROLLER_TYPE_UNKNOWN:
        case SDL_CONTROLLER_TYPE_VIRTUAL: return builtIn ? PadStyle::Nintendo : PadStyle::Generic;
        default: return PadStyle::Generic;
    }
}

Glyph GlyphFor(PadStyle style, const std::string& a) {
    const bool face = a == "A" || a == "B" || a == "X" || a == "Y";
    if (!face) {
        if (a == "DPAD") return {"", kGlyphNone, SDL_Color{0, 0, 0, 0}};
        if (a == "LR") return {"L / R", kGlyphNone, SDL_Color{0, 0, 0, 0}};
        return {a, kGlyphNone, SDL_Color{0, 0, 0, 0}};   // L, R, MENU, ...: pill with text
    }
    const int i = a == "A" ? 0 : a == "B" ? 1 : a == "X" ? 2 : 3;
    switch (style) {
        case PadStyle::PlayStation: {
            // Shape colours as on a DualShock: cross blue, circle red, square pink, triangle green.
            static const SDL_Color c[4] = {{110, 160, 255, 255}, {240, 90, 100, 255}, {236, 130, 200, 255}, {70, 200, 160, 255}};
            static const Uint32 ic[4] = {kGlyphCross, kGlyphCircle, kGlyphSquare, kGlyphTriangle};
            return {a, ic[i], c[i]};
        }
        case PadStyle::Xbox: {
            static const SDL_Color c[4] = {{60, 170, 70, 255}, {222, 62, 56, 255}, {50, 120, 220, 255}, {236, 190, 40, 255}};
            return {a, kGlyphNone, c[i]};
        }
        case PadStyle::Nintendo: {
            static const SDL_Color c[4] = {{226, 84, 80, 255}, {236, 176, 52, 255}, {80, 136, 238, 255}, {60, 178, 112, 255}};
            return {a, kGlyphNone, c[i]};
        }
        case PadStyle::Generic: break;
    }
    return {a, kGlyphNone, SDL_Color{92, 98, 112, 255}};
}

// PLUNDER_PAD_STYLE=xbox|playstation|nintendo|generic forces the starting style (screenshots).
static PadStyle initialStyle() {
    const char* e = std::getenv("PLUNDER_PAD_STYLE");
    if (e && !std::strcmp(e, "xbox")) return PadStyle::Xbox;
    if (e && !std::strcmp(e, "playstation")) return PadStyle::PlayStation;
    if (e && !std::strcmp(e, "generic")) return PadStyle::Generic;
    return PadStyle::Nintendo;
}
static PadStyle g_style = initialStyle();
void SetPadStyle(PadStyle style) { g_style = style; }
PadStyle CurrentPadStyle() { return g_style; }

}  // namespace ui
