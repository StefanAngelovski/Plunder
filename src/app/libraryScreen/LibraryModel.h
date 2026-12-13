#pragma once
// The Library's pure parts (no SDL): installed games grouped by console, and their size on disk.
#include <string>
#include <vector>

#include "../../downloads/DownloadQueue.h"

struct LibraryGroup {
    std::string consoleName;
    std::vector<Downloads::InstalledGame> games;
};

// Consoles A-Z, games A-Z within each (case aside). Games without a console go last, as "Other".
std::vector<LibraryGroup> GroupLibrary(std::vector<Downloads::InstalledGame> games);

// Bytes the files take: folders are walked, missing files count 0. Never throws. Can be slow
// on an SD card: call it off the UI thread.
long long SizeOnDisk(const std::vector<std::string>& files);
