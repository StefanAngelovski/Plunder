#pragma once
// The games the user opened lately (Home's "Continue browsing" and its hero): a small
// JSON list in AppPath("recent.json"), newest first, at most kMax, one entry per game URL.
#include <string>
#include <vector>

namespace ui {

struct RecentGame {
    std::string gameUrl, title, site, coverUrl, consoleName;
    std::string heroUrl;   // the game page's wide art (Home's banner behind the cover), "" = not found yet
    long long openedAt = 0;   // seconds since the epoch
};

class RecentGames {
public:
    static constexpr size_t kMax = 20;
    // Replaces the list with the file's (newest first, deduped, capped); a missing or
    // broken file leaves it empty. fixtureDir: "@DIR@" in cover URLs becomes it (screenshots).
    void load(const std::string& path, const std::string& fixtureDir = "");
    // Written beside the file and renamed, so a failed write never leaves it half-written.
    bool save(const std::string& path) const;
    // The game goes to the front; an older entry with the same URL is dropped; the
    // oldest falls off past kMax. Entries without a URL are ignored.
    // An entry for a game already listed keeps the hero art found for it before.
    void add(RecentGame game);
    // The game page found its wide art: remembered on that game's entry. False when the game isn't
    // listed, the URL is empty, or it was already that.
    bool setHero(const std::string& gameUrl, const std::string& heroUrl);
    const std::vector<RecentGame>& all() const { return games_; }
    // Goes up on every change (Home rebuilds when it moves).
    unsigned revision() const { return revision_; }

private:
    std::vector<RecentGame> games_;
    unsigned revision_ = 0;
};

}  // namespace ui
