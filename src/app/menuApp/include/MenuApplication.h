#pragma once
#include "../../../catalog/include/Catalog.h"
#include <functional>
#include <map>
#include <mutex>

#include "MenuSystem.h"
#include "../../Screen.h"
#include "MenuScreen.h"
#include "../../homeScreen/include/HomeScreen.h"
#include "../../../ui/RecentGames.h"
#include "../../screenListing/include/ListScreen.h"
#include "../../loadingScreen/include/LoadingScreen.h"
#include "../../gameDetailsScreen/include/GameDetailsScreen.h"
#include "../../settingsScreen/include/SettingsScreen.h"
#include "../../themesScreen/include/ThemesScreen.h"
#include "../../patchNotesScreen/include/PatchNotesScreen.h"
#include "../../consolePolicies/GameListData.h"
#include "../../../utils/include/UiUtils.h"
#include "../../../utils/include/HttpUtils.h"
#include "../../../utils/include/UpdateChecker.h"
#include "../../../scraper/SiteScraper.h"
#include "../../../scraper/Sites.h"
#include "../../../scraper/GithubReleases/include/GitHubReleasesScraper.h"
#include "../../consolePolicies/ConsoleFolderMap.h"
#include "../../../downloads/DownloadQueue.h"

// SDL
#include <atomic>
#include <thread>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_mixer.h>

// STL
#include <memory>
#include <string>
#include <vector>
#include <thread>
#include <iostream>
#include <utility>

// Descriptor for a ROM site (scraper + metadata)
struct SiteDescriptor {
    std::string id;        // stable id & display label
    std::shared_ptr<SiteScraper> scraper;
};

