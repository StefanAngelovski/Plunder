#pragma once
#include <string>

// Pure helpers for the desktop builds (PLATFORM=linux, PLATFORM=windows): where their files go and what
// device it runs on. No SDL, no file access: Platform.cpp passes in the environment.
namespace Platform::Desktop {

// The writable data folder: xdgDataHome/Plunder when it is an absolute path, else
// home/.local/share/Plunder; "" with no usable home.
std::string DataDir(const char* xdgDataHome, const char* home);

// The installed read-only files: <prefix>/share/plunder when the binary is <prefix>/bin/<name>
// (/usr, the Flatpak's /app); else the binary's own folder (a build tree).
std::string ResourceDir(const std::string& exePath);

// A file in the resource folder's top level that is the program, not something it reads:
// Plunder.exe and its DLLs (Windows), the Plunder binary or a .so (a Linux build tree). Not
// copied into the data folder (Windows loads the DLLs from beside the exe).
bool IsProgramFile(const std::string& name);

// Where console folders go: `configured` (config.json "rom_folder") without trailing slashes,
// else home/Emulation/roms (EmuDeck's); "" with neither.
std::string RomRoot(const std::string& configured, const char* home);

// A Steam Deck: DMI product name "Jupiter" (LCD) or "Galileo" (OLED), surrounding whitespace
// ignored, or SteamDeck=1 in the environment (set by Steam's gaming mode).
bool IsSteamDeck(const std::string& dmiProductName, const char* steamDeckEnv);

// Windows build: localAppData (%LOCALAPPDATA%)/Plunder with '/' separators; "" if it is unset or
// not absolute (a drive letter or a \\server share).
std::string WindowsDataDir(const char* localAppData);

// path with every '\' turned into '/', as the rest of the code writes paths.
std::string ForwardSlashes(std::string path);

}  // namespace Platform::Desktop
