#pragma once
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../SiteScraper.h"

// Internet Archive (archive.org), read through its public JSON APIs instead of
// HTML pages.
//
// Consoles: games tagged with one of IA's in-browser emulators ("gba",
// "snes", ...). Only tags mapped to a Trimui ROM folder are listed, so
// untagged uploads (multi-console sets, BIOS packs, PC software, videos)
// never show up there. Android also lists computers (DOS, C64, Amiga, ...)
// and Windows games, found by their subject tags (res/blacklist.txt).
//
// "ROM packs": large ROM sets. Opening a pack lists its files; a big .zip in
// a pack can be opened too (IA lists the files inside it), so single games
// can be taken out of a whole-console set.
//
// Login-only items (most packs) are hidden unless the user is logged in
// (ArchiveAccount); then requests carry the login cookies.
//
// URLs used as list/game identities are real archive.org URLs:
//   console / pack search   https://archive.org/search?query=<IA query>[&sort=-downloads]
//   game (one item)         https://archive.org/details/<identifier>
//   pack's files            https://archive.org/download/<identifier>/
//   files inside a zip      https://archive.org/download/<identifier>/<path.zip>/
//   one file to download    https://archive.org/download/<identifier>/<path>[ /<member> ]
class ArchiveScraper : public SiteScraper {
public:
    static const char* const kId;   // "Internet Archive"

    // SiteScraper
    std::string getName() const override { return kId; }
    std::vector<ListItem> fetchConsoles() override;
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& url, int page = 1) override;
    GameDetails fetchGameDetails(const std::string& url) override;
    std::vector<FilterField> filterFields() const override;
    std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                 const std::vector<int>& choices, int page = 1) override;
    std::vector<ListItem> search(const std::string& query) override;
    bool opensList(const std::string& url) const override;
    bool listsCollections(const std::string& consoleUrl) const override;
    // Logged out: console lists come from the nightly catalog (free games, most
    // downloaded first). Logged in: live, so login-only games are listed too.
    bool browseFromCatalog() const override;
    // The console list is fixed in the code (and depends on the device: Android-only consoles).
    bool builtInConsoles() const override { return true; }

    // Every game of a console in one go (IA's scrape API has no 10,000-result limit).
    std::vector<ListItem> fetchAllGames(const std::string& consoleUrl) override;

    // ---- Parsing only (tests) ------------------------------------------------------------
    struct File {
        std::string name;   // path inside the item ("ROMs/Nintendo - Game Boy.zip")
        long long size = 0;
    };
    struct Item {
        std::string id, title, description, date, emulator;
        std::string subjects;   // "windows game;strategy" (Windows games have no emulator tag)
        bool restricted = false;
        bool hasTorrent = false;   // the item lists its <id>_archive.torrent
        std::vector<File> files;   // original uploads only, metadata files removed
    };
    // advancedsearch.php JSON -> list items and the total number of matches.
    std::pair<std::vector<ListItem>, long> parseSearch(const std::string& json, bool packs) const;
    // /metadata/<id> JSON -> item. False if it isn't a valid item.
    static bool ParseItem(const std::string& json, Item& item);
    // A zip's contents page (download/<id>/<file.zip>/) -> its files and their download URLs.
    static std::vector<std::pair<File, std::string>> ParseZipListing(const std::string& html);
    // List entries for an item's files (a pack opened), sorted by name.
    static std::vector<ListItem> PackEntries(const Item& item);
    // Details for a whole item (one game), or for one file of a pack
    // (`path` inside the item, "set.zip/game.zip" for a file inside a zip; `url` its download URL).
    static GameDetails ItemDetails(const Item& item, bool loggedIn);
    static GameDetails FileDetails(const Item& item, const std::string& path, long long size, const std::string& url, bool loggedIn);

    // ROM folder on the Trimui ("GBA") for a file in a pack, guessed from its
    // extension, the folders/zip around it and the pack's title; "" if unknown
    // or a console the device can't play (PS2, Wii, ...).
    static std::string GuessFolder(const std::string& filePath, const std::string& packTitle, const std::string& emulator);
    // GuessFolder without the Trimui build's "can't play" check.
    static std::string guessFolder(const std::string& filePath, const std::string& packTitle, const std::string& emulator);
    // ROM folder for an IA emulator tag ("gba" -> "GBA"); "" if not a listed console.
    static std::string FolderForEmulator(const std::string& emulator);
    // Console label (as listed) for an emulator tag ("gba" -> "Game Boy Advance").
    static std::string LabelForEmulator(const std::string& emulator);

private:
    // Cached API answers (opening a pack, paging and details reuse them).
    bool item(const std::string& id, Item& out);
    bool zipListing(const std::string& url, std::vector<std::pair<File, std::string>>& out);

    std::mutex cacheMutex_;
    std::map<std::string, Item> items_;
    std::map<std::string, std::vector<std::pair<File, std::string>>> zips_;
};
