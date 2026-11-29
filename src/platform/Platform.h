#pragma once
#include <string>
#include <vector>

// Everything that differs between the operating systems Plunder ships for.
// The build picks one with `make PLATFORM=...` (see Makefile):
//
//   trimui  (default)  Trimui stock OS and CrossMix OS: app in /mnt/SDCARD/Apps/Plunder,
//                      ROMs in /mnt/SDCARD/Roms/<GBA|SFC|MD...>
//   knulli             Knulli: app in /userdata/roms/ports/Plunder (started by
//                      ports/Plunder.sh), ROMs in /userdata/roms/<gba|snes|megadrive...>
//
// Internally a console is identified by its Trimui stock folder name ("GBA",
// "SFC", "MD"; see consolePolicies/ConsoleFolderMap.h). RomFolder() turns that
// into the folder name used on this OS.
namespace Platform {

// "Trimui" or "Knulli".
const char* Name();

// Folder the app runs from (holds the binary, config.json, images/, cache/...).
// Found from the running executable, so it works wherever the app is installed.
const std::string& AppDir();
// AppDir() + "/" + relative.
std::string AppPath(const std::string& relative);

// Folder name for a console on this OS ("GBA" -> "gba" on Knulli); "" if this
// OS has no folder for it.
std::string RomFolder(const std::string& consoleId);
// Existing folder to save a console's ROMs in, searched under this OS's ROM
// roots; "" if there is none (nothing to put the game in).
std::string RomDir(const std::string& consoleId);

// Name of this OS's build in a GitHub release ("Plunder.zip", "Plunder_Knulli.zip").
const char* ReleaseAsset();

// Called after a ROM was added, so the OS's game list picks it up.
void RomsChanged();

}  // namespace Platform
