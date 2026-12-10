#pragma once
#include <string>
#include <vector>

#include "../catalog/include/Catalog.h"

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

}  // namespace Sources
