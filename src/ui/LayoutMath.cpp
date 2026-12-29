#include "LayoutMath.h"
#include <algorithm>
#include <cmath>

namespace ui {

SizeClass PickSizeClass(int pxW, int pxH, bool isTv, SizeOverride override, bool compactDevice) {
    if (pxH > pxW) return SizeClass::Portrait;
    switch (override) {
        case SizeOverride::Compact: return SizeClass::Compact;
        case SizeOverride::Handheld: return SizeClass::Handheld;
        case SizeOverride::TV: return SizeClass::TV;
        case SizeOverride::Auto: break;
    }
    if (isTv || pxH >= 1200) return SizeClass::TV;
    if (compactDevice) return SizeClass::Compact;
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

bool TabBarVisible(SizeClass cls, bool controllerConnected) {
    return cls == SizeClass::Portrait && !controllerConnected;
}

LayoutInfo MakeLayout(SizeClass cls, int pxW, int pxH, bool tabBar) {
    LayoutInfo l{cls, CanvasFor(cls, pxW, pxH), 48, 104, 60, 16, 0};
    switch (cls) {
        case SizeClass::Compact: l.marginX = 24; l.headerH = 80; l.footerH = 48; l.gap = 12; break;
        case SizeClass::Handheld: break;
        case SizeClass::TV: l.marginX = 72; l.headerH = 120; l.footerH = 72; l.gap = 20; break;
        case SizeClass::Portrait: l.marginX = 24; l.headerH = 112; l.footerH = 60; l.gap = 16; break;
    }
    // The tab bar shows without a controller, and then the buttons' hints don't: no line for them.
    if (tabBar && cls == SizeClass::Portrait) { l.tabBarH = kTabBarHeight; l.footerH = kTabBarHeight + l.gap / 2; }
    return l;
}

const std::vector<int>& ZoomSteps() {
    static const std::vector<int> steps{50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200};
    return steps;
}

int ZoomIndex(int percent) {
    const std::vector<int>& s = ZoomSteps();
    int best = 0;
    for (int i = 1; i < (int)s.size(); ++i)
        if (std::abs(s[i] - percent) < std::abs(s[best] - percent)) best = i;
    return best;
}

int ZoomStep(int percent, int delta) {
    const std::vector<int>& s = ZoomSteps();
    if (delta > 0) {
        for (int v : s) if (v > percent) return v;
        return s.back();
    }
    if (delta < 0) {
        for (auto it = s.rbegin(); it != s.rend(); ++it) if (*it < percent) return *it;
        return s.front();
    }
    return s[ZoomIndex(percent)];
}

float DesktopBaseScale(int displayH) { return std::max(1.0f, displayH / 1440.0f); }

void DesktopWindowSize(int usableW, int usableH, int& w, int& h) {
    w = 1280;
    h = 720;
    if (usableW <= 0 || usableH <= 0) return;
    // 80% of the screen at 16:9; never below 1280x720 while that fits in 90% of it.
    const int fw = (int)std::lround(std::min(usableW * 0.8, usableH * 0.8 * 16.0 / 9.0));
    if (fw >= 1280 || 1280 > usableW * 0.9 || 720 > usableH * 0.9) {
        w = fw;
        h = (int)std::lround(fw * 9.0 / 16.0);
    }
}

Canvas DesktopCanvas(int pxW, int pxH, float basePpu, int zoomPercent) {
    pxW = std::max(pxW, 1);
    pxH = std::max(pxH, 1);
    float ppu = std::max(0.1f, basePpu) * ZoomStep(zoomPercent, 0) / 100.0f;
    int h = (int)std::lround(pxH / ppu);
    if (h < 540) { h = 540; ppu = pxH / 540.0f; }
    const int w = (int)std::lround(pxW / ppu);
    return {std::max(1, std::min(w, 4000)), h, ppu};
}

LayoutInfo MakeDesktopLayout(int pxW, int pxH, float basePpu, int zoomPercent, bool tabBar) {
    if (pxH > pxW) {
        LayoutInfo l = MakeLayout(SizeClass::Portrait, pxW, pxH, tabBar);
        l.desktop = true;
        return l;
    }
    const Canvas c = DesktopCanvas(pxW, pxH, basePpu, zoomPercent);
    const SizeClass cls = c.unitsH < 600 ? SizeClass::Compact : SizeClass::Handheld;
    LayoutInfo l = MakeLayout(cls, pxW, pxH);
    l.canvas = c;
    l.desktop = true;
    if (cls == SizeClass::Handheld) { l.marginX = 40; l.headerH = 80; l.footerH = 56; }
    l.topBarH = cls == SizeClass::Compact ? kTopBarHeightCompact : kTopBarHeight;
    return l;
}

TopBarPlan PlanTopBar(int width, int fixedW, int labelledTabsW, int iconTabsW, int wordmarkW) {
    if (fixedW + labelledTabsW + wordmarkW <= width) return {true, true};
    if (fixedW + labelledTabsW <= width) return {true, false};
    return {false, fixedW + iconTabsW + wordmarkW <= width};
}

// Handheld is the reference (the mockups' px at 1280x720); the other classes scale it.
KitMetrics KitFor(SizeClass cls) {
    switch (cls) {
        case SizeClass::Compact: return {48, 40, 32, 34, 40, 72, 24};
        case SizeClass::TV: return {62, 48, 38, 40, 48, 90, 30};
        case SizeClass::Portrait: return {52, 40, 32, 34, 40, 78, 24};   // 420 units wide: ~ the HomePhone mockup's px
        default: return {52, 40, 32, 34, 40, 76, 24};
    }
}

int SidebarWidth(SizeClass cls, int contentW) {
    const int w = cls == SizeClass::TV ? 300 : cls == SizeClass::Handheld ? 240 : 0;
    return w > 0 && contentW - w >= kMinListBesideSidebar ? w : 0;
}

int ColumnWidth(SizeClass cls) {
    switch (cls) {
        case SizeClass::TV: return 1000;
        case SizeClass::Compact: return 720;     // the whole canvas width: Compact fills it
        case SizeClass::Portrait: return 420;    // likewise
        default: return 820;
    }
}

KeyboardMetrics KeyboardFor(SizeClass cls, int availW) {
    KeyboardMetrics k{0, 50, 8, 16, 0, 0};
    int maxKeyW = 64;
    switch (cls) {
        case SizeClass::Compact: k.keyH = 36; k.gap = 5; k.pad = 8; maxKeyW = 56; break;
        case SizeClass::Portrait: k.keyH = 48; k.gap = 5; k.pad = 8; break;
        case SizeClass::TV: k.keyH = 60; k.gap = 10; k.pad = 20; maxKeyW = 76; break;
        case SizeClass::Handheld: break;
    }
    constexpr int cols = 10, rows = 4;
    k.keyW = std::max(1, std::min(maxKeyW, (availW - 2 * k.pad - (cols - 1) * k.gap) / cols));
    k.width = cols * k.keyW + (cols - 1) * k.gap + 2 * k.pad;
    k.height = rows * k.keyH + (rows - 1) * k.gap + 2 * k.pad;
    return k;
}

GridMetrics GridFor(int contentW, Art::CoverShape shape, Art::CardSize size, SizeClass cls) {
    const int gap = (cls == SizeClass::Compact || cls == SizeClass::Portrait) ? 16 : 24;
    int columns;
    if (cls == SizeClass::Portrait) {
        columns = size == Art::CardSize::Big ? 2 : size == Art::CardSize::Medium ? 3 : 4;
    } else {
        // Compact: the canvas is 540 units tall (Handheld 720), so the narrowest cards shrink by
        // 3/4 with it: cards take as much of the screen as on a handheld.
        const int widthFor = cls == SizeClass::Compact ? contentW * 4 / 3 : contentW;
        columns = Art::LayoutFor(shape, size, widthFor, gap).columns;
        if (cls == SizeClass::TV) columns += 1;
    }
    const Art::GridLayout g = Art::LayoutForColumns(shape, columns, contentW, gap);
    return {g.columns, g.cardW, g.cardH, g.artH, gap};
}

int MoveFocus(int index, int count, int columns, Dir dir) {
    if (count <= 0) return 0;
    columns = std::max(1, columns);
    index = std::max(0, std::min(index, count - 1));
    switch (dir) {
        case Dir::Left: return index % columns > 0 ? index - 1 : index;
        case Dir::Right: return index % columns < columns - 1 && index + 1 < count ? index + 1 : index;
        case Dir::Up: return index >= columns ? index - columns : -1;
        case Dir::Down:
            if (index + columns < count) return index + columns;
            if (index / columns < (count - 1) / columns) return count - 1;   // a shorter last row
            return count;
    }
    return index;
}

int ClampFocus(int index, int count) { return count > 0 ? std::max(0, std::min(index, count - 1)) : 0; }

float CenterScroll(float itemStart, float itemSize, float viewSize, float maxScroll) {
    return std::max(0.0f, std::min(itemStart - (viewSize - itemSize) / 2.0f, maxScroll));
}

float RevealScroll(float itemStart, float itemSize, float viewSize, float peek, float current, float maxScroll) {
    float s = current;
    if (itemStart - peek < s) s = itemStart - peek;
    else if (itemStart + itemSize + peek > s + viewSize) s = itemStart + itemSize + peek - viewSize;
    return std::max(0.0f, std::min(s, maxScroll));
}

namespace {
// A row counts as in view when at least this much is in view at the top / bottom edge.
constexpr float kVisibleAtTop = 0.2f, kVisibleAtBottom = 0.8f;   // as a fraction of a step
}  // namespace

int FollowFocus(int focused, int count, int columns, float scroll, int step, int viewSize, int gap, int lift) {
    if (count <= 0 || columns < 1 || step < 1) return 0;
    focused = ClampFocus(focused, count);
    const float s = scroll - lift;
    const int firstRow = std::max(0, (int)std::ceil((s - kVisibleAtTop * step) / step));
    const int lastRow = std::max(firstRow, (int)std::floor((s + viewSize + gap - kVisibleAtBottom * step) / step));
    const int row = std::min(std::max(focused / columns, firstRow), lastRow);
    return row == focused / columns ? focused : std::min(count - 1, row * columns + focused % columns);
}

int PageOf(int index, int itemsPerPage, int firstPage) {
    return firstPage + (itemsPerPage > 0 ? std::max(0, index) / itemsPerPage : 0);
}

}  // namespace ui

namespace ui {

bool InEdgeZone(int x, int edge) { return x >= 0 && x <= edge; }

bool IsEdgeSwipe(int startX, int x, int edge, int dist) {
    return InEdgeZone(startX, edge) && x - startX >= dist;
}

int MenuStep(int index, int count, int delta) {
    if (count <= 0) return 0;
    const int i = ClampFocus(index, count);
    return ((i + delta) % count + count) % count;
}

ListWindow ListWindowFor(int count, int rowH, int gap, int viewH, float offset, int cursor, bool reveal) {
    ListWindow w{0.0f, 0.0f, 0, -1, 0, -1};
    const int step = std::max(1, rowH + gap);
    const int contentH = count > 0 ? count * step - gap : 0;
    w.maxScroll = (float)std::max(0, contentH - viewH);
    if (reveal && count > 0) {
        const int c = std::max(0, std::min(count - 1, cursor));
        offset = RevealScroll((float)(c * step), (float)rowH, (float)viewH, 0.0f, offset, w.maxScroll);
    }
    w.offset = std::max(0.0f, std::min(offset, w.maxScroll));
    if (count <= 0) return w;
    auto row = [count](float f) { return std::max(0, std::min(count - 1, (int)f)); };
    const float s = (float)step;
    w.first = row(std::floor((w.offset - rowH) / s) + 1.0f);
    w.last = row(std::ceil((w.offset + viewH) / s) - 1.0f);
    w.firstFull = row(std::ceil(w.offset / s));
    w.lastFull = row(std::floor((w.offset + viewH - rowH) / s));
    if (w.firstFull > w.lastFull) w.firstFull = w.lastFull = row(std::round(w.offset / s));
    return w;
}

int KeepInWindow(int cursor, const ListWindow& w) {
    if (w.lastFull < w.firstFull) return cursor;
    return std::max(w.firstFull, std::min(w.lastFull, cursor));
}

}  // namespace ui

namespace ui {
float FlingTarget(float scroll, float vx, float maxScroll) {
    return std::max(0.0f, std::min(scroll - vx * 0.35f, std::max(0.0f, maxScroll)));
}
int TopBarStep(int slot, int delta, int count) {
    if (count <= 0) return -1;
    if (slot < 0) return 0;
    return std::max(0, std::min(count - 1, slot + delta));
}

bool ShowsPadHints(bool desktop, bool padConnected) { return !desktop || padConnected; }

}  // namespace ui
