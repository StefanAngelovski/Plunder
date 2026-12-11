#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../../SiteScraper.h"

// FitGirl Repacks (fitgirl-repacks.site), a WordPress blog of PC game repacks.
//
//   console   one, "Windows"                  https://fitgirl-repacks.site/
//   a list    https://fitgirl-repacks.site/   and   /page/N/   (full posts, newest first)
//   search    https://fitgirl-repacks.site/?s=<text>            (excerpts only)
//   game      https://fitgirl-repacks.site/<slug>/
//
// Each post lists mirrors per file host. Only the FuckingFast ones are used: they
// are direct links (https://fuckingfast.co/<id>#<file name>) whose pages need a
// check passed once (GameDetails::hostCheckUrl). The parts form one archive set
// (GameDetails::unpackTogether). Posts without FuckingFast links have no download.
class FitGirlScraper : public SiteScraper {
public:
    static const char* const kId;   // "FitGirl"

    // SiteScraper
    std::string getName() const override { return "FitGirl Repacks"; }
    std::vector<ListItem> fetchConsoles() override;
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& consoleUrl, int page = 1) override;
    GameDetails fetchGameDetails(const std::string& gameUrl) override;
    std::vector<ListItem> search(const std::string& query) override;
    // The list's own search (Y): the site's search, page by page; no search = the normal list.
    std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                 const std::vector<int>& choices, int page = 1) override;
    bool browseFromCatalog() const override { return false; }
    bool builtInConsoles() const override { return true; }

    // Parsing only (tests run these on saved pages)
    // Games of a list or search page; announcements ("Updates Digest", "Upcoming Repacks",
    // "Updates List") and, on pages of full posts, posts that aren't a repack are left out.
    std::vector<ListItem> parseList(const std::string& html) const;
    // The post whose title links to `url` (a list page holds several).
    GameDetails parseGame(const std::string& html, const std::string& url) const;
    // The highest page number linked from a list page (1 if none).
    int parsePageCount(const std::string& html) const;
    // Search pages have no pictures: gives each item without a cover the one from its own
    // post (fetchPage: the post's HTML, "" on failure), a few posts at a time.
    void fillCovers(std::vector<ListItem>& items, const std::function<std::string(const std::string&)>& fetchPage) const;
    // https://fitgirl-repacks.site/[page/N/]?s=<query>
    static std::string SearchUrl(const std::string& query, int page);
};
