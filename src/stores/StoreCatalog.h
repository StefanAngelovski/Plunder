#pragma once
// Whole-store search: each store's public catalog, so search finds games the user doesn't own
// too (with a Store page to buy them there; Plunder never buys anything). The user's own games
// (StoreLibrary) are matched in, so an owned or installed game says so and keeps Play / Install.
//   Steam   store.steampowered.com/api/storesearch (+ api/appdetails for a game's page)
//   GOG     catalog.gog.com/v1/catalog (+ api.gog.com/products/<id> for a game's page)
//   Epic    launcher.store.epicgames.com/graphql, Catalog.searchStore
//   itch.io itch.io/search (the page; its API needs the user's key)
// EA and Ubisoft have no public search: their search covers the user's games only.
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

// The stores the app lists as sources, in order: "steam", "epic", "gog", "ea", "ubisoft", "itch".
const std::vector<std::string>& CatalogStores();
// True when the store's whole catalog can be searched.
bool CatalogSearchable(const std::string& store);

// Parsers for the stores' answers (tested with saved answers).
std::vector<StoreGame> ParseSteamSearch(const std::string& json);
std::vector<StoreGame> ParseGogCatalog(const std::string& json);
// GOG's answer to a search, keeping only titles with every word of `query` (its catalog matches loosely).
std::vector<StoreGame> GogSearchResults(const std::string& json, const std::string& query);
std::vector<StoreGame> ParseEpicSearch(const std::string& json);
std::vector<StoreGame> ParseItchSearch(const std::string& html);
// The Epic search request's JSON body.
std::string EpicSearchBody(const std::string& query, int count);
// URL-encodes a query parameter's value.
std::string QueryEscape(const std::string& s);

// Asks the store (blocking: call it off the UI thread). Empty with `error` set when it failed,
// empty without for no matches or a store with no public search.
std::vector<StoreGame> SearchCatalog(const std::string& store, const std::string& query, std::string* error = nullptr);

// Normalized title for matching a catalog result to a library game ("Hades II" == "hades ii").
std::string TitleKey(const std::string& title);
// The user's games of `store` whose title has every word of `query` ("" = all of them).
std::vector<StoreGame> LibraryMatches(const std::vector<StoreGame>& library, const std::string& store, const std::string& query);
// Catalog results with the user's state: a result the library has (same id, else same title)
// becomes the library's game (owned, installed, Play / Install), keeping the result's price and
// cover when the library has none. Library matches not in the results come first.
std::vector<StoreGame> WithLibrary(const std::vector<StoreGame>& results, const std::vector<StoreGame>& libraryMatches);

// The search result / library game behind a "store:<store>:<id>" link, remembered as results come in.
std::string StoreLink(const StoreGame& g);
bool ParseStoreLink(const std::string& link, std::string& store, std::string& id);
void Remember(const std::vector<StoreGame>& games);
bool Find(const std::string& link, StoreGame& out);   // the library first, then remembered results

// A game page's text from the store (Steam, GOG); empty fields where it has none.
struct StoreDetails {
    std::string about, developer, publisher, genre, releaseDate, price, image;
};
StoreDetails ParseSteamDetails(const std::string& json, const std::string& id);
StoreDetails ParseGogDetails(const std::string& json);
StoreDetails FetchDetails(const StoreGame& g);   // blocking

}  // namespace Stores
