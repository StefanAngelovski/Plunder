#pragma once
// Steam's games from the Steam client's own files; no sign-in and no Web API key.
//   installed:  <library>/steamapps/appmanifest_<id>.acf (the libraries: steamapps/libraryfolders.vdf)
//   owned:      the signed-in user's localconfig.vdf apps and the games Steam keeps library art for
//               (appcache/librarycache), kept when appcache/appinfo.vdf calls them a game
// Steam does the rest: Play is steam://rungameid/<id>, Install steam://install/<id> (Steam
// downloads it), the store page steam://store/<id>.
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

// Steam folders that exist under `home`: the native client, ~/.steam links, the Flatpak and the Snap.
// Each folder once (links resolved).
std::vector<std::string> SteamRoots(const std::string& home);

// The games of one Steam folder, A-Z by nothing in particular (StoreLibrary sorts).
std::vector<StoreGame> ReadSteam(const std::string& root);

}  // namespace Stores
