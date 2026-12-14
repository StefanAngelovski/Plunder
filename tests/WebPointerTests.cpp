// The Linux browser's controller pointer and buttons (src/platform/WebPointer.h).
#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include "../src/platform/WebPointer.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
static bool near(float a, float b) { return std::fabs(a - b) < 0.5f; }

int main() {
    using namespace WebPointer;
    const Pointer start{500, 300};
    // Inside the dead zone (0.15) nothing moves.
    Pointer p = Move(start, 0.1f, -0.1f, 0, 0, 0.1f, 1280, 720);
    CHECK(near(p.x, 500) && near(p.y, 300));
    // Full stick for 0.1 s: 1400 px/s x 1^2 -> 140 px.
    p = Move(start, 1.0f, 0, 0, 0, 0.1f, 1280, 720);
    CHECK(near(p.x, 640) && near(p.y, 300));
    // Half way: speed follows the square (gentle near the middle for aiming at a checkbox).
    p = Move(start, 0, 0.5f, 0, 0, 0.1f, 1280, 720);
    CHECK(p.y > 300 && p.y < 340);
    // D-pad: 500 px/s.
    p = Move(start, 0, 0, -1, 0, 0.1f, 1280, 720);
    CHECK(near(p.x, 450));
    // Kept on the page.
    p = Move(Pointer{1270, 5}, 1, -1, 0, 0, 1.0f, 1280, 720);
    CHECK(near(p.x, 1279) && near(p.y, 0));

    // Scrolling with the right stick.
    CHECK(ScrollPixels(0.1f, 0.1f) == 0);
    CHECK(near(ScrollPixels(1.0f, 0.1f), 160));
    CHECK(near(ScrollPixels(-1.0f, 0.1f), -160));

    // Buttons per page kind (SDL's positional names: A is the south button).
    CHECK(ForButton(Mode::Page, SDL_CONTROLLER_BUTTON_A) == Action::Click);
    CHECK(ForButton(Mode::Page, SDL_CONTROLLER_BUTTON_B) == Action::Back);
    CHECK(ForButton(Mode::Page, SDL_CONTROLLER_BUTTON_START) == Action::Close);
    CHECK(ForButton(Mode::Page, SDL_CONTROLLER_BUTTON_Y) == Action::None);
    CHECK(ForButton(Mode::Trailer, SDL_CONTROLLER_BUTTON_A) == Action::PlayPause);
    CHECK(ForButton(Mode::Trailer, SDL_CONTROLLER_BUTTON_Y) == Action::Mute);
    CHECK(ForButton(Mode::Trailer, SDL_CONTROLLER_BUTTON_B) == Action::Close);
    CHECK(ForButton(Mode::Stage, SDL_CONTROLLER_BUTTON_Y) == Action::Mute);
    CHECK(ForButton(Mode::Stage, SDL_CONTROLLER_BUTTON_B) == Action::Close);
    CHECK(ForButton(Mode::Stage, SDL_CONTROLLER_BUTTON_A) == Action::None);

    if (failures == 0) std::printf("web pointer tests passed\n");
    return failures ? 1 : 0;
}
