// Linux desktop helpers (src/platform/Desktop.h): data folder, installed resources, ROM root,
// Steam Deck check.
#include <cstdio>
#include <string>
#include "../src/platform/Desktop.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

using namespace Platform::Desktop;

int main() {
    // Data folder: $XDG_DATA_HOME/Plunder (absolute only), else ~/.local/share/Plunder.
    CHECK(DataDir("/x/data", "/home/u") == "/x/data/Plunder");
    CHECK(DataDir("", "/home/u") == "/home/u/.local/share/Plunder");
    CHECK(DataDir(nullptr, "/home/u") == "/home/u/.local/share/Plunder");
    CHECK(DataDir("relative", "/home/u") == "/home/u/.local/share/Plunder");
    CHECK(DataDir(nullptr, nullptr) == "");
    CHECK(DataDir(nullptr, "") == "");

    // Installed resources: <prefix>/share/plunder beside <prefix>/bin; else the binary's folder.
    CHECK(ResourceDir("/usr/bin/plunder") == "/usr/share/plunder");
    CHECK(ResourceDir("/app/bin/plunder") == "/app/share/plunder");
    CHECK(ResourceDir("/home/u/Plunder/build/linux/Plunder/Plunder") == "/home/u/Plunder/build/linux/Plunder");

    // ROM root: the configured folder (no trailing slashes), else ~/Emulation/roms.
    CHECK(RomRoot("/mnt/games/roms/", "/home/u") == "/mnt/games/roms");
    CHECK(RomRoot("", "/home/u") == "/home/u/Emulation/roms");
    CHECK(RomRoot("", nullptr) == "");

    // Steam Deck: DMI product name Jupiter (LCD) or Galileo (OLED), or SteamDeck=1.
    CHECK(IsSteamDeck("Jupiter\n", nullptr));
    CHECK(IsSteamDeck("Galileo", nullptr));
    CHECK(!IsSteamDeck("B550 AORUS ELITE\n", nullptr));
    CHECK(IsSteamDeck("", "1"));
    CHECK(!IsSteamDeck("", "0"));

    if (failures == 0) std::printf("desktop tests passed\n");
    return failures ? 1 : 0;
}
