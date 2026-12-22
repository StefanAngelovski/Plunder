#pragma once
// RetroAchievements for one game page, fetched off the UI thread: which game it is (the
// downloaded file's hash, else its name), its achievements and the signed-in player's unlocks.
// The page calls Start every frame with what it knows; a change (a download finishing, the
// console being picked) starts over. Answers are cached under cache/retro.
#include "RetroAchievements.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Retro {

enum class State {
    Idle,       // not started
    Working,    // looking it up
    None,       // no achievements for this game (or its console has none, or offline)
    Found,      // game set; achievements too once signed in
};

struct PageResult {
    State state = State::Idle;
    GameRef game;                // id, title, achievement count, points
    bool confirmed = false;      // the downloaded file's hash is this game's
    bool otherVersion = false;   // the download hashed, but RetroAchievements doesn't know that
                                 // version (game: a version it does know, by name; may be unset)
    bool signedIn = false;
    bool loadingSet = false;     // achievements still on their way
    bool haveSet = false;
    GameSet set;
    std::set<int> softcore, hardcore;   // unlocked achievement ids
    std::string error;           // for the page ("Your sign-in ran out ...")
    unsigned version = 0;        // grows with every change
};

class PageLookup {
public:
    PageLookup();
    ~PageLookup();
    // title: the page's game name; console: Plunder's console id; installed: the finished
    // download's files (empty when not downloaded).
    void Start(const std::string& title, const std::string& console, const std::vector<std::string>& installed);
    PageResult Result() const;
    unsigned Version() const;   // Result().version, without copying it
    // Where a badge is cached (it may not be downloaded yet); see ImageLoader::CachePath.
    static std::string BadgePath(const std::string& badge, bool locked);
private:
    struct Shared;
    std::shared_ptr<Shared> shared_;
    std::string key_;
};

}  // namespace Retro
