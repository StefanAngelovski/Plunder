#pragma once
// Crawls one site's every system for the game catalog, in the catalog's format (see
// tools/catalog/crawler.cpp): a "C" line per system, then a "G" line per game.
//
// Pages are asked one at a time, in order: some sites (1337x) merge a game's uploads across a
// list's pages as they come. A system ends at an empty page, a page with nothing new (the
// site served the last one again) or maxPages. (1337x shows at most 150 pages of a list, and
// won't sort one: its biggest systems get their newest 3,000 uploads.)
//
// The desktop app runs it for 1337x (PLUNDER_CRAWL_1337X=out.tsv): that site's pages sit behind
// a check the user passes in Plunder's own browser, which the catalog's daily crawl can't.
#include <functional>
#include <string>

class SiteScraper;

namespace SiteCrawl {

// The C and G lines (no header). log: one line per system crawled (may be empty). only: just
// the system of that label ("" = all of them).
std::string Crawl(SiteScraper& site, const std::string& siteId, int maxPages,
                  const std::function<void(const std::string&)>& log, const std::string& only = "");

// The catalog file's first line, for the time given (ISO 8601, UTC).
std::string Header(const std::string& generatedIso);

}  // namespace SiteCrawl
