#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../downloads/Installer.h"
#include "../model/ListItem.h"
#include "ArtMatch.h"

// Installed cover packs (AppDir()/art/<KEY>/: index.tsv, covers/, version) and
// the plunder-art manifest that lists the packs available to download.
namespace Art {

struct PackInfo {
    std::string key, name, url, sha256, version;
    int covers = 0;
    long long bytes = 0;
};

struct Manifest {
    bool ok = false;
    int keyVersion = 0;
    std::vector<PackInfo> packs;
    std::string error;
};

Manifest ParseManifest(const std::string& json);

// Pack key for a device ROM folder key: folders that differ between firmwares
// ("FC" on the Trimui) share the pack of the same console ("NES").
std::string PackKeyFor(const std::string& folderKey);

// True if `dir` holds a game: a non-hidden file in it or one folder down.
// Never creates anything.
bool FolderHasGames(const std::string& dir);

class Store {
public:
    explicit Store(std::string root);   // created if missing
    void Reload();
    // Absolute path of the pack cover for this title, or "" (no pack, no match, file missing).
    std::string CoverPath(const std::string& folderKey, const std::string& title) const;
    std::map<std::string, std::string> Installed() const;   // pack key -> version
    // Unpacks a downloaded pack. On any failure the installed pack (if any) stays as it was.
    Downloads::InstallResult Install(const std::string& zipPath, const std::string& key, const std::string& version);
    bool Remove(const std::string& key);
    const std::string& Root() const { return root_; }

private:
    struct Pack { Index index; std::string version; };
    std::string root_;
    mutable std::mutex m_;
    std::map<std::string, std::shared_ptr<const Pack>> packs_;
};

// Swaps in pack covers for items[from..]: an item's console is item.console
// (through keyFor: site label -> device folder key) or else defaultKey.
// Items with neither, or without a match, keep their cover.
void ApplyCovers(std::vector<ListItem>& items, size_t from, const std::string& defaultKey,
                 const std::function<std::string(const std::string& consoleLabel)>& keyFor, const Store& store);

// The app's store, rooted at AppDir()/art (ArtPacksApp.cpp).
Store& Packs();

}  // namespace Art
