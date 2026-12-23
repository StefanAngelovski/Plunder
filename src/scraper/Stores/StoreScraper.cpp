#include "include/StoreScraper.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "../../stores/EpicStorePage.h"
#include "../../stores/StoreCatalog.h"
#include "../../stores/StoreLibrary.h"

namespace {
const char* kPc = "PC";

// What a row says after the console: Installed, Owned, else the store's price.
std::string stateText(const Stores::StoreGame& g) {
    if (g.installed) return "Installed";
    if (g.owned) return "Owned";
    return g.price;
}
}  // namespace

ListItem StoreListItem(const Stores::StoreGame& g) {
    ListItem it;
    it.label = g.title;
    it.imagePath = !g.coverPath.empty() ? g.coverPath : g.coverUrl;
    it.downloadUrl = Stores::StoreLink(g);
    it.site = Stores::StoreName(g.store);
    it.console = kPc;
    it.consoleName = kPc;
    it.consoleKey = kPc;
    it.size = stateText(g);
    it.owned = g.owned;
    return it;
}

StoreScraper::StoreScraper(std::string store) : store_(std::move(store)) {}

std::string StoreScraper::StoreOf(const std::string& siteId) {
    for (const auto& s : Stores::CatalogStores())
        if (Stores::StoreName(s) == siteId) return s;
    return "";
}

std::string StoreScraper::getName() const { return Stores::StoreName(store_); }

std::vector<ListItem> StoreScraper::fetchConsoles() {
    ListItem pc;
    pc.label = kPc;
    pc.downloadUrl = "store:" + store_;
    pc.consoleKey = kPc;
    return {pc};
}

namespace {
std::vector<ListItem> items(const std::vector<Stores::StoreGame>& games) {
    Stores::Remember(games);
    std::vector<ListItem> out;
    for (const auto& g : games) out.push_back(StoreListItem(g));
    return out;
}
}  // namespace

std::pair<std::vector<ListItem>, PaginationInfo> StoreScraper::fetchGames(const std::string& consoleUrl, int) {
    if (Stores::Games().empty()) Stores::Refresh();   // first visit: the launchers haven't been read yet
    PaginationInfo p;
    p.baseUrl = consoleUrl;
    return {items(Stores::LibraryMatches(Stores::Games(), store_, "")), p};
}

std::vector<FilterField> StoreScraper::filterFields() const {
    return {{"Show", {"All games", "Owned games"}}};
}

std::pair<std::vector<ListItem>, PaginationInfo> StoreScraper::filterGames(const std::string& consoleUrl, const std::string& search,
                                                                           const std::vector<int>& choices, int) {
    const bool ownedOnly = !choices.empty() && choices[0] == 1;
    PaginationInfo p;
    p.baseUrl = consoleUrl;
    const auto mine = Stores::LibraryMatches(Stores::Games(), store_, search);
    if (ownedOnly || search.empty() || !Stores::CatalogSearchable(store_)) return {items(mine), p};
    std::string error;
    const auto found = Stores::SearchCatalog(store_, search, &error);
    if (!error.empty() && mine.empty()) throw std::runtime_error(getName() + " didn't answer: " + error);
    return {items(Stores::WithLibrary(found, mine)), p};
}

std::vector<ListItem> StoreScraper::search(const std::string& query) {
    const auto mine = Stores::LibraryMatches(Stores::Games(), store_, query);
    if (!Stores::CatalogSearchable(store_)) return items(mine);
    std::string error;
    const auto found = Stores::SearchCatalog(store_, query, &error);
    if (!error.empty() && mine.empty()) throw std::runtime_error(getName() + " didn't answer: " + error);
    return items(Stores::WithLibrary(found, mine));
}

GameDetails StoreScraper::fetchGameDetails(const std::string& gameUrl) {
    GameDetails d;
    Stores::StoreGame g;
    if (!Stores::Find(gameUrl, g)) {
        std::string store, id;
        if (!Stores::ParseStoreLink(gameUrl, store, id)) return d;
        g.store = store;
        g.id = id;
        g.owned = false;
    }
    d.isStore = true;
    d.store = g;
    d.title = g.title;
    d.consoleName = kPc;
    d.iconUrl = !g.coverPath.empty() ? g.coverPath : g.coverUrl;
    // Screenshots run offline (PLUNDER_FIXTURES): no store pages.
    // Epic: its store page (text, and the pictures and trailer the page shows: GameDetailsScreen).
    Stores::StoreDetails more;
    if (std::getenv("PLUNDER_FIXTURES")) {
    } else if (g.store == "epic") {
        if (auto page = Stores::AppEpicPages().Find(g.title, g.id)) more = page->details;
    } else {
        more = Stores::FetchDetails(g);
    }
    d.about = more.about;
    d.publisher = !more.developer.empty() ? more.developer : more.publisher;
    d.genre = more.genre;
    d.releaseDate = more.releaseDate;
    if (d.iconUrl.empty()) d.iconUrl = more.image;
    const UiUtils::Color dim(200, 200, 200);
    d.fields.push_back({"Store", Stores::StoreName(g.store), dim});
    d.fields.push_back({"In your library", g.installed ? "Installed" : g.owned ? "Owned, not installed" : "Not owned", dim});
    const std::string price = !more.price.empty() ? more.price : g.price;
    if (!g.owned && !price.empty()) d.fields.push_back({"Price", price, dim});
    if (g.sizeBytes > 0) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f GB", g.sizeBytes / 1e9);
        d.fileSize = buf;
    }
    if (d.about.empty() && g.owned)
        d.about = g.installed ? "Installed through " + (g.via.empty() ? Stores::StoreName(g.store) : g.via) + "."
                              : "In your " + Stores::StoreName(g.store) + " library.";
    return d;
}
