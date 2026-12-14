#pragma once
#include <string>

// Pure helpers for the Linux desktop build (PLATFORM=linux): where its files go and what
// device it runs on. No SDL, no file access: Platform.cpp passes in the environment.
namespace Platform::Desktop {

// The writable data folder: xdgDataHome/Plunder when it is an absolute path, else
// home/.local/share/Plunder; "" with no usable home.
std::string DataDir(const char* xdgDataHome, const char* home);

// The installed read-only files: <prefix>/share/plunder when the binary is <prefix>/bin/<name>
// (/usr, the Flatpak's /app); else the binary's own folder (a build tree).
std::string ResourceDir(const std::string& exePath);

// Where console folders go: `configured` (config.json "rom_folder") without trailing slashes,
// else home/Emulation/roms (EmuDeck's); "" with neither.
std::string RomRoot(const std::string& configured, const char* home);

// A Steam Deck: DMI product name "Jupiter" (LCD) or "Galileo" (OLED), surrounding whitespace
// ignored, or SteamDeck=1 in the environment (set by Steam's gaming mode).
bool IsSteamDeck(const std::string& dmiProductName, const char* steamDeckEnv);

}  // namespace Platform::Desktop
