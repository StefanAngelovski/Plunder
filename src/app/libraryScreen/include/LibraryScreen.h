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
#include "../../../stores/StoreGame.h"

// The Library: every game Plunder installed, grouped by console, with its size on disk, and
// (Linux desktop) the games of the PC stores' launchers (src/stores: Steam, Heroic, Lutris).
// Tabs: All, PC (store games and downloaded PC games), then each console; L / R switch.
// Three views (Start / V, or the header's button; kept between runs): List (rows by group), Grid
// (covers) and Carousel (big covers that glide to the chosen one).
// A opens the game's page: a downloaded game's site page, a store game's page with Play (installed),
// Install or Store page. X (or a row's Remove button) removes a downloaded game after a
// confirmation; the files are deleted on the queue's worker (Queue::uninstallAsync), so the
// screen never waits. A store game's row also has its Play / Install / Store page buttons; Y
// opens its store page.
class LibraryScreen : public Screen {
public:
    struct Actions {
        // Opens the game's page (the way Home opens a recent game). `cover` stays the screen's.
        std::function<void(const Downloads::InstalledGame& game, SDL_Texture* cover)> openGame;
        // A game's size in bytes, run off the UI thread. Unset: SizeOnDisk(game.files).
        // Screenshots set it (their fixture files don't exist).
        std::function<long long(const Downloads::InstalledGame& game)> sizeOf;
        // Opens a store game's page (Play / Install / Store page). Unset: A runs its first action.
        std::function<void(const Stores::StoreGame& game, SDL_Texture* cover)> openStoreGame;
    };
    enum class View { List, Grid, Carousel };
    explicit LibraryScreen(Actions actions);
    ~LibraryScreen() override;

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;
    void tick() override;

    // Screenshots: "remove" opens the confirmation for the first game, "removing" shows its row
    // as while it is being removed; "pc" shows the PC tab.
    void showForScreenshot(const std::string& what);
    void setView(View v);

private:
    // A listed game: one of Plunder's downloads or a store game (exactly one is set).
    struct Item {
        const Downloads::InstalledGame* dl = nullptr;
        const Stores::StoreGame* st = nullptr;
        std::string key() const { return dl ? dl->gameUrl : st->key(); }
        const std::string& title() const { return dl ? dl->title : st->title; }
    };
    struct Group {
        std::string name, consoleId;
        bool store = false;
        std::vector<Downloads::InstalledGame> dl;
        std::vector<Stores::StoreGame> st;
        size_t size() const { return dl.size() + st.size(); }
    };
    // A store game's actions, as its row's buttons: Play; or Install and / or Store page.
    enum class StoreAction { Play, Install, StorePage };
    static std::vector<StoreAction> storeActions(const Stores::StoreGame& g);
    void runStoreAction(const Stores::StoreGame& g, StoreAction a);
    void switchTab(int delta);
    void selectTab(const std::string& tab);
    // Installed games as listed: the queue's, plus the ones being removed (the queue has already
    // forgotten them), art packs left out, grouped and sorted (GroupLibrary). Every kRebuildMs
    // (removals asked elsewhere), and at once with `force` (a removal asked or reported here).
    void rebuild(bool force = false);
    Uint32 builtAt_ = 0;
    bool built_ = false;
    const Item* focusedItem() const;
    int focusIndex() const;                      // into games_ (-1: none)
    void moveFocus(int delta);
    void askRemove(const Downloads::InstalledGame& game);
    void confirmRemove();
    void open(const Downloads::InstalledGame& game);
    void openItem(const Item& item);             // its page (a store game's too)
    // Grid and Carousel: the covers (LibraryViews.cpp). The touch id of a card is index * 10.
    void renderGrid(SDL_Renderer* r, const SDL_Rect& band, int focusIdx, bool dialogOpen);
    void renderCarousel(SDL_Renderer* r, const SDL_Rect& band, int focusIdx, bool dialogOpen);
    std::string itemSubtitle(const Item& item, size_t index) const;
    void cycleView();
    View view_ = View::List;
    int gridCols_ = 1;                           // the grid's columns at the last draw (Up / Down step)
    float carouselPos_ = 0;                      // the carousel's position (an index), easing to the focus
    Uint32 carouselAt_ = 0;                      // the last frame's time
    bool openStoreForShot_ = false;              // screenshots: open a store game's page after the first frame
    // Removing (asked here, or queued or running in the queue from anywhere): no Open, no second Remove.
    bool isRemoving(const std::string& gameUrl) const;
    long long sizeOf(const Downloads::InstalledGame& game);   // -1 while it's being worked out
    SDL_Texture* coverFor(SDL_Renderer* renderer, const Downloads::InstalledGame& game, std::string& key);
    SDL_Texture* storeCover(SDL_Renderer* renderer, const Stores::StoreGame& game, std::string& key);
    SDL_Texture* coverFor(SDL_Renderer* renderer, const Item& item, std::string& key);
    SDL_Texture* texture(SDL_Renderer* renderer, const std::string& path);

    Actions actions_;
    std::vector<Group> downloads_;                 // Plunder's downloads, by console
    std::vector<Group> stores_;                    // the store games, by store (rebuilt when Stores::Version changes)
    unsigned storesVersion_ = 0;
    bool storesBuilt_ = false;
    std::vector<std::string> tabs_;
    std::string tab_ = "All";
    std::vector<const Group*> groups_;             // the tab's groups, in order
    std::vector<Item> games_;                      // the tab's games, in order
    std::vector<long long> sizes_;                 // games_' sizes on disk, -1 = not known yet, -2 = none (a store game)
    std::string focusUrl_;                         // the focused game's Item::key()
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
    std::string notice_;         // a removal or launch that failed: its message, until OK
    std::string noticeTitle_;
    std::string status_;         // "Starting Portal 2 in Steam…": shown a few seconds
    Uint32 statusAt_ = 0;
    std::map<std::string, SDL_Texture*> covers_;   // by path; nullptr = none
    // The cover path each game resolved to (by gameUrl): its cached cover for good; the site's
    // logo (no cover yet) is checked again after a while, so a cover that arrives shows.
    struct CoverPath { std::string path; bool cover = false; Uint32 at = 0; };
    std::map<std::string, CoverPath> coverPaths_;
    // Store covers being downloaded (by URL), on a worker; done ones are found in the cache.
    struct CoverDownloads { std::mutex m; std::map<std::string, bool> running; };
    std::shared_ptr<CoverDownloads> coverDownloads_ = std::make_shared<CoverDownloads>();
};
