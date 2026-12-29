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
#include "../../../retro/RetroService.h"
#include "../GamePageLayout.h"
#include <map>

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
        bool dragX(int dxPixels) override;          // the screenshot viewer and the Media row follow the finger
        void dragXEnd(float vx) override;
        void touchDown(int x, int y) override;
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
        // Called once the page's art is in with the picture Home's banner should use (GamePage::BannerArt).
        void setOnBannerArt(std::function<void(const std::string&)> f) { onBannerArt_ = std::move(f); }
        // Screenshots (PLUNDER_START=game-*, fixtures only): "sources" opens the Sources list with
        // sample sources, "remove" the remove confirmation, "popup" a message, "media" puts
        // `shots` (owned from here on) in the Media row and focuses it, "viewer" opens them.
        void showForScreenshot(const std::string& what, const std::vector<SDL_Texture*>& shots);

    private:
        GameDetails details;
        std::string site_, gameUrl_, listCoverUrl_;
        std::optional<Downloads::Entry> queueEntry() const;   // this game (any of its sources) in the download queue
        mutable std::string checkedFilesFor_;   // queueEntry: the game and sources last checked for deleted files
        mutable Uint32 checkedFilesAt_ = 0;     // and when (SDL_GetTicks)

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
        static constexpr int kTapBack = 33;   // the back button (Portrait, touch mode)
        static constexpr int kTapArt = 34;    // the picture behind the page: shown full screen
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
            SDL_Surface* hero = nullptr;       // Steam: wide art for the top of the page
            std::string heroUrl;               // the URL it came from
            SDL_Surface* logo = nullptr;       // Steam: the game's logo
            SDL_Surface* trailerThumb = nullptr;   // YouTube: the video's thumbnail
            SDL_Surface* cover = nullptr;      // the page's own picture, when the list had none (1337x)
            ~MediaJob() {
                if (cover) SDL_FreeSurface(cover);
                if (trailerThumb) SDL_FreeSurface(trailerThumb);
                for (auto* s : shots) if (s) SDL_FreeSurface(s);
                if (hero) SDL_FreeSurface(hero);
                if (logo) SDL_FreeSurface(logo);
            }
        };
        std::shared_ptr<MediaJob> media_ = std::make_shared<MediaJob>();
        bool mediaStarted_ = false;
        SDL_Texture* ownCover_ = nullptr;   // iconTexture when the page loaded it (MediaJob::cover)
        std::optional<Art::Media> mediaInfo_;
        SDL_Texture* shots_[kMaxShots] = {};
        std::string shotCaptions_[kMaxShots];
        bool viewerOpen_ = false;
        int viewerIndex_ = 0;
        bool startMedia();
        std::string mediaKey() const;       // the console's art / media key ("" not known yet)
        std::string displayTitle() const;   // the name at the top (file-name clutter removed)   // false: not yet (the console isn't known)
        void pollMedia(SDL_Renderer* renderer);
        std::vector<int> shotIndexes() const;   // which of shots_ exist
        bool canPlayTrailer() const;
        void playTrailer();
        void openViewer(int shot);              // a screenshot; kViewerArt: the page's picture
        // RetroAchievements (src/retro): the Achievements section under Media (focus row 3) and an
        // achievement's sheet. GameDetailsRetro.cpp.
        Retro::PageLookup retro_;
        Retro::PageResult retroRes_;
        std::map<std::string, SDL_Texture*> badgeTex_;   // badge file -> texture
        std::map<std::string, Uint32> badgeChecked_;     // badge file -> when last looked for
        // On the page: two rows of badges (achGrid_), then View all (focus index achGrid_.shown).
        int achIdx_ = 0;              // the focused badge, or achGrid_.shown: the View all button
        int achSheet_ = -1;           // the achievement in the sheet; -1: none
        int achCount_ = 0;            // badges drawn last frame (0: the section has nothing to focus)
        GamePage::BadgeGrid achGrid_{1, 0};
        int achTop_ = 0, achStep_ = 0, achBadge_ = 0;   // page y of the first badge row, row pitch, badge size
        int achButtonY_ = 0;                            // page y of View all
        // View all: every achievement, full screen.
        bool achListOpen_ = false;
        int achListIdx_ = 0;
        float achListScroll_ = 0.0f;
        bool achListFollow_ = false;   // keep achListIdx_ in view next frame
        static constexpr int kTapAch = 2000, kTapAchClose = 1990, kTapAchPanel = 1991, kTapAchOpen = 1992,
                             kTapAchAll = 1993, kTapAchListClose = 1994, kTapAchList = 5000;
        void updateRetro();
        void renderAchievements(SDL_Renderer* renderer, int& py, int off, const SDL_Rect& band);
        void renderAchievementList(SDL_Renderer* renderer);
        void renderAchievementSheet(SDL_Renderer* renderer);
        SDL_Texture* badgeTexture(SDL_Renderer* renderer, const Retro::Achievement& a, bool earned);
        bool achievementInput(const SDL_Event& e);   // true: used (the sheet, or focus row 3)
        void openAchievementPage();
        void openAchievementList(int focus);
        // A screenshot open on a portrait screen turns it landscape; closing it turns it back.
        void syncViewerRotation();
        bool viewerTurned_ = false;
        static constexpr int kViewerArt = -1;
        SDL_Texture* viewerTexture(int shot) const;
        SDL_Texture* artTexture() const;        // the picture at the top of the page (none: nullptr)
        int neighborShot(int dir) const;        // the screenshot before (-1) / after (+1) viewerIndex_, wrapping
        void stepViewer(int dir);               // show the neighbor, sliding in from that side
        float viewerSlidePx_ = 0.0f;            // where the shown picture sits (drag / slide-in), eases to 0
        bool viewerDragging_ = false;
        void renderViewer(SDL_Renderer* renderer);
        void pressAction(MenuSystem& menuSystem);              // the Download / status button
        // The console the game is saved for (its ROM folder): a grid of this device's consoles,
        // the current one first. Picking one sets details.mappedFolder / consoleName.
        void openConsolePicker(MenuSystem& menuSystem);
        bool needsConsole() const;                             // something to download, no folder
        std::string chosenFolder_, chosenName_;                // the console picked here ("" = none): kept across sources

        // ---- The page: one scrolling page over the game's art (drawn in GameDetailsDraw.cpp) ----
        // Backdrop: Steam's hero art (sharp at the top), else a screenshot or the cover,
        // blurred behind everything (ui::Backdrop). The kit keeps the blurred and rounded copies.
        SDL_Texture* heroTex_ = nullptr;      // owned
        SDL_Texture* logoTex_ = nullptr;      // owned
        SDL_Texture* trailerThumb_ = nullptr; // owned: the YouTube trailer's thumbnail
        void renderBackdrop(SDL_Renderer* renderer, float scroll, bool portrait, int artH);
        SDL_Texture* backdropSource() const;
        SDL_Texture* shownHero() const;         // heroTex_ where the layout shows it, else nullptr
        std::string keyOf(SDL_Texture* tex) const;   // the kit's cache key for one of the page's pictures
        // Scrolling (smooth, eased to the target).
        float pageScroll_ = 0.0f, pageScrollTarget_ = 0.0f, pageMaxScroll_ = 0.0f;
        Uint32 pageTick_ = 0;
        int galleryTop_ = 0, galleryBottom_ = 0, aboutTop_ = 0;   // page positions, measured while drawing
        bool galleryFollow_ = false;          // scroll the Media row into view once it is measured
        float galleryScrollTarget() const;    // the page scroll that shows the Media row above the footer
        // Controller focus: 0 the action buttons, 1 the gallery, 2 reading (Down scrolls).
        int focusRow_ = 0;
        int actionIdx_ = 0;                   // which action button
        std::vector<int> actionIds_;          // the action buttons as drawn: 0 Download, 6 Sources, 29 Trailer, 3 Remove
        int galleryIdx_ = 0;
        float galleryScroll_ = 0.0f;          // the gallery row's horizontal scroll
        // Touch: the Media row scrolls with the finger and keeps sliding after a flick, until the
        // D-pad moves its focus again (then it follows the focus).
        bool galleryFree_ = false;            // scrolled by touch: don't pull it back to the focus
        bool touchOnGallery_ = false, galleryDragging_ = false;
        float galleryMax_ = 0.0f;             // the row's furthest scroll, measured while drawing
        float galleryVel_ = 0.0f;             // flick speed, UI pixels per second
        Uint32 galleryTick_ = 0;
        std::vector<int> stripTiles_;         // the gallery's tiles as drawn: a shot index, or -1 for the trailer
        void focusRow(int row);
        // The download screen (Android): the trailer behind the download's progress.
        bool stageOpen_ = false;
        Uint32 stageSentAt_ = 0;
        bool canShowStage() const;
        void openStage();
        void updateStage();
        void activate(int id, MenuSystem& menuSystem);
        bool confirmRemove_ = false;     // "Remove <game>?" is open
        void renderRemoveConfirm(SDL_Renderer* renderer, const Downloads::Entry& entry);
        void renderPopup(SDL_Renderer* renderer);
        void removeInstalledGame();
        // Remove runs on the queue's worker (Queue::uninstallAsync); its result lands here and
        // tick() shows it. The worker holds only a weak_ptr: the page may be gone by then.
        struct RemoveResult { std::mutex m; bool ready = false, ok = false; std::string message; };
        std::shared_ptr<RemoveResult> removeResult_ = std::make_shared<RemoveResult>();
        std::string removingUrl_;          // the game being removed ("" = none)
        bool removing() const;             // Remove pressed and its result not shown yet, or the queue removing this game
        void pollRemove();
        std::string placeholderPath_;
        SDL_Texture* placeholder_ = nullptr;   // owned, loaded on first use
        bool placeholderTried_ = false;
        SDL_Texture* iconTexture = nullptr;
        Uint32 stickTick_ = 0;
        int aboutWrapWidth = -1;            // width aboutWrapped was computed for
        std::vector<std::string> aboutWrapped;
        
        // Download popup state
        bool showDownloadPopup = false;
        // A store game's Play / Install / Store page (details.isStore) and its "Starting…" label.
        void runStoreAction(bool storePage);
        std::string storeStatus_;
        Uint32 storeStatusAt_ = 0;
        std::string downloadPopupMessage;
        std::string downloadPopupTitle;   // "" = from the message ("Download" / "Something went wrong")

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
        bool hostCheckOpen_ = false;    // waiting for FuckingFast's check in the web view (FitGirl)
        void startDownloadNow(bool asTorrent = false);   // details.downloadUrl (or its torrent) -> the download queue
        void startTorrentDownload() { startDownloadNow(true); }
        bool torrentOnly() const;   // no direct download, but a torrent this build can fetch (the main button)
        void passHostCheck();           // FitGirl: open FuckingFast's check in the web view
        void downloadNeedsCheck();      // Download pressed while the site wants the check
        void openCheck();               // the browser (Android) or how to do it (elsewhere)
        void startRefetch();
        void pollCheck();               // results of the browser and of startRefetch()
        
        // Audio
        Mix_Chunk* cancelSound = nullptr;
        Mix_Music* cancelMusic = nullptr;
        bool mixerInitialized = false;
        std::function<void(const std::string&)> onBannerArt_;
};