class MenuApplication {
private:
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    TTF_Font* font = nullptr;
    SDL_GameController* controller = nullptr;
    // Button hints follow the controller that sent the latest button/axis event. Worked out
    // again only when that controller changes; `devicesChanged` (hotplug, start) also asks
    // the OS again whether the device has a pad of its own (Android: JNI and binder calls).
    void updatePadStyle(SDL_GameController* pad, bool devicesChanged = false);
    SDL_GameController* styledPad_ = nullptr;   // the pad the hints are drawn for
    bool builtInPad_ = false, builtInPadKnown_ = false;
    MenuSystem* menuSystem = nullptr;
    bool running = false;
    std::vector<SiteDescriptor> siteRegistry;
    int currentSiteIndex = -1; // index into siteRegistry
    // "All Sites": every game once, from the catalog (lists are "all:<console key>", "all:" = every console).
    static constexpr const char* kAllSites = "All Sites";
    static constexpr int kAllPageSize = 500;
    // Per list, built on its first page. Shared with the loading workers, which may outlive the app.
    struct AllBrowse {
        std::mutex m;
        std::map<std::string, std::shared_ptr<const Catalog::BrowseList>> lists;
    };
    std::shared_ptr<AllBrowse> allBrowse_ = std::make_shared<AllBrowse>();
    void openAllSites();
    std::string currentSite;   // cached convenience (display or id)
    std::string currentConsoleName; // track current console for persistence
    std::unique_ptr<Downloads::Queue> downloads_;   // the app-wide download queue
    // Tells the OS how downloads are going every 2 s (Android: the notification).
    // A thread of its own: the main loop is paused while Android has the app in the background.
    std::thread downloadsNotifier_;
    std::atomic<bool> stopNotifier_{false};
    void notifyDownloads();
public:
    MenuApplication();
    ~MenuApplication();
    bool initialize();
    void run();
private:
    void cleanup();
    void initController();
    void handleControllerHotplug(const SDL_Event& e);
    bool touchBar_ = false;        // a finger is dragging the scrollbar
    SDL_Rect touchBarRect_{0, 0, 0, 0};
    void setupScreens();
    void buildSiteRegistry();
    std::shared_ptr<SiteScraper> currentScraper() const;
    int findSiteIndexById(const std::string& id) const;
    void processEvent(const SDL_Event& e);
    // Touch / mouse: taps hit Touch targets, drags and swipes become D-pad presses.
    bool handleTouch(const SDL_Event& e);
    void pressButton(int button);
    bool staleLoad(const SDL_Event& e) const;   // a load that began before the stack was last cleared
    void logInput(const SDL_Event& e);   // PLUNDER_LOG_INPUT
    void updateLayoutSize();   // layout width from the window's shape
    bool touchDown_ = false;
    bool touchDragged_ = false;
    int touchStartX_ = 0, touchStartY_ = 0, touchStepY_ = 0, touchLastX_ = 0;
    bool touchEdge_ = false;         // the finger went down at the left edge (may open the menu)
    bool touchHorizontal_ = false;   // the current drag moves a screen sideways (dragX)
    float touchVx_ = 0.0f;           // finger speed, UI px/s
    float touchVy_ = 0.0f;           // finger speed up / down, UI px/s
    int touchLastY_ = 0;
    bool touchScrolledPx_ = false;   // this drag scrolled a screen by pixels (Screen::scrollBy)
    // A flick keeps a pixel-scrolled screen sliding after the finger lifts, slowing down.
    float flingV_ = 0.0f, flingCarry_ = 0.0f;   // px/s; the fraction of a pixel not yet scrolled
    Uint32 flingLast_ = 0;
    const Screen* flingScreen_ = nullptr;       // stops when another screen shows
    void stepFling(bool& needsRedraw);
    Uint32 touchLastTime_ = 0;
    Uint32 touchStartTime_ = 0;
    void handleConsolesLoaded(std::vector<ListItem>* consolesPtr);
    void openConsole(const ListItem& item);
    void handleGamesLoaded(GameListData* gameData);
    void handleGameDetailsLoaded(struct DetailsWithTexture* detailsWithTex);
    void handlePatchNotesLoaded(std::vector<std::string>* linesPtr);
    // Home (the start screen) and the games opened lately (its hero and Continue browsing).
    std::shared_ptr<HomeScreen> home_;
    ui::RecentGames recent_;
    void recordRecent(const ui::RecentGame& game);   // saved to recent.json (never in fixtures mode)
    std::vector<std::string> recentSites_;          // site ids, last used first (recent_sites.json)
    void recordSite(const std::string& siteId);     // a site was used: Rom Sites lists it first
    std::vector<std::string> recentConsoles_;       // "site|console" keys, last opened first (same file)
    void recordConsole(const std::string& label);   // a console of currentSite was opened: listed first
    void saveRecentSites() const;
    // A game from Home: its game page, through its own site (like a search result).
    void openGameFromHome(const ListItem& game, SDL_Texture* cover);
    // Home's "Recently added": the first page of `site`'s list for the console of the user's last game there.
    void fetchRecentlyAddedAsync(const std::string& site, const std::string& consoleName);
    void updateCurrentScreenAnimations(bool& needsRedraw);
    void fetchConsolesAsync();
    void fetchGamesAsync(const std::string& baseUrl, int page, bool showLoadingScreen, const std::string& title = "");
    void fetchGameDetailsAsync(const ListItem& game, SDL_Texture* iconTexture, const std::string& consoleName);
    static void fetchPatchNotesAsync(std::shared_ptr<PatchNotesScreen> patchScreen);
    void showNoInternetAndExit();
    // Screenshot harness (PLUNDER_SCREENSHOT, PLUNDER_START, PLUNDER_FIXTURES; see tools/ui/screenshots.sh).
    void openStartScreen(const std::map<std::string, std::function<void()>>& destinations);
    void openFixtureGames(bool openFirstGame);
    void openFixtureSearch(const std::string& start);
    void openFixtureConsoles();
    // Fixtures mode: the sample games of fixtures/ui/games.json (ids "fixture://<id>", as in queue.json).
    void loadFixtureGames();
    std::vector<std::string> fixturePatchNotes() const;
    bool openFixtureGame(const std::string& url, SDL_Texture* cover);   // its page; false if not a fixture game
    // The Library's sizes in fixtures mode: "librarySizes" (gameUrl -> bytes) of fixtures/ui/queue-library.json.
    std::function<long long(const Downloads::InstalledGame&)> fixtureLibrarySizes() const;
    std::vector<ListItem> fixtureItems_;
    std::vector<GameDetails> fixtureDetails_;
    std::string fixtureTitle_;
    void saveScreenshotIfDue();
    bool fixtures_ = false;
    std::string screenshotPath_;
    int screenshotFrames_ = 90, frameCount_ = 0;
};