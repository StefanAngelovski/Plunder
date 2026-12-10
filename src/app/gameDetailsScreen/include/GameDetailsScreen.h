#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <dirent.h>
#include <fstream>
#include <future>
#include <iostream>
#include <limits.h>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

// SDL
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>


// Other imports
#include "../../Screen.h"
#include "../../../model/GameDetails.h"
#include "../../menuApp/include/MenuSystem.h"
#include "../../consolePolicies/ConsoleFolderMap.h"
#include "../../consolePolicies/ConsoleZipPolicy.h"
#include "../../../utils/include/UiUtils.h"
#include "../../../utils/include/HttpUtils.h"
#include "../../../utils/include/StringUtils.h"
#include "../../ControllerButtons.h"
#include "../../../downloads/DownloadQueue.h"
#include "../../../sources/Sources.h"
#include "../../../art/MediaStore.h"

/// ========================================================== ///
class MenuSystem;

class GameDetailsScreen : public Screen {
    public:
        GameDetailsScreen(const GameDetails& details, SDL_Texture* iconTexture = nullptr);
        ~GameDetailsScreen();

        void render(SDL_Renderer* renderer, TTF_Font* font) override;
        void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
        void handleTap(int id, MenuSystem& menuSystem) override;
        bool scrollBy(int dyPixels) override;
        bool dragX(int dxPixels) override;          // the screenshot viewer follows the finger
        void dragXEnd(float vx) override;
        void tick() override;
        // Drawn in place of the cover when the game has none (the site's logo).
        void setPlaceholderLogo(const std::string& path) { placeholderPath_ = path; }
        // Where the game came from (a Sites id, the game page, the list's cover): its downloads entry.
        void setSource(const std::string& site, const std::string& gameUrl, const std::string& listCoverUrl = "") {
            site_ = site; gameUrl_ = gameUrl; listCoverUrl_ = listCoverUrl;
            tappedSite_ = site; tappedUrl_ = gameUrl;
        }
        // The list's title for the game (matches it to the same game on other sites).
        void setListTitle(const std::string& title) { listTitle_ = title; }

    private:
        GameDetails details;
        std::string site_, gameUrl_, listCoverUrl_;
        std::optional<Downloads::Entry> queueEntry() const;   // this game (any of its sources) in the download queue

        // Best source: the same game on other sites, ranked in the background; the
        // Download switches to the best one that has a download (see Sources).
        struct BestJob {
            std::mutex mutex;
            bool done = false;
            std::vector<Sources::Ranked> ranked;
            std::optional<Sources::Picked> picked;
            bool pickBusy = false, pickDone = false;   // a source chosen in the picker
            int pickIndex = -1;
            GameDetails pickDetails;
        };
        std::shared_ptr<BestJob> best_ = std::make_shared<BestJob>();
        bool bestStarted_ = false;
        GameDetails tapped_;                  // the page as opened
        std::string tappedSite_, tappedUrl_, listTitle_;
        std::vector<Sources::Ranked> ranked_; // empty until ranked
        int activeSource_ = -1;               // ranked_ index the Download uses
        std::string fromReason_;
        bool userChose_ = false;              // picked in Sources, or pressed Download: no more switching
        bool pickerOpen_ = false;
        int pickerFocus_ = 0;
        float pickerScrollPx_ = 0.0f;     // Sources list scroll (finger drag / D-pad)
        bool pickerFollowFocus_ = false;  // scroll the focused row into view on the next frame
        std::optional<Downloads::State> queuedState() const;
        bool checkRunning() const;   // the human check or the page reload after it
        void startBest();
        void pollBest();
        void useSource(int index, const GameDetails& page, const std::string& reason);
        void pickSource(int index);
        void renderPicker(SDL_Renderer* renderer);
        bool showSourcesRow() const { return ranked_.size() > 1 && activeSource_ >= 0; }

