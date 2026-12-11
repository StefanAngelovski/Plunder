#pragma once
#include <SDL2/SDL_ttf.h>
#include "LayoutMath.h"
#include "../utils/include/UiUtils.h"

// The type scale: six named styles, sized and weighted per screen class.
namespace ui {

enum class Style { Display, Title, Heading, Body, Label, Caption };

struct TextSpec {
    int size;                 // layout units (the UI is 720 units tall)
    UiUtils::Weight weight;
    bool operator==(const TextSpec& o) const { return size == o.size && weight == o.weight; }
};

// Pure: the size and weight of a style on a screen class.
TextSpec SpecFor(Style style, SizeClass cls);

// The class Font() uses (Handheld until a screen sets it).
void SetCurrentSizeClass(SizeClass cls);
SizeClass CurrentSizeClass();

// The font for a style at the current class.
TTF_Font* Font(Style style);

}  // namespace ui
