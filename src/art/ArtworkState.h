#pragma once
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../downloads/DownloadQueue.h"
#include "ArtPacks.h"

// What Settings -> Artwork shows for each pack (kept free of UI code so it's testable).
namespace Art {

enum class RowState { Download, Queued, Downloading, Installed, Update, NeedsNewerApp };

// installed: pack key -> version (Store::Installed); queued: the pack's download, if any.
RowState StateFor(const PackInfo& pack, const std::map<std::string, std::string>& installed, int manifestKeyVersion,
                  std::optional<Downloads::State> queued);

// Pack keys (manifest order) of consoles whose ROM folder already has a game.
std::vector<std::string> MyConsoles(const std::vector<PackInfo>& packs, const std::function<bool(const std::string& key)>& hasGames);

}  // namespace Art
