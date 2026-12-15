#pragma once
// Focus, paging signals and scrolling for a grid of cards (Games) and for a horizontal
// shelf (Home rows). They own no drawing: render() hands each visible item's rect to a
// callback, so a screen draws ui::Card (or anything else) and registers touch itself.
// The view eases toward the focused item; drags (scrollBy) move it directly.
// Content is clipped to the area given to layout(); the cards sit kGridLift units inside it so a
// focused card's lift and glow show. A Row centers its items vertically in its area.
#include <functional>
#include <SDL2/SDL.h>
#include "LayoutMath.h"

namespace ui {

// Units a Grid or Row keeps inside its area around the first and last cards, so a focused
// card's lift and glow are not clipped. Callers' areas are the visible area.
constexpr int kGridLift = 8;

class Grid {
public:
    // The area the grid fills, its metrics and the number of items. Keeps the focus
    // (clamped) and the scroll position when called again (a page was added).
    void layout(SDL_Rect area, const GridMetrics& metrics, int count);
    // drawItem(index, rect, focused) for each item at least partly in view.
    void render(SDL_Renderer* renderer, const std::function<void(int, SDL_Rect, bool)>& drawItem);
    // D-pad moves and A. True if the event was used.
    bool handle(const SDL_Event& e);
    int focused() const { return focused_; }
    // Focuses an item and eases the view to center its row.
    void setFocused(int index);
    // The items were replaced by `count` others (results changing under the same view): the
    // focus goes to `focus` (clamped to the new count). keepScroll: the view stays where it is
    // (clamped); else it eases to center the focused row. Call before the next layout().
    void replace(int count, int focus, bool keepScroll);
    // A finger dragged the content by dy pixels (+ = down). Focus follows into view.
    // False if everything fits (nothing to scroll).
    bool scrollBy(int dy);

    int count() const { return count_; }
    int firstVisible() const;      // the first item of the top visible row
    int itemsPerScreen() const;    // whole rows in view x columns (for PageOf)
    float scroll() const { return scroll_; }
    float targetScroll() const { return target_; }   // where the view is easing to
    int contentHeight() const;     // all rows, with the lift above and below
    float maxScroll() const;       // 0 when everything fits

    std::function<void(int)> onActivate;   // A on an item
    std::function<void()> onNeedMore;      // Down from the last row: load the next page
    std::function<void()> onLeaveUp;       // Up from the first row

private:
    int rows() const;
    void centerOn(int index);
    SDL_Rect itemRect(int index) const;    // in screen coordinates, at the current scroll
    SDL_Rect area_{0, 0, 0, 0};
    GridMetrics m_{1, 100, 100, 80, 16};
    int count_ = 0, focused_ = 0;
    float scroll_ = 0, target_ = 0;
    Uint32 tick_ = 0;
};

class Row {
public:
    // The area, the size of each item, the gap between them and the number of items.
    void layout(SDL_Rect area, int itemW, int itemH, int gap, int count);
    void render(SDL_Renderer* renderer, const std::function<void(int, SDL_Rect, bool)>& drawItem);
    bool handle(const SDL_Event& e);
    int focused() const { return focused_; }
    void setFocused(int index);
    // A finger dragged the row by dx pixels (+ = right). False if everything fits.
    bool scrollBy(int dx);
    // The finger let go at vx (pixels a second): the row glides on (FlingTarget), the focus following.
    void fling(float vx);

    int count() const { return count_; }
    float scroll() const { return scroll_; }

    std::function<void(int)> onActivate;
    std::function<void()> onNeedMore;      // Right from the last item
    std::function<void()> onLeaveUp, onLeaveDown;

private:
    float maxScroll() const;
    void reveal(int index);
    SDL_Rect itemRect(int index) const;
    SDL_Rect area_{0, 0, 0, 0};
    int itemW_ = 100, itemH_ = 100, gap_ = 16, count_ = 0, focused_ = 0;
    float scroll_ = 0, target_ = 0;
    Uint32 tick_ = 0;
    bool gliding_ = false;   // after a fling: the focus follows the scroll until it stops
};

}  // namespace ui
