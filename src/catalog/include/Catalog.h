#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../model/ListItem.h"

// Pre-built game catalog (see tools/catalog and .github/workflows/catalog.yml).
//
// A scheduled GitHub Action crawls the ROM sites and publishes catalog.tsv.gz
// plus a small catalog.json manifest on the repo's `catalog` branch. At
// startup the app loads its saved copy from the SD card, then checks the
// manifest in the background and downloads a new catalog only when it changed.
//
// When a site/console is in the catalog, consoles and full game lists load
// instantly and searching happens locally. Otherwise callers fall back to
// live scraping, so the app works without a catalog too.
namespace Catalog {
    // Load the saved catalog, then refresh from GitHub, on a background thread.
    void StartBackgroundRefresh();

    // True once a catalog is loaded in memory.
    bool IsReady();

    // Consoles of a site ("Hexrom", "Romspedia"); empty if the site isn't covered.
    std::vector<ListItem> Consoles(const std::string& site);

    // All games of a console (by its URL). Returns false if not covered, or listed without games.
    bool Games(const std::string& site, const std::string& consoleUrl, std::vector<ListItem>& out);

    // Games of a console whose title contains every word of `query`
    // (forgiving: case, accents and punctuation are ignored). False if not covered.
    bool Search(const std::string& site, const std::string& consoleUrl, const std::string& query, std::vector<ListItem>& out);

    // e.g. "catalog updated 3 h ago"; empty if no catalog is loaded.
    std::string AgeText();

    // ---- Global search across all sites -----------------------------------------

    // One place a game can be downloaded from.
    struct Source {
        std::string title;         // this site's own title (may include region tags like "(EU)")
        std::string site;          // "Hexrom", "Romspedia"
        std::string consoleLabel;  // the site's own console label (drives the download folder)
        std::string url;           // game page
        std::string image;         // cover URL
    };

    // One game listing from one site. A game listed by several sites appears
    // once per site (no merging).
    struct GlobalResult {
        std::string title;
        std::string consoleKey;    // unified console (device ROM folder, e.g. "GBA")
        std::string consoleName;   // display name, e.g. "GBA"
        std::vector<Source> sources;   // the game's listings on every site (same retail game merged), best region first
        uint32_t mergeGroup = 0xFFFFFFFFu;   // internal: the catalog's same-game group
    };

    // Unified consoles across sites (same device ROM folder = same console).
    struct ConsoleGroup {
        std::string key;
        std::string name;
        size_t games = 0;
    };

    enum class SortOrder { BestMatch = 0, TitleAZ = 1, TitleZA = 2 };

    struct GlobalQuery {
        std::string text;          // empty = everything
        std::string consoleKey;    // empty = all consoles
        std::string site;          // empty = all sites
        SortOrder sort = SortOrder::BestMatch;
    };

    std::vector<ConsoleGroup> ConsoleGroups();   // sorted by name
    std::vector<std::string> Sites();
    size_t TotalGames();                         // listings across all sites
    std::vector<GlobalResult> GlobalSearch(const GlobalQuery& query);

    // Every listing of the same game (same console, same retail title; see
    // Sources::MergeKey): the given one first, then the other sites' in catalog
    // order. A page the catalog knows is matched by its listing title (not `title`).
    // Just the given one if the catalog doesn't know its page or the title
    // never merges (betas, hacks, ...).
    std::vector<Source> SourcesFor(const std::string& site, const std::string& gameUrl, const std::string& title);

    // ---- Browsing every game (the "All Sites" lists) --------------------------------
    // One entry per game (same game on several sites: once, its best-region listing
    // shown), A-Z by title ignoring (...) tags. Small: an index into the catalog.
    struct BrowseList;
    // A console's games ("" = every console); null without a catalog. With hasMedia
    // (consoleKey, title -> it has screenshots or a trailer), the featured games come
    // first: a real cover on one of its listings (not a site's "no cover" picture),
    // recognised as a retail game (it merges: no betas, hacks, demos) and hasMedia;
    // then the rest. A-Z in each part.
    using HasMedia = std::function<bool(const std::string& consoleKey, const std::string& title)>;
    std::shared_ptr<const BrowseList> Browse(const std::string& consoleKey, const HasMedia& hasMedia = nullptr);
    // A cover URL that is a real picture: not empty, not a site's placeholder ("nocover.jpg").
    bool RealCover(const std::string& imageUrl);
    size_t BrowseCount(const BrowseList& list);
    // Games [offset, offset + count) as merged results (like GlobalSearch's).
    std::vector<GlobalResult> BrowsePage(const BrowseList& list, size_t offset, size_t count);
    // Consoles with their game counts (each game once), by name.
    std::vector<ConsoleGroup> BrowseConsoles();
    // Tests: load a catalog file directly (no download, no background thread).
    bool LoadForTest(const std::string& path);

    // Lower-case, accents folded, punctuation removed, single spaces;
    // a trailing "rom"/"roms" word is dropped. Used for matching.
    std::string NormalizeForSearch(const std::string& s);

    // Display title: HTML entities decoded, trailing " ROM" and double spaces removed.
    std::string CleanTitle(const std::string& s);

    // Unified console key/name for a site's console label (works without a catalog).
    std::string ConsoleKeyFor(const std::string& consoleLabel);
    std::string ConsoleNameFor(const std::string& consoleLabel);

    // Site console label for a game page URL (e.g. Romspedia URLs nest under
    // their console's URL); empty if unknown.
    std::string ConsoleLabelForGameUrl(const std::string& site, const std::string& gameUrl);

    // Cover image URL the catalog has for a game page; empty if unknown.
    std::string ImageForGameUrl(const std::string& site, const std::string& gameUrl);

    // Rank results (e.g. from live site searches) for `query` like GlobalSearch does.
    std::vector<GlobalResult> Rank(const std::vector<GlobalResult>& results, const std::string& query);
}
