#pragma once
#include <SDL2/SDL_ttf.h>
#include "Layout.h"
#include "../utils/include/UiUtils.h"

// The type scale: eight named styles, sized and weighted per screen class. Headline sits
// between Title and Heading (the portrait hero's title), Subheading between Heading and Body
// (Home's row headings, the greeting, deeper headings in patch notes).
namespace ui {

enum class Style { Display, Title, Headline, Heading, Subheading, Body, Label, Caption };

struct TextSpec {
    int size;                 // layout units (the UI is 720 units tall)
    UiUtils::Weight weight;
    bool operator==(const TextSpec& o) const { return size == o.size && weight == o.weight; }
};

// Pure: the size and weight of a style on a screen class.
TextSpec SpecFor(Style style, SizeClass cls);

// The font for a style at the current class (ui::Layout().cls).
TTF_Font* Font(Style style);
// The same size with another weight (a bold Body for a row's title).
TTF_Font* Font(Style style, UiUtils::Weight weight);

}  // namespace ui
