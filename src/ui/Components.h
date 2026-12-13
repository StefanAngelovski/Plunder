#pragma once
// The UI kit's components, in the style of the game page: drawn each frame (immediate
// mode), in layout units, sized per size class (ui::Layout().cls). Each returns the
// rect it used and, given an id >= 0, registers it for touch (Touch::AddItem).
// Focus is never drawn in touch mode (UiUtils::TouchMode()): the finger needs none.
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "../utils/include/UiUtils.h"
#include "LayoutMath.h"

namespace ui {

// The component sizes on the current size class (KitFor(ui::Layout().cls); LayoutMath.h).
const KitMetrics& Kit();

// --- Cached copies of the caller's textures ------------------------------------------
// Backdrop, Card and ListRow draw a blurred or rounded copy of the texture they get,
// cached by the kit. Pass `key` (the picture's URL or path) whenever there is one: a
// copy is reused only for the same key, so it can never show another picture. With
// no key the copy is known by the texture's address and remade every 2 s, so a texture
// freed and replaced at the same address shows the old picture for up to 2 s; call
// ForgetTexture before destroying such a texture to avoid even that.

// --- Backdrop -----------------------------------------------------------------------
// Whole screen: `art` blurred and darkened (effects on), else the theme gradient.
void Backdrop(SDL_Renderer* renderer, SDL_Texture* art /*nullable*/, const std::string& key = "");

// --- Header -------------------------------------------------------------------------
// The global downloads pill (DownloadsOverlay) sits at the top right, above y =
// kOverlayPillBottom and up to kOverlayPillReserve units wide. The header's eyebrow
// line keeps clear of it (on Portrait the whole header starts below it); right-side
// controls go below it (see Header).
constexpr int kOverlayPillReserve = 200, kOverlayPillBottom = 40;

// Top left: a small eyebrow line ("FitGirl Repacks · 8,310 games") above the page
// title. `rightReserve` units on the right stay free for the caller's pills or
// controls; align them to the bottom of the returned rect (the title's), which keeps
// them under the downloads pill. backTouchId >= 0: a back chevron before the title on
// Portrait and in touch mode (where the hint bar and its B are hidden), a 52-unit
// touch target registered with that id. The returned rect starts after the chevron.
SDL_Rect Header(SDL_Renderer* renderer, const std::string& eyebrow, const std::string& title, int rightReserve = 0,
                int backTouchId = -1);

// --- Buttons ------------------------------------------------------------------------
// Primary: accent fill and glow (the game page's Download). Secondary: glass.
// Danger: red fill. Icon: a square glass button with only the icon (label unused).
// progress >= 0 (Primary/Danger): a faint fill with the done part solid, like the
// game page's Downloading button. icon 0 = none. width > 0: that wide (content centred),
// else as wide as the label.
enum class ButtonKind { Primary, Secondary, Danger, Icon };
SDL_Rect Button(SDL_Renderer* renderer, int x, int y, ButtonKind kind, Uint32 icon, const std::string& label,
                bool focused, int touchId, float progress = -1, int width = 0);
int ButtonWidth(ButtonKind kind, Uint32 icon, const std::string& label);

// --- Segmented control --------------------------------------------------------------
// Options side by side in a dark track; `selected` is filled with the accent. When the
// control is focused, `focusedOption` gets the cursor. Touch ids: touchIdBase + i.
SDL_Rect Segmented(SDL_Renderer* renderer, int x, int y, const std::vector<std::string>& options, int selected,
                   bool focused, int focusedOption, int touchIdBase);
int SegmentedWidth(const std::vector<std::string>& options);

// --- Toggle -------------------------------------------------------------------------
// An on/off switch: a pill track (accent when on) with a white knob. Tapping it registers
// touchId. ToggleWidth/ToggleHeight: its size on the current size class.
SDL_Rect Toggle(SDL_Renderer* renderer, int x, int y, bool on, bool focused, int touchId);
int ToggleWidth();
int ToggleHeight();

// --- Chips, pills, progress ---------------------------------------------------------
// Chip: a tag (genre, size) or, selected, an active filter (accent fill).
// icon: drawn after the label (a filter chip's dropdown arrow, Clear's cross).
SDL_Rect Chip(SDL_Renderer* renderer, int x, int y, const std::string& label, bool selected = false,
              bool focused = false, int touchId = -1, Uint32 icon = 0);
int ChipWidth(const std::string& label, Uint32 icon = 0);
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
// lifted 4 units, accent ring, glow when effects are on. noCoverLogo: drawn whole and
// faded in the placeholder instead of the gamepad (a site's logo for "no cover art").
SDL_Rect Card(SDL_Renderer* renderer, SDL_Rect box, SDL_Texture* cover, const std::string& title,
              const std::string& subtitle, bool focused, int touchId, const std::string& key = "",
              SDL_Texture* noCoverLogo = nullptr);
int CardTextHeight(bool withSubtitle);
// Where Card draws its cover for this box (lifted when focused), and the corner radius it uses.
SDL_Rect CardArtRect(SDL_Rect box, bool withTitle, bool withSubtitle, bool focused);
int CardRadius(SDL_Rect art);

// --- Picture ----------------------------------------------------------------------
// A picture drawn like a Card's cover (rounded, shadow, edge) but never dimmed or
// focused, and not tappable: the game page's cover.
SDL_Rect Picture(SDL_Renderer* renderer, SDL_Rect box, SDL_Texture* tex, const std::string& key = "");

// --- Tile ---------------------------------------------------------------------------
// A glass panel the caller fills (a site, a console): the ListRow's look, lifted 4 units
// with the accent ring and glow when focused. Returns the drawn rect (the lifted one).
SDL_Rect Tile(SDL_Renderer* renderer, SDL_Rect box, bool focused, int touchId);

// --- List row -----------------------------------------------------------------------
// Glass row: icon (rounded, nullable), title and a second line, trailing buttons.
// The row's text starts this far in from its left edge (no icon), and the trailing
// buttons end this far from its right edge.
int ListRowTextInset(int rowH);
// focused: the row's highlight; focusedButton (>= 0, when focused) puts the cursor on
// that button instead of the row. Touch ids: the row touchIdBase, button i touchIdBase+1+i.
// trailingW: units kept free at the right end (before the buttons) for the caller's own
// trailing parts (chips, pills); the text ends before them.
// subColor (a > 0) tints the second line; subIcon (0 = none) is a Material icon drawn before it.
SDL_Rect ListRow(SDL_Renderer* renderer, SDL_Rect rect, SDL_Texture* icon, const std::string& title,
                 const std::string& sub, const std::vector<std::string>& buttons, int focusedButton, bool focused,
                 int touchIdBase, const std::string& key = "", int trailingW = 0,
                 SDL_Color subColor = SDL_Color{0, 0, 0, 0}, Uint32 subIcon = 0);
// Where a row's text goes (x, width; y and h are the row's): between the icon and the trailing buttons.
// For the caller's own parts under the text (a progress bar).
SDL_Rect ListRowTextArea(SDL_Rect rect, bool hasIcon, const std::vector<std::string>& buttons, int trailingW = 0);
// The row's padding (bottom edge to a part sitting on it), and the height of a row that also
// carries a progress bar under its two lines.
int ListRowPad(int rowH);
int ListRowBarHeight(int rowH);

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
// Scrolling content stays in its band (R17): ClipTo clips drawing to want ∩ band (nothing when
// they don't meet); TouchIn registers touch id for the part of rect inside band only.
void ClipTo(SDL_Renderer* renderer, SDL_Rect want, const SDL_Rect& band);
void TouchIn(const SDL_Rect& rect, const SDL_Rect& band, int id);
// Is the colour light (dark text reads better on it)?
bool IsLight(SDL_Color c);
// tex cropped to fill box (centred), drawn with alpha.
void DrawFill(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_Rect& box, Uint8 alpha);
// Drop the kit's copies of `tex` (call before destroying a texture given without a key).
void ForgetTexture(SDL_Texture* tex);
// Drop every copy: after the UI scale changes (with UiUtils::ResetScaleCaches).
void ForgetAllCopies();

}  // namespace ui
