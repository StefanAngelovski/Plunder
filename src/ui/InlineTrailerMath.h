#pragma once
// The pure rules of the trailers that play inside game cards: where the card is on the
// real screen, how long focus has rested, and whether a trailer should show or be looked up.
// The Android view itself is in Platform (PlatformTrailer.cpp) and PlunderActivity.java.

namespace ui {

struct URect { int x, y, w, h; };    // layout units
struct PxRect { int x, y, w, h; };   // real screen pixels

// SDL scales the logical (unit) canvas to the output by the smaller of the two ratios and centers it.
float UnitScale(int outW, int outH, int logicalW, int logicalH);
PxRect UnitRectToPixels(URect r, int outW, int outH, int logicalW, int logicalH);

// How long focus has rested on one card that has not moved (a scroll or a resize moves it).
class RestTracker {
public:
    void Observe(int focus, URect rect, long long nowMs);
    long long RestedMs(long long nowMs) const;   // 0 before the first Observe or after Reset
    void Reset() { valid_ = false; }
private:
    bool valid_ = false;
    int focus_ = -1;
    URect rect_{0, 0, 0, 0};
    long long since_ = 0;
};

constexpr int kTrailerRestMs = 1000;     // focus rests this long before the trailer starts
constexpr int kTrailerLookupMs = 300;    // and the media lookup starts a little earlier

struct TrailerContext {
    bool supported = false;      // Platform::CanPlayInlineTrailers()
    bool effectsOn = false;      // ui::EffectsOn(): Reduce effects On means no inline trailers
    bool cardFocused = false;    // a card has focus (not the controls row, a keyboard, the search bar)
    bool hasTrailer = false;     // the media lookup found one for this game
    bool menuOpen = false;       // the Guide menu
    bool dialogOpen = false;     // a dialog / filter form
    bool backgrounded = false;   // the app is paused
    long long restedMs = 0;
};

bool ShouldLookUpTrailer(const TrailerContext& c);
bool ShouldShowTrailer(const TrailerContext& c);

// Which card's trailer plays (-1: none): the focused card, or while a PC's mouse is in use (focus
// hidden) the card under the pointer.
int TrailerCard(bool pointerInUse, int focused, int hovered);

}  // namespace ui
