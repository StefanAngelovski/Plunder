#pragma once
// The PC stores' native Windows launchers, for the Windows build's Library. Each reader takes
// what the launcher leaves on disk (or in the registry, read by WindowsRegistry.cpp and passed
// in here), so all of this builds and is tested on Linux too:
//   Epic Games Launcher  <ProgramData>/Epic/EpicGamesLauncher/Data/Manifests/*.item (installed);
//                        the new launcher (late 2026): <LocalAppData>/com.epicgames.eglv2 (owned + installed)
//   GOG Galaxy 2.0       <ProgramData>/GOG.com/Galaxy/storage/galaxy-2.0.db (owned + installed),
//                        plus HKLM\SOFTWARE\GOG.com\Games (games installed without Galaxy)
//   itch app             <AppData>/itch/db/butler.db (owned + installed)
//   Ubisoft Connect      HKLM\SOFTWARE\Ubisoft\Launcher\Installs (installed)
//   EA app               uninstall entries from Electronic Arts with __Installer/installerdata.xml
//                        in the game folder (installed; the EA app's own list is encrypted)
// Steam on Windows uses the same files as on Linux (SteamStore), found from the registry.
// The SQLite readers need PLUNDER_HAVE_SQLITE; without it they find nothing.
#include <map>
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

// A local program as a launch "URI" (run:<exe>?args=..&dir=..), so it travels like the others.
// Only the Windows build starts these (Launch); the exe comes from the launchers' own records.
std::string RunUri(const std::string& exe, const std::string& args, const std::string& dir);
bool ParseRunUri(const std::string& uri, std::string& exe, std::string& args, std::string& dir);

// Epic: one game per manifest that is a finished, base-game install. Its cover comes from the
// launcher's catalog cache (<ProgramData>/Epic/EpicGamesLauncher/Data/Catalog/catcache.bin; ""
// or missing = no covers), found by the manifest's CatalogItemId.
std::vector<StoreGame> ReadEpicManifests(const std::string& manifestsDir, const std::string& catalogCache = "");
// The new Epic Games Launcher's folder (<LocalAppData>/com.epicgames.eglv2):
//   installations.jsonl                     the installs (a header line, then one JSON object per
//                                           install; a game's extra parts name their parentInstallationId)
//   cache/prod/catalog-cache.json           titles, categories and box art, by catalog item id
//   cache/prod/account/<id>/library-cache.json   the account's games (owned)
//   cache/prod/whole-build-size-cache.json  install sizes, by "<namespace>:<item id>:<app name>"
// Base games only (no DLC, engines or tools). Started and installed through the launcher's links.
std::vector<StoreGame> ReadEpicV2(const std::string& dir);

// catcache.bin's text (base64 of a JSON array of catalog items): item id -> its box art, the
// tall one (DieselGameBoxTall) where there is one, else the wide one (DieselGameBox).
std::map<std::string, std::string> EpicCatalogCovers(const std::string& catcacheText);

// GOG games the registry lists (HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\<id>).
struct GogInstall {
    std::string id, title, path, exe, args, workingDir;
};
// Galaxy's database (may be "" or missing) plus the registry's installs. `galaxyExe`: the
// GalaxyClient.exe to start games and installs through ("" = none; installed games then start
// from their own exe).
std::vector<StoreGame> ReadGog(const std::string& galaxyDb, const std::vector<GogInstall>& registry,
                               const std::string& galaxyExe);

// The itch app's butler.db: games with a download key or a cave (install).
std::vector<StoreGame> ReadItchApp(const std::string& butlerDb);

struct UbisoftInstall {
    std::string id, title, dir;   // title from the uninstall entry; "" = the folder's name
};
std::vector<StoreGame> UbisoftGames(const std::vector<UbisoftInstall>& installs);

struct EaInstall {
    std::string title, dir;
    std::string installerXml;   // the text of <dir>/__Installer/installerdata.xml
};
std::vector<StoreGame> EaGames(const std::vector<EaInstall>& installs);
// The first offer id (<contentID>Origin.OFR.50.0001234</contentID>) in installerdata.xml.
std::string EaOfferId(const std::string& installerXml);

// What WindowsRegistry.cpp reads (empty off Windows).
struct WindowsRegistry {
    std::string steamPath;    // HKCU\Software\Valve\Steam\SteamPath
    std::string galaxyExe;    // GOG Galaxy's client, if installed
    std::vector<GogInstall> gog;
    std::vector<UbisoftInstall> ubisoft;
    std::vector<EaInstall> ea;
};
WindowsRegistry ReadWindowsRegistry();

// Folders the Windows readers look in (from the environment on Windows; tests pass their own).
struct WindowsDirs {
    std::string programData;      // %ProgramData%
    std::string appData;          // %APPDATA%
    std::string localAppData;     // %LOCALAPPDATA%
    std::string programFilesX86;  // %ProgramFiles(x86)%
};
// Every Windows launcher's games (Steam, Epic, GOG, itch, Ubisoft, EA, and Heroic's Windows
// build), not merged yet.
std::vector<std::vector<StoreGame>> ReadWindowsSources(const WindowsDirs& dirs, const WindowsRegistry& reg);

}  // namespace Stores
