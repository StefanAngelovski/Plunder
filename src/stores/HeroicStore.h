#pragma once
// Epic, GOG and Amazon games through Heroic Games Launcher, where the user signs in (and keeps
// the Wine / Proton set-up). Plunder reads Heroic's library caches and install lists:
//   <config>/store_cache/legendary_library.json, gog_library.json, nile_library.json  (owned)
//   <config>/legendaryConfig/legendary/installed.json, gog_store/installed.json,
//   nile_config/nile/installed.json                                                   (installed)
// and starts games through Heroic: heroic://launch?appName=<id>&runner=<legendary|gog|nile>.
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

// Heroic's config folders that exist: $XDG_CONFIG_HOME/heroic (or ~/.config/heroic) and the Flatpak's.
std::vector<std::string> HeroicConfigDirs(const std::string& home, const char* xdgConfigHome);

// The games of one Heroic config folder.
std::vector<StoreGame> ReadHeroic(const std::string& configDir);

// "%20"-style escaping for a URI's query value.
std::string UriEscape(const std::string& s);

}  // namespace Stores
