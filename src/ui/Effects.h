#pragma once

namespace ui {

// Watches frame times; "slow" once the average of the last 120 frames passes 25 ms.
// It stays slow once tripped (so effects don't flicker on and off) until reset().
class FrameMonitor {
public:
    static constexpr int kWindow = 120;
    static constexpr float kSlowMs = 25.0f;
    void add(float ms);
    // Ignore the next n add() calls (startup and resize stalls: texture uploads).
    void skipNext(int n) { skip_ = n; }
    bool slow() const { return slow_; }
    void reset();
private:
    float ring_[kWindow] = {};
    int count_ = 0, next_ = 0;
    double sum_ = 0;
    int skip_ = 0;
    bool slow_ = false;
};

// The app-wide monitor that MenuApplication feeds.
FrameMonitor& EffectsFrameMonitor();

// True if the expensive effects (blur, glow, soft shadows) should be drawn.
// Settings "Reduce effects": On -> false, Off -> true, Auto -> true until the monitor says slow.
bool EffectsOn();

}  // namespace ui