        // Screenshots (libretro title screen, gameplay snap) and the trailer link,
        // loaded in the background (Art::AppMedia); textures made on the render thread.
        static constexpr int kMaxShots = 4;
        struct MediaJob {
            std::mutex mutex;
            bool done = false;
            std::optional<Art::Media> media;
            SDL_Surface* shots[kMaxShots] = {};
            std::string captions[kMaxShots];   // "Title screen", "Gameplay", "Screenshot"
            ~MediaJob() { for (auto* s : shots) if (s) SDL_FreeSurface(s); }
        };
        std::shared_ptr<MediaJob> media_ = std::make_shared<MediaJob>();
        bool mediaStarted_ = false;
        std::optional<Art::Media> mediaInfo_;
        SDL_Texture* shots_[kMaxShots] = {};
        std::string shotCaptions_[kMaxShots];
        bool viewerOpen_ = false;
        int viewerIndex_ = 0;
        void startMedia();
        void pollMedia(SDL_Renderer* renderer);
        std::vector<int> shotIndexes() const;   // which of shots_ exist
        bool canPlayTrailer() const;
        void playTrailer();
        void openViewer(int shot);
        int neighborShot(int dir) const;        // the screenshot before (-1) / after (+1) viewerIndex_, wrapping
        void stepViewer(int dir);               // show the neighbor, sliding in from that side
        float viewerSlidePx_ = 0.0f;            // where the shown picture sits (drag / slide-in), eases to 0
        bool viewerDragging_ = false;
        void renderViewer(SDL_Renderer* renderer);
        void pressAction(MenuSystem& menuSystem);              // the Download / status button
        int stripFocus_ = -1;            // controller focus in the screenshot / trailer strip (-1: none)
        std::vector<int> stripTiles_;    // the strip's tiles as drawn: a shot index, or -1 for the trailer
        int actionFocus_ = 0;            // 0: the Download / Installed button, 1: Remove game, 2: Sources
        bool confirmRemove_ = false;     // "Remove <game>?" is open
        void renderRemoveConfirm(SDL_Renderer* renderer, const Downloads::Entry& entry);
        void removeInstalledGame();
        std::string placeholderPath_;
        SDL_Texture* placeholder_ = nullptr;   // owned, loaded on first use
        bool placeholderTried_ = false;
        SDL_Texture* iconTexture = nullptr;
        int aboutScrollOffset = 0;      // first fully visible line (for the D-pad)
        float aboutScrollPx = 0.0f;     // smooth scroll position of the About text, in pixels
        float aboutScrollTargetPx = 0.0f;
        float aboutMaxScrollPx = 0.0f;
        Uint32 aboutLastTick = 0, aboutStickTick = 0;
        static constexpr int kAboutLineH = 27;
        int aboutMaxVisibleLines = 0;
        int aboutTotalLines = 0;
        int aboutWrapWidth = -1;            // width aboutWrapped was computed for
        std::vector<std::string> aboutWrapped;
        bool buttonFocused = false; // True if download button is focused
        Uint32 buttonFocusStart = 0; // For animation timing
        float buttonBorderAnim = 0.0f; // 0.0 = corners, 1.0 = full border
        Uint32 lastAnimTime = 0; // For smooth animation
        
        // Download popup state
        bool showDownloadPopup = false;
        std::string downloadPopupMessage;

        // Sites with a human check (Vimm's Lair, GameDetails::verifyUrl): the
        // page is fetched again once there is a session, then the download starts.
        struct Refetch {
            std::mutex mutex;
            bool busy = false, done = false;
            GameDetails result;
        };
        std::shared_ptr<Refetch> refetch_ = std::make_shared<Refetch>();
        int triedSession_ = 0;          // VimmAccount::Generation() the details were last fetched with
        bool browserOpen_ = false;      // waiting for the check in the browser (Android)
        void startDownloadNow();        // details.downloadUrl -> the download queue
        void downloadNeedsCheck();      // Download pressed while the site wants the check
        void openCheck();               // the browser (Android) or how to do it (elsewhere)
        void startRefetch();
        void pollCheck();               // results of the browser and of startRefetch()
        
        // Audio
        Mix_Chunk* cancelSound = nullptr;
        Mix_Music* cancelMusic = nullptr;
        bool mixerInitialized = false;

    public:
        void setAboutScrollOffset(int offset) { aboutScrollOffset = offset; }
        int getAboutScrollOffset() const { return aboutScrollOffset; }
};