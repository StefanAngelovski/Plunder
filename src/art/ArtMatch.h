#pragma once
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

// Matching site titles to libretro cover names (see the cover art packs design).
//
// Both the device and the pack builder (tools/art/artpack) use this code, so
// they always agree. Only exact layers count: a near-match never gets a cover,
// because another game's box (often a sequel's) is worse than the site's picture.
namespace Art {

// Changes whenever Key()'s output changes. Packs carry the version they were
// built with; the app only uses packs with this version.
constexpr int kKeyVersion = 1;

// Lower-case letters and digits only: accents folded, (...) and [...] removed,
// "Disc N" removed, "&" = "and", "The" dropped, Roman II-XIII = 2-13, a
// trailing console word ("gba", "snes", ...) dropped.
std::string Key(const std::string& title);

// The part before a subtitle (" - ", ": "); "" when there is none.
std::string BeforeSubtitle(const std::string& title);

// False for libretro names tagged Beta, Proto, Demo, Sample, Kiosk, Pirate, Unl, Hack,
// DPAD, Translated, Aftermarket, Homebrew or Patched (not the retail game).
bool IsRetail(const std::string& libretroName);

// USA 0, World 1, Europe 2, Japan 3, anything else 4.
int RegionRank(const std::string& libretroName);

// key -> the one libretro name whose cover a pack uses for it (retail only,
// best region, then the shortest name).
std::map<std::string, std::string> ChooseCovers(const std::vector<std::string>& libretroNames);

// The cover's file name inside a pack: unsafe characters become "_", plus ".webp".
std::string CoverFileName(const std::string& libretroName);

// A pack's key -> cover file list.
class Index {
public:
    bool Load(const std::string& tsvPath);   // "#plunder-art<TAB>keyVersion<TAB>N" header, then key<TAB>file lines
    void Add(const std::string& key, const std::string& file) { files_[key] = file; }
    // Layer 1: the title's key. Layer 2: the part before a subtitle, only when
    // the full title's key isn't listed. "" when neither matches.
    std::string Find(const std::string& title) const;
    // The value stored under an exact key ("#repo" in a media index); "" if none.
    std::string Get(const std::string& rawKey) const {
        auto it = files_.find(rawKey);
        return it == files_.end() ? "" : it->second;
    }
    size_t Size() const { return files_.size(); }
    int KeyVersion() const { return keyVersion_; }

private:
    std::unordered_map<std::string, std::string> files_;
    int keyVersion_ = 0;
};

}  // namespace Art
