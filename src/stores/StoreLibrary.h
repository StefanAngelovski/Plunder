#pragma once
// The PC stores' games for the Library: Steam (its own files), Epic / GOG / Amazon (Heroic),
// EA / Ubisoft / itch.io and the rest (Lutris). Read from the launchers' files on the user's
// computer, never from the stores themselves: the user signs in to each in its launcher.
// The Linux desktop build, and on Windows the native launchers (WindowsStores.h); elsewhere the
// list stays empty.
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

bool Supported();

// Every launcher's games under `home`, merged (Merge). Reads files: call it off the UI thread.
std::vector<StoreGame> ReadAll(const std::string& home, const char* xdgConfigHome, const char* xdgDataHome);

// One list from several launchers: a game (store + id) once, its installed copy winning
// (Steam's own files and Heroic before Lutris otherwise); stores in StoreOrder, titles A-Z.
std::vector<StoreGame> Merge(const std::vector<std::vector<StoreGame>>& sources);

// The app's list: Refresh() reads it again on a worker (one at a time); Games() is the last
// read, Version() changes each time it does, Loading() while a read runs.
void Refresh();
std::vector<StoreGame> Games();
unsigned Version();
bool Loading();
// Screenshots: a fixed list (tests/fixtures/ui/stores.json) instead of the computer's; "@DIR@"
// in a cover path is `dir`.
bool LoadFixture(const std::string& path, const std::string& dir);

// Opens a launcher URI (steam://, heroic://, lutris:) or a store page (https://) with the
// desktop's handler (xdg-open, in the Flatpak through the portal; ShellExecute on Windows, which
// also takes Epic, itch, Ubisoft and EA links and run: programs). False with `error` when it
// can't even be handed over. Other schemes are refused.
bool Launch(const std::string& uri, std::string& error);
bool LaunchableUri(const std::string& uri);
// The launcher's scheme a link needs ("steam", "heroic", "lutris"; "" for a web page), and the
// message when nothing on the computer opens it (Linux: no handler for the scheme).
std::string LauncherScheme(const std::string& uri);
std::string MissingLauncherError(const std::string& uri);

}  // namespace Stores
