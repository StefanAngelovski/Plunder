#include "Type.h"
#include <cmath>

namespace ui {
namespace {
SizeClass g_class = SizeClass::Handheld;

struct Row { int size; UiUtils::Weight weight; };
using W = UiUtils::Weight;

// Handheld sizes; the other classes derive from or override these.
constexpr Row kHandheld[] = {
    {56, W::ExtraBold},   // Display
    {44, W::ExtraBold},   // Title
    {24, W::Bold},        // Heading
    {17, W::Regular},     // Body
    {14, W::SemiBold},    // Label
    {13, W::Medium},      // Caption
};
// Compact (640x480-class screens): headlines shrink, small text grows to stay legible.
constexpr int kCompact[] = {44, 34, 22, 17, 15, 15};
}  // namespace

TextSpec SpecFor(Style style, SizeClass cls) {
    const int i = static_cast<int>(style);
    const Row& h = kHandheld[i];
    switch (cls) {
        case SizeClass::TV: return {static_cast<int>(std::lround(h.size * 1.2)), h.weight};
        case SizeClass::Compact: return {kCompact[i], h.weight};
        default: return {h.size, h.weight};   // Handheld, Portrait
    }
}

void SetCurrentSizeClass(SizeClass cls) { g_class = cls; }
SizeClass CurrentSizeClass() { return g_class; }

TTF_Font* Font(Style style) {
    const TextSpec s = SpecFor(style, g_class);
    return UiUtils::GetFont(s.size, s.weight);
}

}  // namespace ui
