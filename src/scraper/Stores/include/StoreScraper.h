#pragma once
#include <string>

#include "../../SiteScraper.h"
#include "../../../stores/StoreGame.h"

// A PC store as a Rom Sites source (Steam, Epic Games, GOG, EA, Ubisoft, itch.io): its one
// "console" is PC; the list is the user's games from that store (Library); a search asks the
// store's whole catalog (Stores::SearchCatalog) with the user's games matched in. Filter "Show":
// All games / Owned games. A game's page has Play, Install or Store page (GameDetails::isStore).
class StoreScraper : public SiteScraper {
public:
    explicit StoreScraper(std::string store);
    // The store key ("steam") for a source's id ("Steam"); "" when the id isn't a store.
    static std::string StoreOf(const std::string& siteId);

    std::string getName() const override;
    std::vector<ListItem> fetchConsoles() override;
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& consoleUrl, int page = 1) override;
    GameDetails fetchGameDetails(const std::string& gameUrl) override;
    std::vector<FilterField> filterFields() const override;
    std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                 const std::vector<int>& choices, int page = 1) override;
    std::vector<ListItem> search(const std::string& query) override;
    bool browseFromCatalog() const override { return false; }
    bool builtInConsoles() const override { return true; }

private:
    std::string store_;
};

// A store game as a list row / search result ("store:<store>:<id>", console PC, the row's size
// slot saying Installed, Owned or the price).
ListItem StoreListItem(const Stores::StoreGame& g);
