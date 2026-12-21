#pragma once
#include <string>

struct ListItem {
    std::string label;
    std::string imagePath;
    std::string downloadUrl;
    // For games, these fields are used; for consoles, they can be empty
    std::string genre;
    std::string rating;
    std::string size;
    // Global search results: which site / console (site's own label) this came from
    std::string site;
    std::string console;
    std::string consoleName;   // unified console name shown on cards ("NES" on every site)
    std::string consoleKey;    // console lists: the unified console (its icon); "" = from the label
    int siteCount = 1;
    bool owned = false;        // a PC store game the user owns (store sources; "Owned games" filter)         // global results: sites with this game (the page picks the best)
    // What a global result's site badge says: "Hexrom", or "3 sites".
    std::string siteBadge() const { return siteCount > 1 ? std::to_string(siteCount) + " sites" : site; }
};
