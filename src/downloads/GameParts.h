#pragma once
#include <vector>

#include "../model/GameDetails.h"
#include "DownloadQueue.h"

namespace Downloads {
// The files of a game: downloadUrl (named by the site, or after the URL's last
// part), then any further discs. Names are plain file names, never folders.
std::vector<Part> PartsFor(const GameDetails& details);
}  // namespace Downloads
