#include "InlineTrailerMath.h"
#include <algorithm>
#include <cmath>

namespace ui {

float UnitScale(int outW, int outH, int logicalW, int logicalH) {
    if (outW <= 0 || outH <= 0 || logicalW <= 0 || logicalH <= 0) return 1.0f;
    return std::min((float)outW / logicalW, (float)outH / logicalH);
}

PxRect UnitRectToPixels(URect r, int outW, int outH, int logicalW, int logicalH) {
    const float s = UnitScale(outW, outH, logicalW, logicalH);
    const float offX = (outW - logicalW * s) / 2.0f, offY = (outH - logicalH * s) / 2.0f;
    const int x0 = (int)std::lround(offX + r.x * s), y0 = (int)std::lround(offY + r.y * s);
    const int x1 = (int)std::lround(offX + (r.x + r.w) * s), y1 = (int)std::lround(offY + (r.y + r.h) * s);
    return {x0, y0, x1 - x0, y1 - y0};
}

void RestTracker::Observe(int focus, URect rect, long long nowMs) {
    if (valid_ && focus == focus_ && rect.x == rect_.x && rect.y == rect_.y && rect.w == rect_.w && rect.h == rect_.h) return;
    valid_ = true;
    focus_ = focus;
    rect_ = rect;
    since_ = nowMs;
}

long long RestTracker::RestedMs(long long nowMs) const {
    return valid_ ? std::max(0LL, nowMs - since_) : 0;
}

static bool allowed(const TrailerContext& c) {
    return c.supported && c.effectsOn && c.cardFocused && !c.menuOpen && !c.dialogOpen && !c.backgrounded;
}

bool ShouldLookUpTrailer(const TrailerContext& c) { return allowed(c) && c.restedMs >= kTrailerLookupMs; }

bool ShouldShowTrailer(const TrailerContext& c) { return allowed(c) && c.hasTrailer && c.restedMs >= kTrailerRestMs; }

int TrailerCard(bool pointerInUse, int focused, int hovered) { return pointerInUse ? hovered : focused; }

}  // namespace ui
