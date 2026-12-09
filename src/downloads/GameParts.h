#pragma once
#include <vector>

#include "../model/GameDetails.h"
#include "DownloadQueue.h"

namespace Downloads {
// The files of a game: downloadUrl (named by the site, or after the URL's last
// part), then any further discs. Names are plain file names, never folders.
std::vector<Part> PartsFor(const GameDetails& details);
// A queue entry for the game page `gameUrl` on `site` (a Sites id).
Entry EntryFor(const GameDetails& details, const std::string& site, const std::string& gameUrl);
}  // namespace Downloads
