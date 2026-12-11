#include "Effects.h"
#include "Prefs.h"

namespace ui {

void FrameMonitor::add(float ms) {
    sum_ += ms - ring_[next_];
    ring_[next_] = ms;
    next_ = (next_ + 1) % kWindow;
    if (count_ < kWindow) ++count_;
    if (count_ == kWindow && sum_ / kWindow > kSlowMs) slow_ = true;
}

void FrameMonitor::reset() {
    for (float& f : ring_) f = 0;
    count_ = next_ = 0;
    sum_ = 0;
    slow_ = false;
}

FrameMonitor& EffectsFrameMonitor() {
    static FrameMonitor m;
    return m;
}

bool EffectsOn() {
    switch (Prefs::Instance().reduceEffects()) {
        case Tristate::On: return false;
        case Tristate::Off: return true;
        default: return !EffectsFrameMonitor().slow();
    }
}

}  // namespace ui
