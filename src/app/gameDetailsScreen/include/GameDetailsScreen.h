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
#include "DownloadManager.h"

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

    private:
        GameDetails details;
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
        
        // Audio
        Mix_Chunk* cancelSound = nullptr;
        Mix_Music* cancelMusic = nullptr;
        bool mixerInitialized = false;
        
        // Download manager
        DownloadManager downloadManager;
    public:
        void setAboutScrollOffset(int offset) { aboutScrollOffset = offset; }
        int getAboutScrollOffset() const { return aboutScrollOffset; }
};