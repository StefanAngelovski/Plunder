#include "ArtworkState.h"

namespace Art {

RowState StateFor(const PackInfo& pack, const std::map<std::string, std::string>& installed, int manifestKeyVersion,
                  std::optional<Downloads::State> queued) {
    using Downloads::State;
    if (manifestKeyVersion != kKeyVersion) return RowState::NeedsNewerApp;
    if (queued) {
        switch (*queued) {
            case State::Queued: case State::Paused: case State::NeedsCheck: return RowState::Queued;
            case State::Downloading: case State::Finishing: return RowState::Downloading;
            default: break;   // Done / Failed / Canceled: what's on disk decides
        }
    }
    auto it = installed.find(pack.key);
    if (it == installed.end()) return RowState::Download;
    return it->second == pack.version ? RowState::Installed : RowState::Update;
}

std::vector<std::string> MyConsoles(const std::vector<PackInfo>& packs, const std::function<bool(const std::string& key)>& hasGames) {
    std::vector<std::string> keys;
    for (const auto& p : packs)
        if (hasGames && hasGames(p.key)) keys.push_back(p.key);
    return keys;
}

}  // namespace Art
