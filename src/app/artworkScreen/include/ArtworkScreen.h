#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "../../Screen.h"
#include "../../../art/ArtworkState.h"
#include "../../screenListing/include/SearchBar.h"

// Settings -> Artwork: cover packs per console (from the plunder-art manifest),
// with Download / Update / Remove, and "Download all for my consoles".
class ArtworkScreen : public Screen {
public:
    ArtworkScreen();
    // The screenshot harness: this manifest (JSON) instead of the network's.
    explicit ArtworkScreen(const std::string& fixtureManifest);
    // The screenshot harness: this pack shown downloading, `progress` of the way.
    void showDownloadingForScreenshot(const std::string& key, float progress) { fixtureDownloading_[key] = progress; }
    ~ArtworkScreen() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;

private:
    enum class Action { DownloadAll, DownloadEverything, Download, Update, Remove, View };
    struct Row {
        Art::PackInfo pack;
        Art::RowState state = Art::RowState::Download;
        float progress = -1.0f;      // while downloading
        bool listed = true;          // false: installed but not in the manifest (offline)
        std::vector<Action> actions;
    };
    struct Loaded {                  // filled by the manifest thread
        std::mutex m;
        bool done = false;
        Art::Manifest manifest;
    };

    std::vector<Row> rows() const;
    // The rows matching the search field (the "Download all" buttons use every row).
    std::vector<Row> shownRows(const std::vector<Row>& all) const;
    // Listed packs to get for consoles that already have games (Download or Update).
    std::vector<const Row*> myConsolesToGet(const std::vector<Row>& list);
    // Every listed pack not installed or out of date.
    static std::vector<const Row*> everythingToGet(const std::vector<Row>& list);
    // The buttons above the list: "My consoles" (when it has any) and "Download all".
    std::vector<Action> topActions(const std::vector<Row>& list);
    void act(const Row& row, Action action, MenuSystem& menuSystem);
    void queuePack(const Art::PackInfo& pack);

    static const char* label(Action a);
    bool moved_ = false;            // the user has moved focus (don't jump to the top buttons)
    std::shared_ptr<Loaded> loaded_;
    std::map<std::string, float> fixtureDownloading_;   // showDownloadingForScreenshot
    std::map<std::string, bool> hasGames_;   // pack key -> ROM folder has games (checked once)
    bool hasGamesChecked_ = false;
    std::thread loader_;
    int focus_ = -1;           // row index; -1 = the "Download all" button (starts there when shown)
    int focusAction_ = 0;
    float scrollPx_ = 0.0f;   // list scroll, in pixels (follows the finger)
    int scrolledToFocus_ = -2; // focus the list was last scrolled to show
    int maxScrollPx_ = 0;
    std::string confirmRemove_;   // pack key waiting for "Remove?" confirmation
    std::string confirmName_;
    SearchBar search_{"Search consoles"};
};
