#pragma once
// Form sheets: global search's Filters. The kit's look (Dialog's panel, ListRow's glass rows, Segmented, Button), laid out
// above ui::Layout().footerH: a centred panel on landscape, a bottom sheet on Portrait.
#include <functional>
#include <string>
#include <vector>
#include <SDL2/SDL.h>

namespace ui {

// Scrim over the screen and the panel, with `title` (and `subtitle` under it when not "").
// contentH: the height the content under the title wants. Returns where the content goes:
// shorter than contentH when the screen is (the caller scrolls or shows fewer rows). Blocks
// touches to what's under it; a tap outside the panel registers outsideTouchId (>= 0), on
// the panel's empty parts panelTouchId (>= 0). lift: raise the panel's bottom this much above
// the footer (a keyboard docked under it); a lifted Portrait sheet gets rounded bottom corners.
SDL_Rect Sheet(SDL_Renderer* renderer, const std::string& title, const std::string& subtitle, int contentH,
               int outsideTouchId, int panelTouchId, int lift = 0);
// Where Sheet's panel would be for that content (the same maths, nothing drawn), and the
// padding inside it (the content is the panel less SheetPad() on each side).
SDL_Rect SheetPanel(const std::string& subtitle, int contentH, int lift = 0);
int SheetPad();

// The content's rows: a field row's height and the gap between rows.
int SheetRowHeight();
int SheetRowGap();
// Height of `rows` rows with their gaps.
int SheetRowsHeight(int rows);

// How a field row ends: a chevron (it opens a list of options), a text caret (typing in it),
// or nothing (a text field not being typed in).
enum class FieldEnd { Chevron, Caret, None };
// A field row: glass like ListRow, the label on the left, the value on the right (dimmed when
// it is a placeholder). Tapping it registers touchId.
void SheetField(SDL_Renderer* renderer, SDL_Rect row, const std::string& label, const std::string& value, bool focused,
                int touchId, FieldEnd end = FieldEnd::Chevron, bool placeholder = false);
// A field whose few options fit beside its label as a Segmented control (else use SheetField
// and an options list).
bool SheetSegmentedFits(const std::string& label, const std::vector<std::string>& options, int rowW);
// That field: the options as a Segmented control at the row's right end. Option i registers
// touchIdBase + i.
void SheetSegmented(SDL_Renderer* renderer, SDL_Rect row, const std::string& label,
                    const std::vector<std::string>& options, int selected, bool focused, int touchIdBase);

// A scrolling list in a sheet, kept across frames. Drags scroll it by pixels (scrollBy, the
// screen's Screen::scrollBy while the sheet is up); the D-pad moves the cursor and sets
// reveal, so the next draw scrolls the cursor into view. After a drag the cursor is moved
// onto a row in view, so the D-pad goes on from what shows.
struct SheetScroll {
    float offset = 0.0f;
    float maxScroll = 0.0f;   // as last drawn
    bool reveal = true;       // next draw: scroll the cursor into view
    bool dragged = false;     // next draw: move the cursor into view
    void reset() { offset = 0.0f; maxScroll = 0.0f; reveal = true; dragged = false; }
    // A drag (+ = down, the list follows the finger). True: taken (even when it fits).
    bool scrollBy(int dyPixels);
    // A finger on the scrollbar: fraction 0..1 of the way down. False when nothing scrolls.
    bool scrollToFraction(float fraction);
};

// The rows of a scrolling sheet list, clipped to `area` (R17): calls drawRow(index, rect,
// whole) for each row in view. A row only partly in view (whole false) should register no
// touches of its own: register its id with ui::TouchIn(rect, area, id), for the part that
// shows. Draws the scrollbar when the rows don't all fit (rows are then narrower, by
// SheetScrollbarW()). `cursor` (>= 0) is the D-pad's row: revealed, or moved into view after
// a drag, per `scroll`; -1: none (the focus is elsewhere in the sheet).
void SheetList(SDL_Renderer* renderer, SDL_Rect area, int count, int rowH, int& cursor, SheetScroll& scroll,
               const std::function<void(int index, SDL_Rect row, bool whole)>& drawRow);
int SheetScrollbarW();

// A field's options as a list filling `area`: one row each, the cursor's highlighted (the
// D-pad's), the chosen one ticked; scrolled by `scroll` (drags; the cursor kept in view).
// Option i registers touchIdBase + i.
void SheetOptions(SDL_Renderer* renderer, SDL_Rect area, const std::vector<std::string>& options, int& cursor,
                  int chosen, int touchIdBase, SheetScroll& scroll);
// The content height for an options list of `count` (at most `maxRows` rows shown).
int SheetOptionsHeight(int count, int maxRows = 7);

}  // namespace ui
