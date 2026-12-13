#pragma once
#include <functional>
#include <string>
#include <vector>

#include <SDL2/SDL.h>

#include "OnscreenKeyboard.h"
#include "../../../model/FilterField.h"

// The "Search & filter" sheet on a game list (Y). Built from a site's FilterRules: a search
// field (on-screen keyboard) plus one row per field: its few options side by side when they
// fit (Left / Right choose), else a list of them that opens in the sheet.
class FilterForm {
public:
    using ApplyFn = std::function<void(const std::string& search, const std::vector<int>& choices)>;

    FilterForm(std::vector<FilterField> fields, ApplyFn onApply);

    bool visible() const { return visible_; }
    void show(bool show);
    void handleInput(const SDL_Event& e);
    void render(SDL_Renderer* renderer);

    // Touch: render() registers its fields, options and button as Touch items
    // with ids from kTapBase; the list screen passes taps on them here.
    static constexpr int kTapBase = 1 << 20;
    bool tap(int id);
    // The screenshot harness: open, with the keyboard up ("typing") or the first field's list ("list").
    void showForScreenshot(const std::string& what);

private:
    // Offsets from kTapBase: rows are their index (0 the search field, the Apply button last).
    static constexpr int kSegmentTap = 500;   // + field * 16 + option: a side-by-side option
    static constexpr int kClosePull = 900, kPanelTap = 901, kOutsideTap = 902;
    static constexpr int kOptionTap = 1000;   // + option index: an option of the open list
    bool segmented(int row) const { return row >= 1 && row - 1 < (int)segmented_.size() && segmented_[row - 1]; }
    void step(int row, int delta);           // a side-by-side field's choice, moved
    int rowCount() const { return 1 + (int)fields_.size(); }  // search + dropdowns
    int applyIndex() const { return rowCount(); }

    std::vector<FilterField> fields_;
    ApplyFn onApply_;
    bool visible_ = false;

    std::string search_;
    std::vector<int> choices_;
    int focus_ = 0;               // 0 search, 1..n dropdowns, n+1 apply
    bool pulldown_ = false;
    int pullIndex_ = 0;
    std::vector<bool> segmented_;   // per field: its options shown side by side (set while drawing)
    bool keyboardOpen_ = false;
    OnscreenKeyboard keyboard_;
};
