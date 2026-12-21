#pragma once
#include <vector>

#include "../art/ArtPacks.h"
#include "../model/GameDetails.h"
#include "DownloadQueue.h"

namespace Downloads {
// The files of a game: downloadUrl (named by the site, or after the URL's last
// part), then any further discs. Names are plain file names, never folders.
std::vector<Part> PartsFor(const GameDetails& details);
// "1.3 GB", "850 MB", "23.6 gb" -> bytes (1024-based); 0 if it isn't a size.
long long ParseSize(const std::string& text);
// A queue entry for the game page `gameUrl` on `site` (a Sites id).
Entry EntryFor(const GameDetails& details, const std::string& site, const std::string& gameUrl);

// A torrent the user added (Downloads > Add torrent): `source` is the saved .torrent (or the
// magnet), `wanted` the chosen paths inside it (empty = all). Named after the torrent; one entry
// per torrent (gameUrl "torrent:<infoHash>").
Entry EntryForTorrent(const std::string& name, const std::string& infoHash, const std::string& source,
                      const std::vector<std::string>& wanted, const std::string& consoleId, const std::string& consoleName);

// Cover packs ride the same queue: consoleId "art/<KEY>", one zip part.
Entry EntryForPack(const Art::PackInfo& pack);
bool IsArtEntry(const std::string& consoleId);
std::string PackKeyOf(const std::string& consoleId);        // "art/GBA" -> "GBA"
// ".../download/packs-2026-12-13/GBA.zip" -> "2026-12-13"; "" if the URL has no release tag.
std::string PackVersionFromUrl(const std::string& url);
}  // namespace Downloads
