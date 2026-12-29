#pragma once
#include "../art/CoverShape.h"
#include <vector>

// Pure layout maths shared by every screen: which size class a screen is, and how
// the app's unit canvas fits it. No SDL in here.
namespace ui {

// The screen class the UI adapts to: sizes and layouts are picked per class.
enum class SizeClass { Compact, Handheld, TV, Portrait };

// Settings -> Interface size. Overrides only apply to landscape screens.
enum class SizeOverride { Auto, Compact, Handheld, TV };

// Auto: Portrait when taller than wide; else TV on an Android TV or a short side of
// 1200 px or more; Compact on Trimui and Knulli handhelds and on Android phones (compactDevice,
// see Platform::PrefersCompact), below 600 px, and on squarish screens up to 800 px (720x720
// handhelds); else Handheld. A non-Auto override replaces the landscape pick.
SizeClass PickSizeClass(int pxW, int pxH, bool isTv, SizeOverride override, bool compactDevice = false);

// The canvas in layout units, and how many real pixels one unit is.
struct Canvas {
    int unitsW, unitsH;
    float pxPerUnit;
};

// Landscape: Compact is 540 units tall, Handheld and TV 720; the width follows the
// screen's shape, clamped to [the height, 2400]. Portrait: 420 units wide, the
// height follows the shape, clamped to [420, 1400]. When a clamp bites, the canvas
// is smaller than the screen and SDL letterboxes it.
Canvas CanvasFor(SizeClass cls, int pxW, int pxH);

struct LayoutInfo {
    SizeClass cls;
    Canvas canvas;
    int marginX, headerH, footerH, gap;
    int tabBarH;   // the portrait tab bar's height, 0 when hidden; already part of footerH
    bool desktop = false;   // a PC window (MakeDesktopLayout): a slimmer header
    // The top bar's height (the Guide menu's destinations across the top of a PC window in landscape),
    // 0 when hidden. Screens draw below it: SCREEN_H is the canvas less this, and MenuSystem moves
    // their drawing (and Touch their tap targets) down by it.
    int topBarH = 0;
};

// The top bar's height in units on a PC window: Handheld, and a small (Compact) window.
constexpr int kTopBarHeight = 60, kTopBarHeightCompact = 50;

// What fits in the top bar, `width` units wide: `fixedW` is what always shows (the badge, the right-hand
// controls, gaps), the tabs take `labelledTabsW` with their names or `iconTabsW` as icons, and the
// "Plunder" wordmark `wordmarkW`. Names come first, then the wordmark.
struct TopBarPlan { bool labels; bool wordmark; };
TopBarPlan PlanTopBar(int width, int fixedW, int labelledTabsW, int iconTabsW, int wordmarkW);
// The top bar's keyboard / D-pad focus: the slot after a Left (-1) / Right (+1) among `count`
// (tabs, then the round buttons); stops at the ends. slot < 0 (none yet): the first.
int TopBarStep(int slot, int delta, int count);
// Controller button hints (the footer's "A Open  B Back"): a PC window shows them only while a
// controller is connected; handhelds and TVs always do.
bool ShowsPadHints(bool desktop, bool padConnected);

// Height of the portrait tab bar in units (HomePhone mockup: 82).
constexpr int kTabBarHeight = 82;
// The tab bar shows in Portrait only, and not while a game controller is connected.
bool TabBarVisible(SizeClass cls, bool controllerConnected);

// The LayoutInfo for a class on a screen of pxW x pxH real pixels. With tabBar (and only
// in Portrait) footerH is the tab bar plus a small gap (no hint line without a controller), so screens lay out above it.
LayoutInfo MakeLayout(SizeClass cls, int pxW, int pxH, bool tabBar = false);

// --- Desktop zoom (a PC window, like a browser's Ctrl + / Ctrl -) --------------------------

// The zoom steps in percent, 50 .. 200 (100 is the default).
const std::vector<int>& ZoomSteps();
// From `percent`, the next step up (delta > 0) or down (delta < 0), stopping at the ends; an
// off-step value moves to the next step its way. delta 0: the nearest step (a tie goes down).
int ZoomStep(int percent, int delta);
// The index in ZoomSteps() of ZoomStep(percent, 0).
int ZoomIndex(int percent);
// Pixels per unit at 100% on a monitor displayH pixels tall: 1 up to 1440, then in proportion.
float DesktopBaseScale(int displayH);
// A PC window's first size for a screen whose usable area is usableW x usableH pixels.
void DesktopWindowSize(int usableW, int usableH, int& w, int& h);
// A PC window's canvas: basePpu * zoom / 100 pixels per unit, the window's shape. Never under 540
// units tall (a small window zooms out to fit) nor over 4000 wide (SDL letterboxes the rest).
Canvas DesktopCanvas(int pxW, int pxH, float basePpu, int zoomPercent);
// The layout for a PC window: Handheld on DesktopCanvas, Compact when it is under 600 units tall,
// Portrait (MakeLayout's) when the window is taller than wide; desktop = true, a slimmer header.
LayoutInfo MakeDesktopLayout(int pxW, int pxH, float basePpu, int zoomPercent, bool tabBar = false);

// Sizes of the components on the current size class (units). Screens use them to
// place things next to a component before drawing it (heights, a right-aligned row).
struct KitMetrics {
    int buttonH;       // Button (and the square Icon button)
    int smallButtonH;  // ListRow's trailing buttons
    int chipH, pillH, segmentedH;
    int rowH;          // a ListRow with two lines of text
    int glyph;         // HintBar glyph diameter
};
// Pure: the component sizes on a size class (Handheld is the reference).
KitMetrics KitFor(SizeClass cls);

// --- Lists and forms ---------------------------------------------------------------------

// The group sidebar beside a settings list, when the content is contentW units wide: Handheld
// 240, TV 300, and only if the list beside it keeps at least kMinListBesideSidebar units;
// else 0 (no sidebar: Compact, Portrait, narrow canvases).
constexpr int kMinListBesideSidebar = 820;
int SidebarWidth(SizeClass cls, int contentW);
// The widest a column of text and fields gets (forms, help text): wider than this reads badly.
// Callers clamp it to the content width.
int ColumnWidth(SizeClass cls);
// The gamepad keyboard (OnscreenKeyboard): 4 rows of at most 10 keys, keyW x keyH with `gap`
// between them, `pad` around them in its panel; width x height is the whole panel.
struct KeyboardMetrics { int keyW, keyH, gap, pad, width, height; };
// Pure: the keyboard for a space availW units wide. The keys narrow to fit it (Portrait's
// 420-unit canvas) and stop growing on wide screens; Compact's are shorter (its canvas is
// 540 units tall), never under 36.
KeyboardMetrics KeyboardFor(SizeClass cls, int availW);

// --- Card grids and focus ----------------------------------------------------------------

// A grid of cards in a content area contentW units wide: gap between cards, columns per
// row, and the card size (cover artH tall, plus the title strip and padding).
struct GridMetrics { int columns, cardW, cardH, artH, gap; };

// Art::LayoutFor's grid, then per class: Compact with the narrowest card widths x 3/4 (its
// canvas is 540 units tall, not 720), TV one more column; Portrait is fixed at 2 / 3 / 4
// columns for Big / Medium / Small. Cards are
// resized for the final column count, keeping the cover proportions.
GridMetrics GridFor(int contentW, Art::CoverShape shape, Art::CardSize size, SizeClass cls);

enum class Dir { Up, Down, Left, Right };

// Where the focus goes from `index` in a grid of `count` items, `columns` wide. Left and
// Right stop at the row ends; Down into a shorter last row lands on its last item.
// Up from the first row returns -1 (leave the grid upward); Down from the last row
// returns `count` (the next page is needed). Otherwise the new index.
int MoveFocus(int index, int count, int columns, Dir dir);

// The page number of item `index` when pages hold itemsPerPage items, the first being firstPage.
int PageOf(int index, int itemsPerPage, int firstPage);

// Index and scroll maths shared by Grid and Row (a Row is a one-column list of items).

// The focus index kept inside [0, count - 1]; 0 when there are no items.
int ClampFocus(int index, int count);

// The scroll offset that centres an item (itemStart..itemStart+itemSize, in content
// coordinates) in a view viewSize long, kept within [0, maxScroll].
float CenterScroll(float itemStart, float itemSize, float viewSize, float maxScroll);

// The least scroll change from `current` that shows the whole item plus `peek` beyond it
// on each side, within [0, maxScroll].
float RevealScroll(float itemStart, float itemSize, float viewSize, float peek, float current, float maxScroll);

// A vertical list of `count` rows, rowH tall and gap apart, in a view viewH tall: its scroll
// offset (clamped to [0, maxScroll]) and the rows in view. reveal: the offset moved the least
// that shows row `cursor` whole (the D-pad moved it); else left where a drag put it.
struct ListWindow {
    float offset, maxScroll;
    int first, last;           // rows at least partly in view (none: last < first)
    int firstFull, lastFull;   // rows wholly in view (a view shorter than a row: the nearest row)
};
ListWindow ListWindowFor(int count, int rowH, int gap, int viewH, float offset, int cursor, bool reveal);
// The cursor moved onto the nearest row wholly in view (after a drag scrolled it away).
int KeepInWindow(int cursor, const ListWindow& w);

// After a drag to `scroll`: the focused item, moved (in its column) to the nearest row
// that is at least ~80% in view. Items are `step` apart (card + gap) from `lift` on;
// the view is viewSize long.
int FollowFocus(int focused, int count, int columns, float scroll, int step, int viewSize, int gap, int lift);
// Where a sideways row glides to after a flick at vx (pixels a second, + = finger moving right):
// against the finger, about a third of a second's worth, within 0..maxScroll.
float FlingTarget(float scroll, float vx, float maxScroll);

// --- The Guide menu --------------------------------------------------------------------

// A finger that went down at x = startX and is now at x (canvas units) has swiped in from
// the left edge: it started within `edge` units of it and moved right by `dist` or more.
bool IsEdgeSwipe(int startX, int x, int edge = 16, int dist = 60);
// Is x (canvas units) in the strip along the left edge where a swipe may start?
bool InEdgeZone(int x, int edge = 16);

// Which navigation a background load belongs to. The stack is cleared (the Guide menu)
// -> bump(); a load takes current() when it starts and its result is dropped if stale().
struct NavToken {
    unsigned gen = 0;
    unsigned current() const { return gen; }
    void bump() { ++gen; }
    bool stale(unsigned captured) const { return captured != gen; }
};

// The menu's focus moved by delta (+1 down, -1 up) in a list of `count`, wrapping at the ends.
int MenuStep(int index, int count, int delta);

}  // namespace ui
