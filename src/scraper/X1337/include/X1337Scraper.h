#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../../SiteScraper.h"

// 1337x (1337x.to), a torrent index; only its Games section, one console per system.
//
//   console   https://1337x.to/sub/<id>/1/             (PC Game 10, Switch 82, PS2 11, ...)
//   a list    https://1337x.to/sub/<id>/<page>/          (20 torrents, newest first)
//   search    https://1337x.to/category-search/<q>/Games/<page>/   (every system; each row says which)
//   game      https://1337x.to/torrent/<id>/<slug>/      (the magnet, size, seeders, description)
//
// Every page is behind a Cloudflare check the user passes in Plunder's browser (SiteCheck);
// the app plugs that in with SetFetcher. Downloads are the magnet (GameDetails::torrentUrl).
class X1337Scraper : public SiteScraper {
public:
    static const char* const kId;   // "1337x"

    // How pages are fetched: the page's HTML, or "" (no answer, or the check not passed). Default:
    // a plain request, which Cloudflare refuses. Set once at startup, before any scraper runs.
    using Fetcher = std::function<std::string(const std::string& url)>;
    static void SetFetcher(Fetcher fetcher);
    // Lists have no pictures: a cover for a card (its console label and card label), "" if none.
    // Called for every card without one, a few at a time, before the page shows. Default: none.
    using CoverFinder = std::function<std::string(const std::string& console, const std::string& label)>;
    static void SetCoverFinder(CoverFinder finder);

    // SiteScraper
    std::string getName() const override { return "1337x"; }
    std::vector<ListItem> fetchConsoles() override;
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& consoleUrl, int page = 1) override;
    GameDetails fetchGameDetails(const std::string& gameUrl) override;
    std::vector<ListItem> search(const std::string& query) override;
    // The list's own search (Y): the site's games search, keeping this console's torrents.
    std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                 const std::vector<int>& choices, int page = 1) override;
    bool browseFromCatalog() const override { return false; }
    bool builtInConsoles() const override { return true; }
    // What makes two uploads the same game, "|"-joined: one title key per alternative name ("A / B"),
    // without a leading abbreviation of the title ("GTA Grand Theft Auto V"), " + extras", and
    // trailing tags (PC, Enhanced, Legacy, editions, MULTi...).
    static std::string MergeKeys(const std::string& label);
    // A merged card's name: the label's first alternative name with those tags cut.
    static std::string MergeTitle(const std::string& label);
    // The uploads merged into the card this torrent belongs to (most seeded first), or none.
    std::vector<ListItem> uploads(const std::string& gameUrl) const override;

    // Parsing only (tests run these on saved pages)
    // The torrents of a list or search page that belong to a game system (others left out);
    // with onlySub >= 0, only that system's (its 1337x id).
    std::vector<ListItem> parseList(const std::string& html, int onlySub = -1) const;
    int parsePageCount(const std::string& html) const;   // the highest page linked (1 if none)
    GameDetails parseGame(const std::string& html, const std::string& url) const;
    static bool IsChallenge(const std::string& html);    // Cloudflare's "Just a moment..." page
    void fillCovers(std::vector<ListItem>& items) const;   // SetCoverFinder's covers

    // A list row: its card, the torrent's own name and its seeders.
    struct Row { ListItem item; std::string name; int seeders = 0; };
    std::vector<Row> parseRows(const std::string& html, int onlySub = -1) const;
    // One card per game (most seeded upload); the others are remembered for uploads(). `list` names
    // the list the page belongs to; page 1 starts it over.
    std::vector<ListItem> mergeUploads(const std::vector<Row>& rows, const std::string& list, int page) const;

    // "The.Legend.of.Zelda-EDGE" -> "The Legend of Zelda (EDGE)";
    // "Game (v1.0, MULTi11) [FitGirl Repack]" -> "Game (FitGirl)".
    static std::string CardLabel(const std::string& torrentName);
    // The console label of a 1337x system id ("" if not a game system Plunder lists).
    static std::string ConsoleOfSub(int sub);
    static std::string SearchUrl(const std::string& query, int page);
};
