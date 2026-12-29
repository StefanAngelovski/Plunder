#pragma once
#include <vector>
#include <string>
#include "../model/FilterField.h"
#include "../model/ListItem.h"
#include "../model/PaginationInfo.h"
#include "../model/GameDetails.h"

// A ROM site as the app sees it. HTML sites implement it with DefinedScraper
// (a SiteDefinition of CSS selectors); Internet Archive with its JSON API.
class SiteScraper {
public:
    virtual ~SiteScraper() {}
    virtual std::string getName() const = 0;
    virtual std::vector<ListItem> fetchConsoles() = 0;
    virtual std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& consoleUrl, int page = 1) = 0;
    virtual GameDetails fetchGameDetails(const std::string& gameUrl) = 0;

    // Dropdowns of the "Search & filter" dialog (besides the search box).
    virtual std::vector<FilterField> filterFields() const { return {}; }
    // A console's games matching a search and one choice per filter field.
    virtual std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                         const std::vector<int>& choices, int page = 1) {
        (void)search; (void)choices;
        return fetchGames(consoleUrl, page);
    }
    // The site's own search across all consoles (first page). ListItem::console
    // holds each game's console label when known.
    virtual std::vector<ListItem> search(const std::string& query) { (void)query; return {}; }

    // True if selecting this list item opens another list (a ROM pack's files)
    // instead of a game page.
    virtual bool opensList(const std::string& itemUrl) const { (void)itemUrl; return false; }
    // True if this console entry lists collections rather than games (the
    // catalog crawler skips it).
    virtual bool listsCollections(const std::string& consoleUrl) const { (void)consoleUrl; return false; }
    // Every game of a console at once, for the catalog crawler; empty if the
    // site has no such API (the crawler then pages through fetchGames).
    virtual std::vector<ListItem> fetchAllGames(const std::string& consoleUrl) { (void)consoleUrl; return {}; }
    // False if lists should always come live from the site rather than the
    // pre-built catalog (e.g. they depend on the user's login).
    virtual bool browseFromCatalog() const { return true; }
    // True if fetchConsoles is a built-in list (no request): it is used even when the
    // catalog has the site, so consoles added in an update show before the catalog has them.
    virtual bool builtInConsoles() const { return false; }
    // Other uploads of the same game as this game page, as the lists last showed them (1337x's
    // torrents, merged into one card): label = what tells them apart, downloadUrl = its page.
    // Empty: none known (the catalog's sources are used).
    virtual std::vector<ListItem> uploads(const std::string& gameUrl) const { (void)gameUrl; return {}; }
};
