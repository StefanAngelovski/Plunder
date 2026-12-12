#pragma once
// What the Rom Sites and Consoles screens say and how they lay out (pure: no SDL, no I/O;
// tested in tests/UiTests.cpp).
#include <cstddef>
#include <string>
#include "../../ui/LayoutMath.h"

namespace SitesModel {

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
