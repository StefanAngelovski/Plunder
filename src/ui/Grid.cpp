#include "Grid.h"
#include <algorithm>
#include <cmath>
#include "../app/ControllerButtons.h"

namespace ui {

namespace {
// Eases `scroll` toward `target` (frame-rate independent, like ListScreen) and clamps both.
void Ease(float& scroll, float& target, float maxScroll, Uint32& tick) {
    const Uint32 now = SDL_GetTicks();
    const float dt = tick ? std::min(0.1f, (now - tick) / 1000.0f) : 0.0f;
    tick = now;
    target = std::max(0.0f, std::min(target, maxScroll));
    scroll += (target - scroll) * (1.0f - std::exp(-dt * 14.0f));
    if (std::fabs(target - scroll) < 0.5f) scroll = target;
    scroll = std::max(0.0f, std::min(scroll, maxScroll));
}

bool DirOf(const SDL_Event& e, Dir& d) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return false;
    switch (e.cbutton.button) {
        case BUTTON_DPAD_UP: d = Dir::Up; return true;
        case BUTTON_DPAD_DOWN: d = Dir::Down; return true;
        case BUTTON_DPAD_LEFT: d = Dir::Left; return true;
        case BUTTON_DPAD_RIGHT: d = Dir::Right; return true;
    }
    return false;
}
bool IsActivate(const SDL_Event& e) { return e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_A; }
}  // namespace

// ---- Grid ---------------------------------------------------------------------------------

int Grid::rows() const { return (count_ + m_.columns - 1) / std::max(1, m_.columns); }
int Grid::contentHeight() const { return rows() > 0 ? rows() * (m_.cardH + m_.gap) - m_.gap + 2 * kGridLift : 0; }
float Grid::maxScroll() const { return (float)std::max(0, contentHeight() - area_.h); }

void Grid::layout(SDL_Rect area, const GridMetrics& metrics, int count) {
    GridMetrics m = metrics;
    m.columns = std::max(1, m.columns);
    const bool changed = area.w != area_.w || area.h != area_.h || m.columns != m_.columns || m.cardW != m_.cardW ||
                         m.cardH != m_.cardH || m.gap != m_.gap;
    area_ = area;
    m_ = m;
    count_ = std::max(0, count);
    focused_ = ClampFocus(focused_, count_);
    if (changed && count_ > 0) {   // other columns or size (rotation): keep the focused card in view
        centerOn(focused_);
        scroll_ = target_;
    }
    target_ = std::max(0.0f, std::min(target_, maxScroll()));
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll()));
}

SDL_Rect Grid::itemRect(int index) const {
    const int gridW = m_.columns * m_.cardW + (m_.columns - 1) * m_.gap;
    const int x0 = area_.x + (area_.w - gridW) / 2;
    const int row = index / m_.columns, col = index % m_.columns;
    return SDL_Rect{x0 + col * (m_.cardW + m_.gap), area_.y + kGridLift + row * (m_.cardH + m_.gap) - (int)std::lround(scroll_), m_.cardW, m_.cardH};
}

int Grid::firstVisible() const {
    return std::min(std::max(0, count_ - 1), (int)std::ceil((scroll_ - 0.5f) / (float)(m_.cardH + m_.gap)) * m_.columns);
}

int Grid::itemsPerScreen() const { return std::max(1, (area_.h + m_.gap) / (m_.cardH + m_.gap)) * m_.columns; }

void Grid::centerOn(int index) {
    const float rowTop = kGridLift + (float)(index / m_.columns) * (m_.cardH + m_.gap);
    target_ = CenterScroll(rowTop, (float)m_.cardH, (float)area_.h, maxScroll());
}

void Grid::setFocused(int index) {
    focused_ = ClampFocus(index, count_);
    if (count_ > 0) centerOn(focused_);
}

void Grid::render(SDL_Renderer* r, const std::function<void(int, SDL_Rect, bool)>& drawItem) {
    Ease(scroll_, target_, maxScroll(), tick_);
    if (count_ <= 0 || !drawItem) return;
    SDL_Rect clip = area_;
    SDL_RenderSetClipRect(r, &clip);
    const int step = m_.cardH + m_.gap;
    const int first = std::max(0, (int)std::floor((scroll_ - kGridLift) / step));
    const int last = std::min(rows() - 1, (int)std::floor((scroll_ + area_.h - kGridLift) / step));
    for (int row = first; row <= last; ++row)
        for (int col = 0; col < m_.columns; ++col) {
            const int i = row * m_.columns + col;
            if (i >= count_) break;
            drawItem(i, itemRect(i), i == focused_);
        }
    SDL_RenderSetClipRect(r, nullptr);
}

void Grid::replace(int count, int focus, bool keepScroll) {
    count_ = std::max(0, count);   // now: the clamp and the scroll limits are the new list's
    focused_ = ClampFocus(focus, count_);
    if (keepScroll || count_ == 0) {
        target_ = std::max(0.0f, std::min(target_, maxScroll()));
        scroll_ = std::max(0.0f, std::min(scroll_, maxScroll()));
    } else {
        centerOn(focused_);
    }
}

