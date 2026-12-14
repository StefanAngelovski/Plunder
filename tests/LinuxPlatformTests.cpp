// The Linux desktop build's Platform (src/platform/Platform.cpp built with -DPLUNDER_PLATFORM_LINUX).
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <SDL2/SDL.h>
#include "../src/platform/Platform.h"
#include "../src/app/ControllerButtons.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    char home[] = "/tmp/plunder_linux_home_XXXXXX";
    if (!mkdtemp(home)) return 1;
    setenv("HOME", home, 1);
    unsetenv("XDG_DATA_HOME");
    const std::string h = home;

    CHECK(Platform::Name() == std::string("Linux"));
    CHECK(Platform::ReleaseAsset() == std::string(""));
    CHECK(!Platform::SelfUpdates());
    // Data in ~/.local/share/Plunder, created on first use.
    CHECK(Platform::AppDir() == h + "/.local/share/Plunder");
    struct stat st{};
    CHECK(stat(Platform::AppDir().c_str(), &st) == 0 && S_ISDIR(st.st_mode));
    // Console folders: ES-DE / EmuDeck names under ~/Emulation/roms.
    CHECK(Platform::RomFolder("MD") == "megadrive");
    CHECK(Platform::RomFolder("WS") == "wonderswan");
    CHECK(Platform::RomFolder("GAMECUBE") == "gc");
    CHECK(Platform::RomFolder("GBA") == "gba");
    CHECK(Platform::RomFolder("@windows") == "windows");
    CHECK(Platform::DefaultRomDir("GBA") == h + "/Emulation/roms/gba");
    CHECK(Platform::RomDir("GBA") == h + "/Emulation/roms/gba");   // created on first use
    CHECK(stat((h + "/Emulation/roms/gba").c_str(), &st) == 0 && S_ISDIR(st.st_mode));

    // Desktop SDL reports pad buttons by position, named after Xbox's: the south button (A on an
    // Xbox pad and a Steam Deck) is SDL's A, and confirms.
    CHECK((int)BUTTON_A == (int)SDL_CONTROLLER_BUTTON_A);
    CHECK((int)BUTTON_B == (int)SDL_CONTROLLER_BUTTON_B);
    CHECK((int)BUTTON_X == (int)SDL_CONTROLLER_BUTTON_X);
    CHECK((int)BUTTON_Y == (int)SDL_CONTROLLER_BUTTON_Y);

    // No X display (a pure Wayland session, a container): no built-in browser, so the checks and
    // trailers stay hidden and the app gets every event.
    unsetenv("DISPLAY");
    Platform::AttachWindow(nullptr);
    CHECK(!Platform::CanVerifyInBrowser());
    CHECK(!Platform::CanPlayTrailers());
    CHECK(!Platform::CanPlayInlineTrailers());
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_ESCAPE;
    CHECK(!Platform::WebTakesEvent(key));
    Platform::PumpWeb();   // harmless without a browser

    if (failures == 0) std::printf("linux platform tests passed\n");
    return failures ? 1 : 0;
}
