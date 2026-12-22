#pragma once
// A downloaded game's RetroAchievements hash: how its servers recognise the exact version.
#include <string>
#include <vector>

namespace Retro {

// The hash of the game at `path` for RetroAchievements' console `console` (32 hex digits), ""
// when it can't be hashed (missing, unknown console, a format rcheevos can't read such as CHD).
// A zipped ROM (.zip / .7z, for consoles other than arcade, where the zip is the game) is hashed
// by its biggest file, as emulators load it.
std::string HashRom(int console, const std::string& path);
// The first of a finished download's files (or folders: their disc sheets first) that hashes.
std::string HashInstalled(int console, const std::vector<std::string>& files);

}  // namespace Retro
