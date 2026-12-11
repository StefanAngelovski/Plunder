// Pure UI maths tests (type scale, later layout). Built and run by tests/run.sh from the repo root.
#include <cstdio>
#include "../src/ui/Type.h"

// Type.cpp's Font() opens real fonts; the tests only need SpecFor, so stub the loader.
namespace UiUtils {
TTF_Font* GetFont(int, Weight) { return nullptr; }
}

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main() {
    using namespace ui;
    using W = UiUtils::Weight;
    CHECK((SpecFor(Style::Body, SizeClass::Handheld) == TextSpec{17, W::Regular}));
    CHECK((SpecFor(Style::Title, SizeClass::Handheld) == TextSpec{44, W::ExtraBold}));
    CHECK((SpecFor(Style::Label, SizeClass::Handheld) == TextSpec{14, W::SemiBold}));
    CHECK((SpecFor(Style::Display, SizeClass::Handheld) == TextSpec{56, W::ExtraBold}));
    CHECK((SpecFor(Style::Heading, SizeClass::Handheld) == TextSpec{24, W::Bold}));
    CHECK((SpecFor(Style::Caption, SizeClass::Handheld) == TextSpec{13, W::Medium}));
    const Style all[] = {Style::Display, Style::Title, Style::Heading, Style::Body, Style::Label, Style::Caption};
    for (Style s : all) {
        const TextSpec h = SpecFor(s, SizeClass::Handheld);
        CHECK(SpecFor(s, SizeClass::TV).size >= h.size * 1.15);
        CHECK(SpecFor(s, SizeClass::Compact).size >= 15);
        CHECK(SpecFor(s, SizeClass::Portrait) == h);
        CHECK(SpecFor(s, SizeClass::Compact).weight == h.weight);
    }
    if (failures == 0) std::printf("ui tests passed\n");
    return failures ? 1 : 0;
}
