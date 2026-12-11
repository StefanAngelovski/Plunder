#pragma once
#include "LayoutMath.h"

namespace ui {

// The app's current layout: class, canvas, margins. Screens read it and never test
// pixel sizes themselves. Handheld 1280x720 until MenuApplication sets the real one.
const LayoutInfo& Layout();
void SetLayout(const LayoutInfo& info);

}  // namespace ui
