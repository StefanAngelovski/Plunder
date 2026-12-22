#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "../../Screen.h"
#include "../SettingsList.h"
#include "../SettingsModel.h"

// Settings: a grouped list (SettingsList) whose rows change things at once: Interface (size,
// card size, cover shape, theme, accent, effects, rotation on Android, intro video), Sources
// and accounts, Storage (ROM folders, artwork, clear cache), About (updates, patch notes).
// Rows that open screens call the Actions; the cache is sized and cleared on a worker, and
// the update check / download run on workers too, so the screen never waits.
class SettingsScreen : public Screen {
public:
    struct Actions {
        std::function<void()> openThemes, openArchive, openVimm, openRetro, openRomFolders, openArtwork, openPatchNotes;
        // Re-picks the size class and canvas (MenuApplication::updateLayoutSize) after Interface size.
        std::function<void()> relayout;
        // The cache's size in bytes, run off the UI thread. Unset: the real cache folder.
        // Screenshots set it (fixtures mode); then nothing is ever deleted either.
        std::function<long long()> cacheBytes;
        bool offline = false;   // fixtures mode: never checks for updates (no network)
    };
    explicit SettingsScreen(Actions actions);

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;
    void tick() override;

    // Screenshots: "scrolled" focuses Patch notes (About in view), "effects" Reduce effects,
    // "clear" opens the cache dialog.
    void showForScreenshot(const std::string& what);

    // The app's cache folder (covers, media), which Clear cache empties.
    static std::string CacheDir();

private:
    // The update check and download: app-wide, so leaving Settings doesn't lose a download,
    // and shared with the workers (they hold it, never the screen).
    struct UpdateFlow;
    // The cache's size, worked out / cleared on a worker that holds a weak_ptr to it.
    struct CacheState {
        std::mutex m;
        long long bytes = -1;   // -1: not known yet
        bool clearing = false;
        bool failed = false;    // the last clear left something behind
    };

    // The account / folder lines (files on the SD card), read on a worker (refreshFacts).
    struct Facts {
        std::mutex m;
        bool known = false;
        bool archive = false, vimm = false, retro = false;
        std::string archiveName, retroName;
        int retroPoints = 0;
        size_t customFolders = 0, packs = 0;
    };
    void refreshFacts();

    std::vector<SettingsList::Group> buildRows();
    void apply(const SettingsList::Change& c);
    void refreshCacheSize();
    void clearCache();
    void pressUpdate();
    SettingsModel::UpdateView updateView() const;

    Actions actions_;
    SettingsList list_;
    std::shared_ptr<CacheState> cache_ = std::make_shared<CacheState>();
    std::shared_ptr<Facts> facts_ = std::make_shared<Facts>();
    bool refreshOnReturn_ = false;   // a screen opened from here: re-read the facts when back on top
    bool confirmClear_ = false;
    int dialogFocus_ = 0;
    bool android_ = false;
    bool desktop_ = false;   // a PC window: Zoom instead of Interface size
    SDL_Renderer* renderer_ = nullptr;   // for the window's size ("Auto picks ...")
};