bool Grid::handle(const SDL_Event& e) {
    if (IsActivate(e)) {
        if (count_ > 0 && onActivate) { onActivate(focused_); return true; }
        return false;
    }
    Dir d;
    if (!DirOf(e, d)) return false;
    const int next = MoveFocus(focused_, count_, m_.columns, d);
    if (next < 0) { if (onLeaveUp) { onLeaveUp(); return true; } return false; }
    if (next >= count_) { if (count_ > 0 && onNeedMore) onNeedMore(); return true; }
    if (next != focused_) setFocused(next);
    return true;
}

bool Grid::scrollBy(int dy) {
    if (maxScroll() <= 0) return false;
    const float before = scroll_;
    scroll_ = std::max(0.0f, std::min(scroll_ - dy, maxScroll()));
    target_ = scroll_;
    // The focus follows into the visible rows, in its column.
    focused_ = FollowFocus(focused_, count_, m_.columns, scroll_, m_.cardH + m_.gap, area_.h, m_.gap, kGridLift);
    if (dy < 0 && before < maxScroll() && scroll_ >= maxScroll() - 0.5f && onNeedMore) onNeedMore();   // reached the bottom
    return true;
}

// ---- Row ----------------------------------------------------------------------------------

float Row::maxScroll() const {
    return (float)std::max(0, count_ * (itemW_ + gap_) - gap_ + 2 * kGridLift - area_.w);
}

void Row::layout(SDL_Rect area, int itemW, int itemH, int gap, int count) {
    itemW = std::max(1, itemW);
    const bool changed = area.w != area_.w || area.h != area_.h || itemW != itemW_ || itemH != itemH_ || gap != gap_;
    area_ = area;
    itemW_ = itemW;
    itemH_ = itemH;
    gap_ = gap;
    count_ = std::max(0, count);
    focused_ = ClampFocus(focused_, count_);
    if (changed && count_ > 0) {   // a different size: keep the focused item in view
        reveal(focused_);
        scroll_ = target_;
    }
    target_ = std::max(0.0f, std::min(target_, maxScroll()));
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll()));
}

SDL_Rect Row::itemRect(int index) const {
    return SDL_Rect{area_.x + kGridLift + index * (itemW_ + gap_) - (int)std::lround(scroll_), area_.y + (area_.h - itemH_) / 2, itemW_, itemH_};
}

// Scrolls just enough to bring the item fully into view, with a peek of the next one.
void Row::reveal(int index) {
    const float left = kGridLift + (float)index * (itemW_ + gap_);
    const float peek = std::min((float)gap_ + itemW_ * 0.25f, area_.w * 0.15f);
    target_ = RevealScroll(left, (float)itemW_, (float)area_.w, peek, target_, maxScroll());
}

void Row::setFocused(int index) {
    focused_ = ClampFocus(index, count_);
    gliding_ = false;
    if (count_ > 0) reveal(focused_);
}

void Row::render(SDL_Renderer* r, const std::function<void(int, SDL_Rect, bool)>& drawItem) {
    Ease(scroll_, target_, maxScroll(), tick_);
    if (gliding_) {
        focused_ = FollowFocus(focused_, count_, 1, scroll_, itemW_ + gap_, area_.w, gap_, kGridLift);
        if (std::fabs(scroll_ - target_) < 0.5f) gliding_ = false;
    }
    if (count_ <= 0 || !drawItem) return;
    SDL_Rect clip = area_;
    SDL_RenderSetClipRect(r, &clip);
    const int step = itemW_ + gap_;
    const int first = std::max(0, (int)std::floor((scroll_ - kGridLift) / step));
    const int last = std::min(count_ - 1, (int)std::floor((scroll_ + area_.w - kGridLift) / step));
    for (int i = first; i <= last; ++i) drawItem(i, itemRect(i), i == focused_);
    SDL_RenderSetClipRect(r, nullptr);
}

bool Row::handle(const SDL_Event& e) {
    if (IsActivate(e)) {
        if (count_ > 0 && onActivate) { onActivate(focused_); return true; }
        return false;
    }
    Dir d;
    if (!DirOf(e, d)) return false;
    if (d == Dir::Up) { if (onLeaveUp) { onLeaveUp(); return true; } return false; }
    if (d == Dir::Down) { if (onLeaveDown) { onLeaveDown(); return true; } return false; }
    const int next = MoveFocus(focused_, count_, count_, d);   // a single line: columns = count
    if (next != focused_) setFocused(next);
    else if (d == Dir::Right && count_ > 0 && onNeedMore) onNeedMore();   // already on the last item
    return true;
}

bool Row::scrollBy(int dx) {
    if (maxScroll() <= 0) return false;
    scroll_ = std::max(0.0f, std::min(scroll_ - dx, maxScroll()));
    target_ = scroll_;
    // The focus follows into view.
    focused_ = FollowFocus(focused_, count_, 1, scroll_, itemW_ + gap_, area_.w, gap_, kGridLift);
    gliding_ = false;
    return true;
}

void Row::fling(float vx) {
    if (maxScroll() <= 0) return;
    target_ = FlingTarget(scroll_, vx, maxScroll());
    gliding_ = target_ != scroll_;
}

}  // namespace ui
