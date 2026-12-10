#pragma once
#include <string>
#include <vector>

#include "../catalog/include/Catalog.h"
#include "../downloads/SiteStats.h"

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

}  // namespace Sources
