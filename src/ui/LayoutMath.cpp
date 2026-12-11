#include "LayoutMath.h"
#include <algorithm>
#include <cmath>

namespace ui {

SizeClass PickSizeClass(int pxW, int pxH, bool isTv, SizeOverride override) {
    if (pxH > pxW) return SizeClass::Portrait;
    switch (override) {
        case SizeOverride::Compact: return SizeClass::Compact;
        case SizeOverride::Handheld: return SizeClass::Handheld;
        case SizeOverride::TV: return SizeClass::TV;
        case SizeOverride::Auto: break;
    }
    if (isTv || pxH >= 1200) return SizeClass::TV;
    const bool squarish = pxH <= 800 && pxW * 10 <= pxH * 11;   // 720x720
    if (pxH < 600 || squarish) return SizeClass::Compact;
    return SizeClass::Handheld;
}

Canvas CanvasFor(SizeClass cls, int pxW, int pxH) {
    pxW = std::max(pxW, 1);
    pxH = std::max(pxH, 1);
    if (cls == SizeClass::Portrait) {
        // 420 wide: text on a phone reads like the HomePhone mockup (a 390 css px screen).
        const float ppu = pxW / 420.0f;
        const int h = (int)std::lround(pxH / ppu);
        return {420, std::max(420, std::min(h, 1400)), ppu};
    }
    const int unitsH = cls == SizeClass::Compact ? 540 : 720;
    const float ppu = pxH / (float)unitsH;
    const int w = (int)std::lround(pxW / ppu);
    return {std::max(unitsH, std::min(w, 2400)), unitsH, ppu};
}

LayoutInfo MakeLayout(SizeClass cls, int pxW, int pxH) {
    LayoutInfo l{cls, CanvasFor(cls, pxW, pxH), 48, 104, 60, 16};
    switch (cls) {
        case SizeClass::Compact: l.marginX = 24; l.headerH = 80; l.footerH = 48; l.gap = 12; break;
        case SizeClass::Handheld: break;
        case SizeClass::TV: l.marginX = 72; l.headerH = 120; l.footerH = 72; l.gap = 20; break;
        case SizeClass::Portrait: l.marginX = 24; l.headerH = 112; l.footerH = 60; l.gap = 16; break;
    }
    return l;
}

}  // namespace ui
