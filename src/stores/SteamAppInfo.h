#pragma once
// Steam's binary app cache (steam/appcache/appinfo.vdf): each app's name and type
// ("game", "dlc", "tool", "demo", ...), for the games Steam knows about.
// Formats 0x27-0x29 (Steam's 2022-2026 clients; 0x29 keeps keys in a string table at the end).
#include <cstdint>
#include <map>
#include <vector>
#include <string>

#include "Vdf.h"

namespace Stores {

struct SteamAppInfo {
    std::string name;
    std::string type;   // lower case: "game", "dlc", "tool", "demo", "application", ...
};

// Every app in the file, by app id. Empty if the file is missing or in a format not known.
// `wanted`, when not empty, keeps only those app ids (the others are skipped, not parsed).
std::map<uint32_t, SteamAppInfo> ReadSteamAppInfo(const std::string& path, const std::map<uint32_t, bool>* wanted = nullptr);

// One app's binary KeyValues (the part after an entry's header), as a VdfNode tree.
// `strings`: the string table (format 0x29), else keys are inline. For tests and the reader.
VdfNode ParseBinaryVdf(const unsigned char* data, size_t size, const std::vector<std::string>* strings);

}  // namespace Stores
