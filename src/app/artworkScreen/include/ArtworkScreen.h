#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "../../Screen.h"
#include "../../../art/ArtworkState.h"

// Settings -> Artwork: cover packs per console (from the plunder-art manifest),
// with Download / Update / Remove, and "Download all for my consoles".
class ArtworkScreen : public Screen {
public:
    ArtworkScreen();
    ~ArtworkScreen() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;

private:
    enum class Action { DownloadAll, Download, Update, Remove, View };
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
    std::vector<std::string> myConsolesToGet() const;
    void act(const Row& row, Action action, MenuSystem& menuSystem);
    void queuePack(const Art::PackInfo& pack);

    std::shared_ptr<Loaded> loaded_;
    std::thread loader_;
    int focus_ = 0;            // row index; -1 = the "Download all" button
    int focusAction_ = 0;
    int scroll_ = 0;
    std::string confirmRemove_;   // pack key waiting for "Remove?" confirmation
    std::string confirmName_;
};
