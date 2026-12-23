#pragma once
// A game from a PC store (Steam, Epic, GOG, ...) as the Library lists it. Read from the launchers'
// own files (see StoreLibrary.h); Plunder never signs in to a store itself.
#include <string>

namespace Stores {

struct StoreGame {
    std::string store;        // "steam", "epic", "gog", "amazon", "ea", "ubisoft", "itch", "humble", "battlenet", "lutris"
    std::string id;           // the store's id: Steam app id, Epic app name, GOG product id, ...
    std::string title;
    bool installed = false;
    long long sizeBytes = -1; // on disk, when the launcher says; -1 = not known
    std::string via;          // the launcher it comes from: "Steam", "Heroic", "Lutris"
    std::string playUri;      // starts it (installed games)
    std::string installUri;   // has the launcher download it ("" = Plunder can't ask for that)
    std::string storeUri;     // its store page ("" = none known)
    std::string coverPath;    // a local cover file ("" = none)
    std::string coverUrl;     // else a cover to download ("" = none)
    bool owned = true;        // in the user's library; false for a store catalog's search result
    std::string price;        // catalog results: the store's price as it shows it ("$19.99"), "" = not known

    std::string key() const { return "store:" + store + ":" + id; }
};

// An Epic cover at list size. Epic's image server (cdn1.epicgames.com) resizes on request: a
// 1200x1600 box art (about 500 KB) comes as 360x480 (about 25 KB), a wide one as 853x480.
// Other URLs, and ones that already ask for a size, stay as they are.
inline std::string EpicListCover(const std::string& url) {
    if (url.rfind("https://cdn1.epicgames.com/", 0) != 0 || url.find('?') != std::string::npos) return url;
    return url + "?h=480&quality=medium&resize=1&w=360";
}

// The store's name as shown: "Steam", "Epic Games", "GOG", "Amazon", "EA", "Ubisoft", "itch.io", ...
std::string StoreName(const std::string& store);
// Library order of the stores (Steam first); unknown stores last.
int StoreOrder(const std::string& store);

}  // namespace Stores
