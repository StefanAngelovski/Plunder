#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../catalog/include/Catalog.h"
#include "../downloads/DownloadQueue.h"
#include "../downloads/SiteStats.h"
#include "../model/GameDetails.h"

// One game on several ROM sites: which listings are the same game, and which
// one to download from.
namespace Sources {

// "USA", "World", "Europe", "Japan" or "" from a title's region tags
// ("Golden Sun (USA, Europe)" -> "USA"; "(EU)", "(UK)" -> "Europe"; "[J]" -> "Japan").
std::string RegionOf(const std::string& title);

// What has to be equal for two listings to be the same game: the console key and
// the cover-art title key. "" (never merges) for non-retail titles (betas, hacks,
// demos ...) and unknown consoles. A standalone "X" is kept apart from 10
// ("Mega Man X" is not "Mega Man 10").
std::string MergeKey(const std::string& consoleKey, const std::string& title);

struct Ranked {
    Catalog::Source source;
    std::string region;   // RegionOf(source.title)
    double speed = 0;     // what the ranking assumed (bytes/s)
    std::string reason;   // for the best one: "fastest for you", "your region", "direct download", "only source", ""
};

// Best source first. In order: sites this device can download from without a human
// check (Vimm's Lair needs one; only Android can do it), the preferred region
// ("" = USA; untagged titles right after it, then USA, World, Europe, Japan),
// sites that don't keep failing, the fastest for this user (learned speed; sites
// with no history count as 1 MB/s), then the given order (the tapped one first).
std::vector<Ranked> Rank(const std::vector<Catalog::Source>& sources, const Downloads::SiteStats& stats,
                         const std::string& preferredRegion, bool canVerify);

// Whether every source is on the same site (one site's uploads of the game, as 1337x's are).
bool OneSite(const std::vector<Ranked>& ranked);
// An upload's picker row from its title "Name · size · seeders": {name, the rest}.
std::pair<std::string, std::string> UploadRow(const std::string& title);

// Whether a game page can be downloaded: a link, a torrent, or a human check where this device can
// do one (canVerify).
bool HasDownload(const GameDetails& d, bool canVerify);

struct Picked {
    size_t index = 0;      // into the ranked list
    GameDetails details;   // that source's game page
};

// The source to switch the page's Download to: the first ranked one above the
// tapped page (tappedUrl) whose page has a download (a URL, or a human check when
// canVerify). Fetches at most 3 pages. Nothing when the tapped one is best or no
// better one works.
std::optional<Picked> PickUsable(const std::vector<Ranked>& ranked, const std::string& tappedUrl,
                                 const std::function<GameDetails(const Catalog::Source&)>& fetch, bool canVerify);

// The page after switching: the download, size and region from `best`; the title,
// About text, cover, console and ROM folder from `tapped`; other facts from `best`,
// or from `tapped` where `best` has none.
GameDetails MergeDetails(const GameDetails& tapped, const GameDetails& best);

// Whether a queue entry of another source stands for this game on the page: an
// active or installed one does; a failed or canceled one doesn't (another site may work).
bool QueueStateCounts(Downloads::State state);

// Whether the page may still change the source its Download uses: not after the user
// pressed Download or picked a source, not while a human check or page reload runs,
// and not while the game is queued, downloading or installed (a failed or canceled
// entry doesn't stop it).
bool SwitchAllowed(const std::optional<Downloads::State>& queued, bool userActed, bool checkRunning);

}  // namespace Sources
