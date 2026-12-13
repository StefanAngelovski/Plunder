#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "../../Screen.h"
#include "../../../downloads/DownloadQueue.h"

// The Library: every game Plunder installed, grouped by console, with its size on disk.
// A opens the game page, X (or a row's Remove button) removes it after a confirmation;
// the files are deleted on the queue's worker (Queue::uninstallAsync), so the screen never waits.
class LibraryScreen : public Screen {
public:
    struct Actions {
        // Opens the game's page (the way Home opens a recent game). `cover` stays the screen's.
        std::function<void(const Downloads::InstalledGame& game, SDL_Texture* cover)> openGame;
        // A game's size in bytes, run off the UI thread. Unset: SizeOnDisk(game.files).
        // Screenshots set it (their fixture files don't exist).
        std::function<long long(const Downloads::InstalledGame& game)> sizeOf;
    };
    explicit LibraryScreen(Actions actions);
    ~LibraryScreen() override;

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;
    void tick() override;

    // Screenshots: "remove" opens the confirmation for the first game, "removing" shows its row
    // as while it is being removed.
    void showForScreenshot(const std::string& what);

private:
    // Installed games as listed: the queue's, plus the ones being removed (the queue has already
    // forgotten them), art packs left out, grouped and sorted (GroupLibrary). Every kRebuildMs
    // (removals asked elsewhere), and at once with `force` (a removal asked or reported here).
    void rebuild(bool force = false);
    Uint32 builtAt_ = 0;
    bool built_ = false;
    const Downloads::InstalledGame* focusedGame() const;
    int focusIndex() const;                      // into games_ (-1: none)
    void moveFocus(int delta);
    void jumpGroup(int delta);
    void askRemove(const Downloads::InstalledGame& game);
    void confirmRemove();
    void open(const Downloads::InstalledGame& game);
    // Removing (asked here, or queued or running in the queue from anywhere): no Open, no second Remove.
    bool isRemoving(const std::string& gameUrl) const;
    long long sizeOf(const Downloads::InstalledGame& game);   // -1 while it's being worked out
    SDL_Texture* coverFor(SDL_Renderer* renderer, const Downloads::InstalledGame& game, std::string& key);

    Actions actions_;
    std::vector<std::pair<std::string, std::vector<Downloads::InstalledGame>>> groups_;   // console, games
    std::vector<const Downloads::InstalledGame*> games_;   // every listed game, in order
    std::vector<long long> sizes_;                          // games_' sizes on disk, -1 = not known yet
    std::string focusUrl_;
    int lastFocus_ = 0;      // games_ index of the focus last frame: where it goes when its game leaves
    float scroll_ = 0, maxScroll_ = 0;
    bool reveal_ = true;     // bring the focused row into view at the next render
    SDL_Renderer* renderer_ = nullptr;

    // Removals asked from here: shown as "Removing…" until the queue's worker reports back.
    std::map<std::string, Downloads::InstalledGame> removing_;
    struct Done { std::string gameUrl; bool ok; std::string message; };
    struct Results { std::mutex m; std::vector<Done> done; };
    std::shared_ptr<Results> results_ = std::make_shared<Results>();   // the worker holds a weak_ptr
    std::string confirmUrl_;     // "Remove <game>?" is open for this game
    std::string notice_;         // a removal that failed: its message, until OK
    std::map<std::string, SDL_Texture*> covers_;   // by path; nullptr = none
    // The cover path each game resolved to (by gameUrl): its cached cover for good; the site's
    // logo (no cover yet) is checked again after a while, so a cover that arrives shows.
    struct CoverPath { std::string path; bool cover = false; Uint32 at = 0; };
    std::map<std::string, CoverPath> coverPaths_;
};
