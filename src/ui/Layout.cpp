#include "Layout.h"

namespace ui {
namespace {
LayoutInfo g_layout = MakeLayout(SizeClass::Handheld, 1280, 720);
}

const LayoutInfo& Layout() { return g_layout; }
void SetLayout(const LayoutInfo& info) { g_layout = info; }

}  // namespace ui
