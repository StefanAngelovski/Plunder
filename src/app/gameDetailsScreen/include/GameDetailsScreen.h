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
        void tick() override;
        // Drawn in place of the cover when the game has none (the site's logo).
        void setPlaceholderLogo(const std::string& path) { placeholderPath_ = path; }
        // Where the game came from (a Sites id, the game page, the list's cover): its downloads entry.
        void setSource(const std::string& site, const std::string& gameUrl, const std::string& listCoverUrl = "") {
            site_ = site; gameUrl_ = gameUrl; listCoverUrl_ = listCoverUrl;
        }

    private:
        GameDetails details;
        std::string site_, gameUrl_, listCoverUrl_;
        std::optional<Downloads::Entry> queueEntry() const;   // this game in the download queue
        void pressAction(MenuSystem& menuSystem);              // the Download / status button
        int actionFocus_ = 0;            // 0: the Download / Installed button, 1: Remove game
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