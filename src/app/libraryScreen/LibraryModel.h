#pragma once
// The Library's pure parts (no SDL): installed games grouped by console, and their size on disk.
#include <map>
#include <string>
#include <vector>

#include "../../downloads/DownloadQueue.h"

struct LibraryGroup {
    std::string consoleName;
    std::vector<Downloads::InstalledGame> games;
};

// Consoles A-Z, games A-Z within each (case aside). Games without a console go last, as "Other".
std::vector<LibraryGroup> GroupLibrary(std::vector<Downloads::InstalledGame> games);

// Library tabs. A group the tabs sort: a console's downloads (its Plunder console id: "PC",
// "GBA", ...) or a PC store's games (`store`).
struct LibraryTabGroup {
    std::string name;
    std::string consoleId;
    bool store = false;
};
// "All", then "PC" when there are store games or downloaded PC games, then each other group's
// name in the order given.
std::vector<std::string> LibraryTabs(const std::vector<LibraryTabGroup>& groups);
bool LibraryGroupInTab(const LibraryTabGroup& group, const std::string& tab);
extern const char* const kLibraryTabAll;
extern const char* const kLibraryTabPc;

// The PC tab's store filter: "All", the stores, then "Other" (games downloaded with Plunder and
// the other launchers: Amazon, Humble, Battle.net, Lutris...).
const std::vector<std::string>& LibraryStoreFilters();
// Whether a PC game from `store` (a Stores id, "" for a download) shows under filter `option`.
bool LibraryStoreFilterMatch(const std::string& store, int option);
// The Library's search: every word of `query` is somewhere in `title`, case aside. A blank query
// matches every title.
bool LibraryTitleMatch(const std::string& title, const std::string& query);

// Bytes the files take: folders are walked, missing files count 0. Never throws. Can be slow
// on an SD card: call it off the UI thread.
long long SizeOnDisk(const std::vector<std::string>& files);

// A game shows as "Removing…" (no Open, no second Remove) while the Library asked for its removal
// (`own`) or the queue has one queued or running for it (asked from anywhere). `queue` may be null.
bool LibraryIsRemoving(const std::string& gameUrl, const std::map<std::string, Downloads::InstalledGame>& own,
                       const Downloads::Queue* queue);
