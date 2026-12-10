#pragma once
#include <string>
#include <sys/stat.h>

#include "ConsoleFolderMap.h"

// The console's icon (src/images/systems, see tools/icons): by its folder key,
// "@name" consoles as "at-name"; default.png when there is none.
inline std::string ConsoleIconPathForKey(std::string key) {
    if (!key.empty() && key[0] == '@') key = "at-" + key.substr(1);
    if (!key.empty()) {
        const std::string path = "images/systems/" + key + ".png";
        struct stat st{};
        if (stat(path.c_str(), &st) == 0) return path;
    }
    return "images/systems/default.png";
}

inline std::string ConsoleIconPath(const std::string& scrapedName) {
    return ConsoleIconPathForKey(getFolderForScrapedConsole(scrapedName));
}
