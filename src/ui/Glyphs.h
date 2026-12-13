#pragma once
// Button glyphs for the controller in use (pure; no rendering here).
#include <SDL.h>
#include <string>

namespace ui {

enum class PadStyle { Xbox, PlayStation, Nintendo, Generic };

// Shape drawn instead of the text (PlayStation face buttons). Material Icons has none.
enum GlyphIcon : Uint32 { kGlyphNone = 0, kGlyphCross, kGlyphCircle, kGlyphSquare, kGlyphTriangle };

// Which style to show for a controller of this SDL type.
//  - PS3/PS4/PS5 -> PlayStation; Xbox 360/One -> Xbox; Switch pads -> Nintendo.
//  - UNKNOWN or VIRTUAL type: a handheld's own pad (builtIn == Platform::HasBuiltInGamepad())
//    reports no type, so it gets Nintendo (the label shown is the action letter, which on
//    Trimui/Knulli/Retroid is the letter printed on the button). An external pad of unknown
//    type gets Generic (plain grey letters).
//  - A known type always wins over builtIn.
PadStyle PadStyleFor(SDL_GameControllerType type, bool builtIn);

// What to draw for an action: "A","B","X","Y","L","R","LR","DPAD","MENU".
// icon != kGlyphNone: draw that shape (fill is its colour) instead of text.
// fill.a == 0: no coloured disc (pill or d-pad; drawn by the caller).
struct Glyph { std::string text; Uint32 icon; SDL_Color fill; };
Glyph GlyphFor(PadStyle style, const std::string& action);

// The style the hint glyphs use (ui::HintBar); MenuApplication sets it from the last-used controller.
void SetPadStyle(PadStyle style);
PadStyle CurrentPadStyle();

}  // namespace ui
