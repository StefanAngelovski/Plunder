#pragma once
// The UI kit's components, in the style of the game page: drawn each frame (immediate
// mode), in layout units, sized per size class (ui::Layout().cls). Each returns the
// rect it used and, given an id >= 0, registers it for touch (Touch::AddItem).
// Focus is never drawn in touch mode (UiUtils::TouchMode()): the finger needs none.
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "../utils/include/UiUtils.h"

namespace ui {

// Sizes of the components on the current size class (units). Screens use them to
// place things next to a component before drawing it (heights, a right-aligned row).
struct KitMetrics {
    int buttonH;       // Button (and the square Icon button)
    int smallButtonH;  // ListRow's trailing buttons
    int chipH, pillH, segmentedH;
    int rowH;          // a ListRow with two lines of text
    int glyph;         // HintBar glyph diameter
};
const KitMetrics& Kit();

// --- Backdrop -----------------------------------------------------------------------
// Whole screen: `art` blurred and darkened (effects on), else the theme gradient.
void Backdrop(SDL_Renderer* renderer, SDL_Texture* art /*nullable*/);

// --- Header -------------------------------------------------------------------------
// Top left: a small eyebrow line ("FitGirl Repacks · 8,310 games") above the page
// title. `rightReserve` units on the right stay free for the caller's pills or
// controls; align them to the bottom of the returned rect (the title's).
SDL_Rect Header(SDL_Renderer* renderer, const std::string& eyebrow, const std::string& title, int rightReserve);

// --- Buttons ------------------------------------------------------------------------
// Primary: accent fill and glow (the game page's Download). Secondary: glass.
// Danger: red fill. Icon: a square glass button with only the icon (label unused).
// progress >= 0 (Primary/Danger): a faint fill with the done part solid, like the
// game page's Downloading button. icon 0 = none.
enum class ButtonKind { Primary, Secondary, Danger, Icon };
SDL_Rect Button(SDL_Renderer* renderer, int x, int y, ButtonKind kind, Uint32 icon, const std::string& label,
                bool focused, int touchId, float progress = -1);
int ButtonWidth(ButtonKind kind, Uint32 icon, const std::string& label);

// --- Segmented control --------------------------------------------------------------
// Options side by side in a dark track; `selected` is filled with the accent. When the
// control is focused, `focusedOption` gets the cursor. Touch ids: touchIdBase + i.
SDL_Rect Segmented(SDL_Renderer* renderer, int x, int y, const std::vector<std::string>& options, int selected,
                   bool focused, int focusedOption, int touchIdBase);
int SegmentedWidth(const std::vector<std::string>& options);

// --- Chips, pills, progress ---------------------------------------------------------
// Chip: a tag (genre, size) or, selected, an active filter (accent fill).
SDL_Rect Chip(SDL_Renderer* renderer, int x, int y, const std::string& label, bool selected = false,
              bool focused = false, int touchId = -1);
int ChipWidth(const std::string& label);
// Pill: a glass status capsule ("2 downloading · 64%", "Newest", "All downloads").
// dot.a > 0: a glowing status dot before the text; icon: drawn after the text.
SDL_Rect Pill(SDL_Renderer* renderer, int x, int y, const std::string& text, SDL_Color dot = SDL_Color{0, 0, 0, 0},
              Uint32 icon = 0, bool focused = false, int touchId = -1);
int PillWidth(const std::string& text, SDL_Color dot = SDL_Color{0, 0, 0, 0}, Uint32 icon = 0);
// A thin bar; progress < 0 is indeterminate (animated).
void Progress(SDL_Renderer* renderer, SDL_Rect rect, float progress);

// --- Card ---------------------------------------------------------------------------
// box is the whole card: the cover fills it, above a strip of CardTextHeight() units
// for the title (and subtitle) when there is one. No cover: a placeholder. Focused:
// lifted 4 units, accent ring, glow when effects are on.
SDL_Rect Card(SDL_Renderer* renderer, SDL_Rect box, SDL_Texture* cover, const std::string& title,
              const std::string& subtitle, bool focused, int touchId);
int CardTextHeight(bool withSubtitle);

// --- List row -----------------------------------------------------------------------
// Glass row: icon (rounded, nullable), title and a second line, trailing buttons.
// focused: the row's highlight; focusedButton (>= 0, when focused) puts the cursor on
// that button instead of the row. Touch ids: the row touchIdBase, button i touchIdBase+1+i.
SDL_Rect ListRow(SDL_Renderer* renderer, SDL_Rect rect, SDL_Texture* icon, const std::string& title,
                 const std::string& sub, const std::vector<std::string>& buttons, int focusedButton, bool focused,
                 int touchIdBase);

// --- Dialog -------------------------------------------------------------------------
// Scrim over the screen, a centred panel with the title, wrapped lines and the buttons
// at the bottom right (buttons[0] is the main one, drawn as `firstKind`; others are
// Secondary). `focused` = the focused button. Blocks touches to what's under it; touch
// ids: touchIdBase + i.
SDL_Rect Dialog(SDL_Renderer* renderer, const std::string& title, const std::vector<std::string>& lines,
                const std::vector<std::string>& buttons, int focused, int touchIdBase,
                ButtonKind firstKind = ButtonKind::Primary);

// --- Hint bar -----------------------------------------------------------------------
// The footer's button hints, bottom right, with the controller's glyphs. Tapping one
// presses its button. Hidden in touch mode, except on Portrait.
void HintBar(SDL_Renderer* renderer, const std::vector<UiUtils::Hint>& hints);

// --- Helpers shared with screens ----------------------------------------------------
// Is the colour light (dark text reads better on it)?
bool IsLight(SDL_Color c);
// tex cropped to fill box (centred), drawn with alpha.
void DrawFill(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_Rect& box, Uint8 alpha);
// The kit keeps rounded / blurred copies of textures it was given (Card, ListRow,
// Backdrop). Call before destroying such a texture so a new one at the same address
// isn't mistaken for it. (Copies unused for a few seconds are dropped anyway.)
void ForgetTexture(SDL_Texture* tex);

}  // namespace ui
