#pragma once
// The game grid's filters: a site's FilterFields as a row of chips under the search field
// ("Region", "Genre", "Sort by: Date"), and a Clear chip while any is chosen. A (or a tap) on a
// chip opens its options in a list just under it; a choice applies at once (onChange). The
// labels and touch ids are GridModel's (tested).
#include <functional>
#include <string>
#include <vector>

#include <SDL2/SDL.h>

#include "../../../model/FilterField.h"
#include "../../../ui/Sheet.h"

class FilterBar {
public:
    // New choices (a chip's option picked, or Clear).
    using ChangeFn = std::function<void(const std::vector<int>& choices)>;
    FilterBar(std::vector<FilterField> fields, ChangeFn onChange);

    const std::vector<int>& choices() const { return choices_; }
    void setChoices(std::vector<int> choices);   // without onChange (the screenshot harness)

    // The row's height (the chips and the room for their focus ring).
    static int Height();

    // Controller focus on the chips: Left / Right move along them, A opens one. Up / Down / B,
    // and Left / Right past either end, leave them (handleInput returns false for those; the
    // screen moves the focus: the chips sit between the search field and the size buttons).
    void focus() { cursor_ = std::max(0, std::min(cursor_, chipCount() - 1)); reveal_ = true; }
    void focusFirst() { cursor_ = 0; reveal_ = true; }
    void focusLast() { cursor_ = std::max(0, chipCount() - 1); reveal_ = true; }
    // An open list takes everything (and the screen draws nothing else on top).
    bool listOpen() const { return open_ >= 0; }
    bool handleInput(const SDL_Event& e, bool focused);

    // The row in `band` (its focus ring when focused), then, last of all, the open list.
    void render(SDL_Renderer* r, SDL_Rect band, bool focused);
    void renderList(SDL_Renderer* r);

    // Touch: ids from kTapBase (GridModel::FilterTap*). Drags: the open list (scrollBy),
    // the chips sideways (dragX).
    static constexpr int kTapBase = 1 << 20;
    bool tap(int id);
    bool scrollBy(int dyPixels);
    bool scrollToFraction(float fraction);
    bool dragX(int dxPixels);

    // The screenshot harness: the given chip's list open.
    void openForScreenshot(int chip);

private:
    int chipCount() const;   // the fields, and Clear while any is chosen
    bool isClear(int chip) const { return chip == (int)fields_.size(); }
    std::string chipLabel(int chip) const;
    void activate(int chip);
    void choose(int option);

    std::vector<FilterField> fields_;
    ChangeFn onChange_;
    std::vector<int> choices_;
    int cursor_ = 0;
    float scroll_ = 0.0f;           // the chips, sideways (pixels)
    bool reveal_ = true;            // next draw: the cursor's chip into view
    int viewW_ = 0;                 // as last drawn
    float maxScroll_ = 0.0f;        // as last drawn
    std::vector<SDL_Rect> chipRects_;   // as last drawn (the open list hangs under its chip)
    int open_ = -1;                 // the field whose list is open
    int listCursor_ = 0;
    ui::SheetScroll listScroll_;
};
