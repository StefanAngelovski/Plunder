#pragma once

// Pure layout maths shared by every screen: which size class a screen is, and how
// the app's unit canvas fits it. No SDL in here.
namespace ui {

// The screen class the UI adapts to: sizes and layouts are picked per class.
enum class SizeClass { Compact, Handheld, TV, Portrait };

// Settings -> Interface size. Overrides only apply to landscape screens.
enum class SizeOverride { Auto, Compact, Handheld, TV };

// Auto: Portrait when taller than wide; else TV on an Android TV or a short side of
// 1200 px or more; Compact below 600 px, and on squarish screens up to 800 px
// (720x720 handhelds); else Handheld. A non-Auto override replaces the landscape pick.
SizeClass PickSizeClass(int pxW, int pxH, bool isTv, SizeOverride override);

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
};

// The LayoutInfo for a class on a screen of pxW x pxH real pixels.
LayoutInfo MakeLayout(SizeClass cls, int pxW, int pxH);

}  // namespace ui
