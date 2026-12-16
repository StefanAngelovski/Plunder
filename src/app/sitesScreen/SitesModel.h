#pragma once
// What the Rom Sites and Consoles screens say and how they lay out (pure: no SDL, no I/O;
// tested in tests/UiTests.cpp).
#include <cstddef>
#include <string>
#include <vector>
#include "../../ui/LayoutMath.h"

namespace SitesModel {

// "GBA ROMs (1200)" -> name "GBA ROMs", count "1200"; no trailing "(digits)": the label, "".
void SplitCount(const std::string& label, std::string& name, std::string& count);
// A site's consoles and the games in them, from its console labels ("Name (123)").
struct ConsoleTotals { size_t consoles = 0, games = 0; };
ConsoleTotals TotalsOf(const std::vector<std::string>& labels);
// Does the typed text find this console? By name ("game boy"), initials ("snes", "n64"),
// folder key ("gba") or the full name behind a short label ("GBA ROMs" is Game Boy Advance).
bool ConsoleMatches(const std::string& query, const std::string& name, const std::string& key);

// The sites (or consoles) the user opened, newest first: id moves to the front (once); ""
// changes nothing. max > 0: the oldest past max fall off.
std::vector<std::string> UseSite(std::vector<std::string> recent, const std::string& id, size_t max = 0);
// A console's key in the recent list: "Hexrom|GBA ROMs" (the label without its "(123)").
std::string ConsoleRecentKey(const std::string& siteId, const std::string& label);
// The Rom Sites page's order, as indices into ids: the recent ones first (newest first; ids
// not in the list are skipped), then the rest in their own order. The first `pinned` ids
// stay where they are, on top ("All games").
std::vector<size_t> OrderByRecent(const std::vector<std::string>& ids, const std::vector<std::string>& recent, size_t pinned = 0);

// 97684 -> "97,684".
std::string FormatCount(size_t n);
// The digits of a console label's trailing "(123)" as a number; 0 when there are none.
size_t ToCount(const std::string& digits);
// "1 console", "41 consoles"; "1 game", "2,431 games".
std::string ConsolesText(size_t n);
std::string GamesText(size_t n);
// A site card's second line: "41 consoles · 38,210 games" when the catalog knows the site,
// else a few words on what the site is.
std::string SiteLine(const std::string& siteId, size_t consoles, size_t games);
// The sites page's eyebrow: "6 sites · 97,684 games" (games 0 = unknown, left out).
std::string SitesEyebrow(size_t sites, size_t games);
// A console tile's second line: its game count ("2,431 games"), "" when the site gave none.
std::string ConsoleTileLine(const std::string& countDigits);
// The consoles page's eyebrow: "Hexrom · 41 consoles".
std::string ConsolesEyebrow(const std::string& siteId, size_t consoles);

// The Rom Sites page: the All Sites banner's height, and the grid of site cards.
struct SitesMetrics { int heroH; ui::GridMetrics grid; };
SitesMetrics SitesLayoutFor(int contentW, ui::SizeClass cls);
// The Consoles page: a grid of tiles as wide as the space allows.
ui::GridMetrics ConsolesGridFor(int contentW, ui::SizeClass cls);

}  // namespace SitesModel
