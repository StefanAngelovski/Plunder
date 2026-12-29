#include "../InlineTrailer.h"
#include "../../downloads/Downloads.h"
#include "../downloadsScreen/include/DownloadsScreen.h"
#include "../downloadsScreen/include/AddTorrentScreen.h"
#include "../libraryScreen/include/LibraryScreen.h"
#include <sys/stat.h>
#include "include/MenuApplication.h"
#include "../ControllerButtons.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Touch.h"
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <cstdio>
#include "../../utils/include/Theme.h"
#include "../../Version.h"
#include "../../catalog/include/Catalog.h"
#include "../globalSearch/include/GlobalSearchController.h"
#include "../artworkScreen/include/ArtworkScreen.h"
#include "../sitesScreen/ConsolesScreen.h"
#include "../sitesScreen/SitesScreen.h"
#include "../../scraper/Sites.h"
#include "../../scraper/X1337/include/X1337Scraper.h"
#include "../../catalog/SiteCrawl.h"
#include "../consolePolicies/ConsoleFolderMap.h"
#include "../../net/SiteCheck.h"
#include "../settingsScreen/include/ArchiveLoginScreen.h"
#include "../settingsScreen/include/RetroLoginScreen.h"
#include "../settingsScreen/include/VimmSessionScreen.h"
#include "../settingsScreen/include/RomFoldersScreen.h"
#include "../../ui/Layout.h"
#include "../../ui/LayoutMath.h"
#include "../../ui/Prefs.h"
#include "../../ui/Effects.h"
#include "../../ui/Glyphs.h"
#include "../../ui/KitGallery.h"
#include "../../ui/KitGrid.h"
#include "../../ui/Components.h"
#include "../../ui/Type.h"
#include <fstream>
#include <thread>
#include <ctime>
#include <sstream>
#include "../downloadsScreen/DownloadsOverlay.h"
#include <regex>
#include <json-c/json.h>
#include <algorithm>
#include <set>
#include "../../art/ArtPacks.h"
#include "../../art/MediaStore.h"
#include "../../art/SteamMedia.h"
#include "../../stores/StoreLibrary.h"
#include "../../stores/StoreCatalog.h"
#include "../../scraper/Stores/include/StoreScraper.h"

// All Sites' "has screenshots or a trailer": the art's media indexes (one per console, cached a
// week). Missing ones are fetched first, for a few seconds at most (one still loading counts as
// none this time). Steam's consoles have no index: never featured. Runs on a worker thread.
static Catalog::HasMedia AllSitesHasMedia(const std::string& consoleKey) {
    std::set<std::string> keys;
    if (!consoleKey.empty()) keys.insert(Art::PackKeyFor(consoleKey));
    else for (const auto& c : Catalog::BrowseConsoles()) keys.insert(Art::PackKeyFor(c.key));
    auto loading = [](const std::string& k) {
        bool pending = false;
        Art::AppMedia().Find(k, "", &pending);   // starts the download when there's no index yet
        return pending;
    };
    std::vector<std::string> waiting;
    for (const auto& k : keys)
        if (!k.empty() && !Art::UsesSteam(k) && loading(k)) waiting.push_back(k);
    const Uint32 until = SDL_GetTicks() + 8000;
    while (!waiting.empty() && SDL_GetTicks() < until) {
        SDL_Delay(100);
        waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const std::string& k) { return !loading(k); }), waiting.end());
    }
    return [](const std::string& key, const std::string& title) {
        const std::string k = Art::PackKeyFor(key);
        if (k.empty() || Art::UsesSteam(k)) return false;
        const auto m = Art::AppMedia().Find(k, title, nullptr);
        return m && (!m->titleUrl.empty() || !m->snapUrl.empty() || !m->trailer.empty());
    };
}

// The sites and consoles used lately, newest first:
// {"sites": ["Vimm", "Hexrom", ...], "consoles": ["Vimm|GBA", ...]}. Missing or broken: none.
static std::vector<std::string> LoadRecentSites(const std::string& path, const char* key) {
    std::vector<std::string> ids;
    json_object* root = json_object_from_file(path.c_str());
    if (!root) return ids;
    json_object* list = nullptr;
    if (json_object_is_type(root, json_type_object) && json_object_object_get_ex(root, key, &list) &&
        json_object_is_type(list, json_type_array))
        for (size_t i = 0; i < json_object_array_length(list); ++i) {
            json_object* v = json_object_array_get_idx(list, i);
            if (json_object_is_type(v, json_type_string)) ids.push_back(json_object_get_string(v));
        }
    json_object_put(root);
    return ids;
}

// Written beside the file and renamed, so a failed write never leaves it half-written.
static void SaveRecentSites(const std::string& path, const std::vector<std::string>& sites,
                            const std::vector<std::string>& consoles) {
    json_object* root = json_object_new_object();
    for (auto [key, ids] : {std::pair<const char*, const std::vector<std::string>*>{"sites", &sites}, {"consoles", &consoles}}) {
        json_object* list = json_object_new_array();
        for (const auto& id : *ids) json_object_array_add(list, json_object_new_string(id.c_str()));
        json_object_object_add(root, key, list);
    }
    const std::string tmp = path + ".tmp";
    bool ok = json_object_to_file_ext(tmp.c_str(), root, JSON_C_TO_STRING_PRETTY) == 0;
    json_object_put(root);
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
}

// ===================== Internal helper structs & constants ===================== //
struct DetailsWithTexture { GameDetails details; SDL_Texture* texture; std::string gameUrl, listCoverUrl, listTitle; };
enum EventCode { 
    EVENT_CONSOLES_LOADED = 1, 
    EVENT_GAMES_LOADED = 2, 
    EVENT_GAME_DETAILS_LOADED = 3, 
    EVENT_HOME_ADDED = 4,
    EVENT_PATCH_NOTES_LOADED = 99 };
struct HomeAdded { std::string site; std::vector<ListItem> games; };
// =============================================================================== //

MenuApplication::MenuApplication() {}
MenuApplication::~MenuApplication() { cleanup(); }

// ===================== Initializing app window ===================== //
bool MenuApplication::initialize() {
#if defined(PLUNDER_PLATFORM_LINUX)
    // The built-in browser (checks, trailers) lives inside the window through X11: under Wayland
    // that's XWayland. Without an X display (or SDL_VIDEODRIVER set) SDL picks as usual and the
    // browser stays off.
    // (The SDL_VIDEODRIVER variable, not the hint: SDL before 2.0.22, as on Ubuntu 22.04, has no hint.)
    const bool triedX11 = !SDL_getenv("SDL_VIDEODRIVER") && SDL_getenv("DISPLAY");
    if (triedX11) setenv("SDL_VIDEODRIVER", "x11", 1);
    // The pad still reaches Plunder while a page has the keyboard focus.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (triedX11 && SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) unsetenv("SDL_VIDEODRIVER");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0 || TTF_Init() == -1 || IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG) == 0) {
        std::cerr << "Initialization Error" << std::endl;
        return false;
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) != 0) {
        std::cerr << "SDL_mixer init failed: " << Mix_GetError() << std::endl;
    } 
    // Smooth (linear) scaling for cover art and icons.
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    // Rotation: no SDL_HINT_ORIENTATIONS (that pinned landscape). The manifest allows every
    // orientation (fullUser); the Rotation preference narrows it (Platform::SetRotation, applied
    // in updateLayoutSize once the preferences are loaded).
#if defined(PLUNDER_PLATFORM_WINDOWS)
    // Direct3D 11: Direct3D 9 (SDL's first choice) empties texture targets when the window
    // resizes, and the covers' rounded, shaded and blurred copies are texture targets.
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");
#endif
    // Window size: the device's screen (fullscreen), or on a PC 80% of the screen
    // (ui::DesktopWindowSize). PLUNDER_WINDOW=WxH tries other screen shapes on a desktop.
    int winW = 1280, winH = 720;
    if (Platform::IsDesktopWindow()) {
        SDL_Rect usable{0, 0, 0, 0};
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0) ui::DesktopWindowSize(usable.w, usable.h, winW, winH);
    }
    if (const char* env = SDL_getenv("PLUNDER_WINDOW")) {
        int w = 0, h = 0;
        if (std::sscanf(env, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) { winW = w; winH = h; }
    }
    fixtures_ = SDL_getenv("PLUNDER_FIXTURES") != nullptr;
    if (const char* shot = SDL_getenv("PLUNDER_SCREENSHOT")) {
        screenshotPath_ = shot;
        if (const char* n = SDL_getenv("PLUNDER_SCREENSHOT_FRAMES")) screenshotFrames_ = std::max(1, std::atoi(n));
    }
    window = SDL_CreateWindow("Plunder", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, winW, winH, Platform::WindowFlags());
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (window) Platform::AttachWindow(window);   // Linux: the built-in browser
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // 1337x's pages: through the check the user passes in a browser (SiteCheck).
    X1337Scraper::SetFetcher([](const std::string& url) {
        return SiteCheck::App().Fetch(url, "https://1337x.to/", "Checking 1337x \u2014 this usually passes by itself");
    });
    // Its lists have no pictures: PC and the newer consoles get the Steam store's cover (cached a
    // week); the older ones get the installed cover packs' (the list applies those itself).
    X1337Scraper::SetCoverFinder([](const std::string& console, const std::string& label) -> std::string {
        std::string folder = Catalog::ConsoleKeyFor(console);
        if (folder.empty()) folder = getFolderForScrapedConsole(console);
        std::string compact;   // "Xbox 360" -> "XBOX360", "PS4"
        for (char c : console)
            if (c != ' ') compact += (char)std::toupper((unsigned char)c);
        if (!Art::UsesSteam(folder) && !Art::UsesSteam(Art::PackKeyFor(folder)) && !Art::UsesSteam(compact)) return "";
        const auto m = Art::AppSteamMedia().Find(label);
        return m ? Art::AppSteamMedia().Cover(m->steamAppId) : "";
    });
#endif
#if defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // PLUNDER_CRAWL_1337X=out.tsv: crawl every 1337x games list for the catalog (the check opens
    // here for the user to pass; the catalog's daily crawl can't), write it, then quit.
    if (const char* crawlOut = SDL_getenv("PLUNDER_CRAWL_1337X")) {
        int maxPages = 1000;
        if (const char* n = SDL_getenv("PLUNDER_CRAWL_PAGES")) maxPages = std::max(1, std::atoi(n));
        const char* onlyEnv = SDL_getenv("PLUNDER_CRAWL_ONLY");   // one system ("Windows")
        std::thread([out = std::string(crawlOut), maxPages, only = std::string(onlyEnv ? onlyEnv : "")] {
            std::shared_ptr<SiteScraper> site = Sites::Create(X1337Scraper::kId);
            if (!site) return;
            const std::string body = SiteCrawl::Crawl(*site, X1337Scraper::kId, maxPages, [](const std::string& line) {
                std::fprintf(stderr, "[crawl] %s\n", line.c_str());
            }, only);
            char when[32];
            const std::time_t t = std::time(nullptr);
            std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
            {
                std::ofstream f(out + ".tmp", std::ios::binary);
                f << SiteCrawl::Header(when) << body;
            }
            std::rename((out + ".tmp").c_str(), out.c_str());
            std::fprintf(stderr, "[crawl] wrote %s\n", out.c_str());
            SDL_Event quit{};
            quit.type = SDL_QUIT;
            SDL_PushEvent(&quit);
        }).detach();
    }
#endif
    if (window) Platform::AttachTitleBar(window);   // Windows: the top bar is the title bar
    updateLayoutSize();
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    font = ui::Font(ui::Style::Body);
    if (!window || !renderer) {
        std::cerr << "Resource Creation Error" << std::endl;
        return false;
    }
    if (!font) {
        std::cerr << "Font not found, continuing without text rendering" << std::endl;
    }
    initController(); // Ensure controller is initialized
    updateLayoutSize();   // the tab bar hides while a controller is connected
    menuSystem = new MenuSystem(renderer, font);
    if (!screenshotPath_.empty()) menuSystem->setBeforePresent([this]() { saveScreenshotIfDue(); });
    // Downloads continue in the background on every screen; unfinished ones from
    // last time come back paused.
    mkdir(Platform::AppPath("downloads").c_str(), 0755);
    // Fixtures: the sample queue, never saved (an empty state file).
    downloads_ = std::make_unique<Downloads::Queue>(Downloads::RealHooks(), fixtures_ ? "" : Platform::AppPath("downloads/queue.json"),
                                                   Downloads::DefaultSlots());
    // PLUNDER_START=home-new (first run) and home-recent (nothing downloading) leave fixtures out.
    const char* startEnv = SDL_getenv("PLUNDER_START");
    const std::string start = startEnv ? startEnv : "";
    // "downloads" has a longer queue (every state), "downloads-empty" and "library-empty" none, "library"
    // games installed on several consoles.
    const bool libraryStart = start == "library" || start == "library-remove" || start == "library-removing" || start == "library-pc";
    if (fixtures_ && start != "home-new" && start != "home-recent" && start != "downloads-empty" && start != "library-empty")
        downloads_->loadFixture(Platform::AppPath(start == "downloads" ? "fixtures/ui/queue-downloads.json"
                                                  : libraryStart     ? "fixtures/ui/queue-library.json"
                                                                     : "fixtures/ui/queue.json"),
                                Platform::AppPath("fixtures/ui"));
    else if (!fixtures_) downloads_->load();
    // Recently opened games. Fixtures: the sample list, kept in memory only (never saved over the real one).
    if (!fixtures_) recent_.load(Platform::AppPath("recent.json"));
    else if (start != "home-new") recent_.load(Platform::AppPath("fixtures/ui/recent.json"), Platform::AppPath("fixtures/ui"));
    if (!fixtures_) {
        recentSites_ = LoadRecentSites(Platform::AppPath("recent_sites.json"), "sites");
        recentConsoles_ = LoadRecentSites(Platform::AppPath("recent_sites.json"), "consoles");
    }
    if (fixtures_) loadFixtureGames();
    Downloads::SetApp(downloads_.get());
    downloadsNotifier_ = std::thread(&MenuApplication::notifyDownloads, this);
    buildSiteRegistry();
    setupScreens();
    
    if (!fixtures_) {   // fixtures run offline
        // Start background update check
        UpdateChecker::checkForUpdatesAsync();
        // Load the saved game catalog and refresh it from GitHub in the background
        Catalog::StartBackgroundRefresh();
    }
    
    running = true;
    return true;
}

// ===================== Site Registry Helpers ===================== //
void MenuApplication::buildSiteRegistry() {
    siteRegistry.clear();
    for (const std::string& id : Sites::Ids()) siteRegistry.push_back({id, Sites::Create(id)});
}

std::shared_ptr<SiteScraper> MenuApplication::currentScraper() const {
    if (currentSiteIndex < 0 || currentSiteIndex >= (int)siteRegistry.size()) return nullptr;
    return siteRegistry[currentSiteIndex].scraper;
}

int MenuApplication::findSiteIndexById(const std::string& id) const {
    for (size_t i = 0; i < siteRegistry.size(); ++i) if (siteRegistry[i].id == id) return (int)i;
    return -1;
}

void MenuApplication::run() {
    SDL_Event e;
    Uint32 lastFrame = SDL_GetTicks();
    ui::EffectsFrameMonitor().skipNext(60);   // startup: texture uploads, font loads
    bool needsRedraw = true;
    while (running && menuSystem->isRunning()) {
        while (SDL_PollEvent(&e)) {
            if (Platform::WebTakesEvent(e)) continue;   // a page open over the app (Linux) took it
            processEvent(e);
        }
        Platform::PumpWeb();
        SiteCheck::App().Pump();   // a scraper waiting for a site's check: open it, hand back its result
        if (Platform::TakeOpenDownloadsRequest()) { menuSystem->openDownloads(); needsRedraw = true; }   // notification tapped
        if (Platform::TakeGuideRequest()) { menuSystem->toggleMenu(); needsRedraw = true; }   // Android: the Guide / Home button
        updateCurrentScreenAnimations(needsRedraw);
        stepFling(needsRedraw);
    Uint32 now = SDL_GetTicks();
    const Uint32 frameDelay = 16; // fixed ~60 FPS
    if (needsRedraw || now - lastFrame >= frameDelay) {
            menuSystem->render();   // draws and presents the frame
            ui::EffectsFrameMonitor().add(menuSystem->lastDrawMs());   // draw time only, so vsync can't trip it
            lastFrame = now;
            needsRedraw = false;
        }
        SDL_Delay(1);
    }
}

// One frame of a flick's slide: scroll by the speed, then slow down (friction).
void MenuApplication::stepFling(bool& needsRedraw) {
    if (flingV_ == 0.0f) return;
    const Uint32 now = SDL_GetTicks();
    const float dt = std::min(0.05f, (now - flingLast_) / 1000.0f);
    if (dt <= 0.0f) return;
    flingLast_ = now;
    auto screen = menuSystem->getCurrentScreen();
    if (!screen || screen.get() != flingScreen_) { flingV_ = 0.0f; return; }
    flingCarry_ += flingV_ * dt;
    const int dy = (int)flingCarry_;
    flingCarry_ -= (float)dy;
    if (dy != 0 && !screen->scrollBy(dy)) { flingV_ = 0.0f; return; }
    flingV_ *= std::exp(-3.5f * dt);   // about 0.3 s to lose most of the speed
    if (std::fabs(flingV_) < 30.0f) flingV_ = 0.0f;
    needsRedraw = true;
}

bool MenuApplication::staleLoad(const SDL_Event& e) const {
    return menuSystem->navStale((unsigned)(uintptr_t)e.user.data2);
}

void MenuApplication::notifyDownloads() {
    bool wasActive = false;
    Downloads::Notice last;
    last.active = -1;
    while (!stopNotifier_) {
        Downloads::Notice n = Downloads::NoticeFor(downloads_->snapshot(), wasActive);
        if (n.active != last.active || n.percent != last.percent || n.text != last.text) {
            if (n.active > 0 || wasActive) Platform::DownloadsChanged(n.active, n.percent, n.text);
            last = n;
        }
        wasActive = n.active > 0;
        for (int i = 0; i < 20 && !stopNotifier_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

// ===================== Event Processing ===================== //
void MenuApplication::processEvent(const SDL_Event& e) {
    if (e.type == SDL_QUIT) { running = false; return; }
    if (e.type == SDL_USEREVENT) {
        switch (e.user.code) {
            // A load that began before the menu cleared the stack (data2 = its navigation generation) is dropped.
            case EVENT_CONSOLES_LOADED: if (staleLoad(e)) { delete static_cast<std::vector<ListItem>*>(e.user.data1); return; } handleConsolesLoaded(static_cast<std::vector<ListItem>*>(e.user.data1)); return;
            case EVENT_GAMES_LOADED: if (staleLoad(e)) { delete static_cast<GameListData*>(e.user.data1); return; } handleGamesLoaded(static_cast<GameListData*>(e.user.data1)); return;
            case EVENT_GAME_DETAILS_LOADED: if (staleLoad(e)) { delete static_cast<DetailsWithTexture*>(e.user.data1); return; } handleGameDetailsLoaded(static_cast<DetailsWithTexture*>(e.user.data1)); return;
            case EVENT_HOME_ADDED: {
                // Dropped when the stack was cleared since, or Home isn't on screen (it asks again when it is).
                auto* added = static_cast<HomeAdded*>(e.user.data1);
                if (home_) {
                    if (staleLoad(e) || !menuSystem->atHome()) home_->recentlyAddedDropped();
                    else home_->setRecentlyAdded(added->site, std::move(added->games));
                }
                delete added;
                return;
            }
            case EVENT_PATCH_NOTES_LOADED: handlePatchNotesLoaded(static_cast<std::vector<std::string>*>(e.user.data1)); return;
            default: break;
        }
    }
    // The card's trailer never plays in the background.
    if (e.type == SDL_APP_WILLENTERBACKGROUND || e.type == SDL_APP_DIDENTERBACKGROUND) InlineTrailer::SetBackgrounded(true);
    else if (e.type == SDL_APP_DIDENTERFOREGROUND) InlineTrailer::SetBackgrounded(false);
    if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED)) {
        InlineTrailer::Hide();   // rotation / resize: the card moves, the view would sit in the old place
        updateLayoutSize();
        return;
    }
    if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) { handleControllerHotplug(e); updateLayoutSize(); return; }
#if defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // F11: fullscreen on / off (a desktop window).
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F11 && !e.key.repeat && window) {
        const bool full = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
        SDL_SetWindowFullscreen(window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        return;
    }
    // Zoom, like a browser: Ctrl + / Ctrl - / Ctrl 0, and Ctrl with the mouse wheel.
    if (Platform::IsDesktopWindow()) {
        int zoomDelta = 0;
        bool zoomReset = false;
        if (e.type == SDL_KEYDOWN && (e.key.keysym.mod & KMOD_CTRL)) {
            switch (e.key.keysym.sym) {
                case SDLK_EQUALS: case SDLK_PLUS: case SDLK_KP_PLUS: zoomDelta = 1; break;
                case SDLK_MINUS: case SDLK_KP_MINUS: zoomDelta = -1; break;
                case SDLK_0: case SDLK_KP_0: zoomReset = true; break;
                default: break;
            }
        } else if (e.type == SDL_MOUSEWHEEL && (SDL_GetModState() & KMOD_CTRL) && e.wheel.y != 0) {
            zoomDelta = (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y) > 0 ? 1 : -1;
        }
        if (zoomDelta || zoomReset) {
            ui::Prefs& prefs = ui::Prefs::Instance();
            const int to = zoomReset ? 100 : ui::ZoomStep(prefs.zoom(), zoomDelta);
            if (to != prefs.zoom()) {
                prefs.setZoom(to);
                prefs.Save(Platform::AppPath("config.json"));
                InlineTrailer::Hide();   // the card moves
                updateLayoutSize();
            }
            return;
        }
    }
#endif
    // Touch mode (no selection highlight) while a finger / mouse is used.
    switch (e.type) {
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEWHEEL: case SDL_FINGERDOWN:
            UiUtils::SetTouchMode(true); break;
        case SDL_MOUSEMOTION:
            // A PC: moving the mouse hands over to it (things light up under the pointer, the
            // keyboard's focus hides). Not a finger's emulated mouse, not a nudge of the desk.
            if (ui::Layout().desktop && e.motion.which != SDL_TOUCH_MOUSEID && std::abs(e.motion.xrel) + std::abs(e.motion.yrel) >= 4)
                UiUtils::SetTouchMode(true);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
            if (e.cbutton.which >= 0) {   // which < 0: sent by the app itself
                UiUtils::SetTouchMode(false);
                updatePadStyle(SDL_GameControllerFromInstanceID(e.cbutton.which));
            }
            break;
        case SDL_KEYDOWN:
            if (e.key.keysym.sym != SDLK_AC_BACK) UiUtils::SetTouchMode(false);   // Android's Back gesture isn't a button
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (e.caxis.value > 12000 || e.caxis.value < -12000) {
                UiUtils::SetTouchMode(false);
                updatePadStyle(SDL_GameControllerFromInstanceID(e.caxis.which));
            }
            break;
        default: break;
    }
    logInput(e);
    if (handleTouch(e)) return;
    // The Guide button (Xbox / PlayStation / Home) opens and closes the menu.
    if ((e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) && e.cbutton.button == BUTTON_GUIDE) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) menuSystem->toggleMenu();
        return;
    }
    // Esc opens the menu on Home; elsewhere it stays Back (KeyToControllerEvent).
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE && !SDL_IsTextInputActive() && !menuSystem->menuOpen() && menuSystem->atHome()) {
        if (!e.key.repeat) menuSystem->toggleMenu();
        return;
    }
    // The gamepad's Back/Select button (the RP5's Back key) works as B.
    if ((e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) && e.cbutton.button == BUTTON_BACK) {
        SDL_Event b = e;
        b.cbutton.button = BUTTON_B;
        menuSystem->handleInput(b);
        return;
    }
    SDL_Event pad;
    // Keys drive the gamepad actions, except while text is typed with the system keyboard.
    if (!SDL_IsTextInputActive() && KeyToControllerEvent(e, pad)) { menuSystem->handleInput(pad); return; }
    menuSystem->handleInput(e);
}

// PLUNDER_LOG_INPUT=1 (or a file "log-input" in the app folder, for Android where env can't be set):
// every controller, joystick and key event goes to the log (stderr; logcat tag SDL/APP on Android),
// to see which of Guide / Mode / Select a pad sends. Keys that type text are logged without which.
void MenuApplication::logInput(const SDL_Event& e) {
    static const bool on = [] {
        const char* env = SDL_getenv("PLUNDER_LOG_INPUT");
        if (env && *env == '1') return true;
        struct stat st;
        return stat(Platform::AppPath("log-input").c_str(), &st) == 0;
    }();
    if (!on) return;
    switch (e.type) {
        case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: {
            const char* name = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)e.cbutton.button);
            SDL_Log("[input] controller button %d (%s) %s", e.cbutton.button, name ? name : "?", e.type == SDL_CONTROLLERBUTTONDOWN ? "down" : "up");
            break;
        }
        case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
            SDL_Log("[input] joystick button %d %s", e.jbutton.button, e.type == SDL_JOYBUTTONDOWN ? "down" : "up");
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            // Which key only for keys that type nothing (Back, Menu, arrows...), and never while text
            // is typed: a physical keyboard's letters may be a password.
            const SDL_Keycode sym = e.key.keysym.sym;
            const SDL_Scancode sc = e.key.keysym.scancode;
            const bool typesText = (sym >= 0x20 && sym < 0x7F) || (sc >= SDL_SCANCODE_KP_DIVIDE && sc <= SDL_SCANCODE_KP_PERIOD) ||
                                   (sc >= SDL_SCANCODE_KP_00 && sc <= SDL_SCANCODE_KP_HEXADECIMAL);
            const char* updown = e.type == SDL_KEYDOWN ? "down" : "up";
            if (typesText || SDL_IsTextInputActive()) SDL_Log("[input] key %s", updown);
            else SDL_Log("[input] key %s sym=%d scancode=%d %s", SDL_GetKeyName(sym), (int)sym, (int)sc, updown);
            break;
        }
        default: break;
    }
}

// Picks the size class for the screen (Settings override, Android TV, pixel size), sets
// the canvas to fit it, and tells SDL to scale that canvas to the real output.
void MenuApplication::updateLayoutSize() {
    if (!renderer) return;
    int w = 0, h = 0;
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0 || w <= 0 || h <= 0) return;
    static bool prefsLoaded = false;
    if (!prefsLoaded) { ui::Prefs::Instance().Load(Platform::AppPath("config.json")); prefsLoaded = true;
        Platform::SetRotation(ui::RequestedRotation(ui::Prefs::Instance().rotation(), Platform::HasBuiltInGamepad()));
        // Test hook for the screenshot harness: PLUNDER_REDUCE_EFFECTS=1 forces Reduce effects on.
        if (const char* e = std::getenv("PLUNDER_REDUCE_EFFECTS")) if (*e == '1') ui::Prefs::Instance().setReduceEffects(ui::Tristate::On);
    }
    static const bool isTv = Platform::IsTv();
    ui::LayoutInfo info;
    if (Platform::IsDesktopWindow()) {
        // A PC window: the canvas follows the window's pixels at the chosen zoom (no 720-unit screen).
        SDL_DisplayMode dm;
        const int display = window ? SDL_GetWindowDisplayIndex(window) : 0;
        const int displayH = SDL_GetDesktopDisplayMode(display < 0 ? 0 : display, &dm) == 0 ? dm.h : h;
        info = ui::MakeDesktopLayout(w, h, ui::DesktopBaseScale(displayH), ui::Prefs::Instance().zoom(),
                                     ui::TabBarVisible(h > w ? ui::SizeClass::Portrait : ui::SizeClass::Handheld, controller != nullptr));
    } else {
        const ui::SizeClass cls = ui::PickSizeClass(w, h, isTv, ui::Prefs::Instance().sizeOverride(), Platform::PrefersCompact());
        info = ui::MakeLayout(cls, w, h, ui::TabBarVisible(cls, controller != nullptr));
    }
    const ui::LayoutInfo& old = ui::Layout();
    const bool rescaled = old.cls != info.cls || old.canvas.pxPerUnit != info.canvas.pxPerUnit || old.desktop != info.desktop;
    ui::SetLayout(info);
    UiUtils::SetScreenSize(info.canvas.unitsW, info.canvas.unitsH - info.topBarH);   // screens draw below the top bar
    UiUtils::SetUiScale(info.canvas.pxPerUnit);   // text and shapes at the screen's real resolution
    if (rescaled) {
        ui::EffectsFrameMonitor().skipNext(60);   // the frames after a resize re-upload textures
        // Text, shapes and fonts were made at the old scale: drop them (fonts re-open at the new one).
        UiUtils::ResetScaleCaches();
        ui::ForgetAllCopies();
        if (font) {
            font = ui::Font(ui::Style::Body);
            if (menuSystem) menuSystem->setFont(font);
        }
    }
    SDL_RenderSetLogicalSize(renderer, info.canvas.unitsW, info.canvas.unitsH);
    Platform::SetEdgeGestureExclusion(info.canvas.pxPerUnit);
}

void MenuApplication::pressButton(int button) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = (Uint8)button;
    ev.cbutton.state = SDL_PRESSED;
    ev.cbutton.timestamp = SDL_GetTicks();
    menuSystem->handleInput(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONUP;
    ev.cbutton.state = SDL_RELEASED;
    menuSystem->handleInput(ev);
}

// Finger (or mouse): SDL turns touches into mouse events in the UI's 1280x720 coordinates.
//   tap                 -> the tapped item (Screen::handleTap) or footer hint (its button)
//   drag up / down      -> D-pad down / up, one step per 90 px moved (scrolls lists)
//   flick left / right  -> D-pad right / left
bool MenuApplication::handleTouch(const SDL_Event& e) {
    constexpr int kTapSlop = 24, kStepY = 90, kSwipeX = 70;
    switch (e.type) {
        case SDL_MOUSEBUTTONDOWN: {
            if (e.button.button != SDL_BUTTON_LEFT) return true;
            flingV_ = 0.0f;   // a finger on the screen stops a sliding list
            // A finger on the scrollbar drags the list to that spot.
            SDL_Rect bar;
            auto screen = menuSystem->getCurrentScreen();
            if (!menuSystem->menuOpen() && Touch::ScrollbarAt(e.button.x, e.button.y, bar) && screen &&
                screen->scrollToFraction((float)(e.button.y - bar.y) / std::max(1, bar.h))) {
                touchBar_ = true;
                touchBarRect_ = bar;
                return true;
            }
        }
            touchDown_ = true;
            touchDragged_ = false;
            touchStartX_ = touchLastX_ = e.button.x;
            touchStartY_ = touchStepY_ = touchLastY_ = e.button.y;
            touchVy_ = 0.0f;
            touchScrolledPx_ = false;
            touchStartTime_ = touchLastTime_ = SDL_GetTicks();
            touchHorizontal_ = false;
            touchVx_ = 0.0f;
            touchEdge_ = ui::InEdgeZone(e.button.x);   // started at the left edge: may open the menu
            // The screen's own coordinates: it is drawn below the top bar (none on the bar itself).
            if (!menuSystem->menuOpen() && e.button.y >= ui::Layout().topBarH)
                if (auto screen = menuSystem->getCurrentScreen()) screen->touchDown(e.button.x, e.button.y - ui::Layout().topBarH);
            return true;
        case SDL_MOUSEMOTION:
            if (touchBar_) {
                if (auto screen = menuSystem->getCurrentScreen())
                    screen->scrollToFraction((float)(e.motion.y - touchBarRect_.y) / std::max(1, touchBarRect_.h));
                return true;
            }
            if (!touchDown_) return true;
            if (std::abs(e.motion.x - touchStartX_) > kTapSlop || std::abs(e.motion.y - touchStartY_) > kTapSlop) touchDragged_ = true;
            if (menuSystem->menuOpen()) return true;   // the menu only takes taps (a drag is not one: touchDragged_ is set above)
            if (touchEdge_ && ui::IsEdgeSwipe(touchStartX_, e.motion.x)) {   // swipe in from the left edge
                menuSystem->toggleMenu();
                touchDown_ = touchEdge_ = false;
                return true;
            }
            {
                // Finger speed (smoothed), for flicks.
                Uint32 now = SDL_GetTicks();
                float dt = std::max(1u, now - touchLastTime_) / 1000.0f;
                touchVx_ = 0.6f * touchVx_ + 0.4f * ((e.motion.x - touchLastX_) / dt);
                touchVy_ = 0.6f * touchVy_ + 0.4f * ((e.motion.y - touchLastY_) / dt);
                touchLastY_ = e.motion.y;
                touchLastTime_ = now;
            }
            // Sideways drags move screens that follow the finger (carousels).
            if (touchDragged_ && !touchEdge_ && (touchHorizontal_ || std::abs(e.motion.x - touchStartX_) > std::abs(e.motion.y - touchStartY_))) {
                auto screen = menuSystem->getCurrentScreen();
                if (screen && screen->dragX(e.motion.x - touchLastX_)) touchHorizontal_ = true;
            }
            touchLastX_ = e.motion.x;
            if (touchHorizontal_) return true;
            // Vertical drags scroll as the finger moves (only when mostly vertical):
            // screens that scroll by pixels follow the finger, others get D-pad steps.
            if (touchDragged_ && std::abs(e.motion.y - touchStartY_) > std::abs(e.motion.x - touchStartX_)) {
                auto screen = menuSystem->getCurrentScreen();
                if (screen && screen->scrollBy(e.motion.y - touchStepY_)) {
                    touchStepY_ = e.motion.y;
                    touchScrolledPx_ = true;
                } else {
                    while (e.motion.y - touchStepY_ <= -kStepY) { pressButton(BUTTON_DPAD_DOWN); touchStepY_ -= kStepY; }
                    while (e.motion.y - touchStepY_ >= kStepY) { pressButton(BUTTON_DPAD_UP); touchStepY_ += kStepY; }
                }
            }
            return true;
        case SDL_MOUSEBUTTONUP: {
            if (touchBar_ && e.button.button == SDL_BUTTON_LEFT) { touchBar_ = false; return true; }
            if (e.button.button != SDL_BUTTON_LEFT || !touchDown_) return true;
            touchDown_ = false;
            const int dx = e.button.x - touchStartX_, dy = e.button.y - touchStartY_;
            if (touchHorizontal_) {
                // Finger lifted long after it stopped moving: no flick.
                if (SDL_GetTicks() - touchLastTime_ > 80) touchVx_ = 0.0f;
                if (auto screen = menuSystem->getCurrentScreen()) screen->dragXEnd(touchVx_);
                touchHorizontal_ = false;
                return true;
            }
            if (touchScrolledPx_) {
                // Let go while moving: the list keeps sliding (stepFling). Lifted after stopping: no slide.
                if (SDL_GetTicks() - touchLastTime_ <= 80 && std::fabs(touchVy_) > 250.0f) {
                    flingV_ = std::max(-7000.0f, std::min(touchVy_, 7000.0f));
                    flingCarry_ = 0.0f;
                    flingLast_ = SDL_GetTicks();
                    auto screen = menuSystem->getCurrentScreen();
                    flingScreen_ = screen.get();
                }
                return true;
            }
            if (!touchDragged_ && SDL_GetTicks() - touchStartTime_ < 800) {
                Touch::Hit hit = Touch::HitTest(e.button.x, e.button.y);
                if (hit.kind == Touch::Hit::Button) pressButton(hit.value);
                else if (hit.kind == Touch::Hit::Item) {
                    menuSystem->handleTap(hit.value);
                }
            } else if (std::abs(dx) > kSwipeX && std::abs(dx) > std::abs(dy)) {
                int steps = std::max(1, std::abs(dx) / 260);   // long swipes move further
                for (int i = 0; i < steps; ++i) pressButton(dx < 0 ? BUTTON_DPAD_RIGHT : BUTTON_DPAD_LEFT);
            }
            return true;
        }
        case SDL_MOUSEWHEEL: {
            auto screen = menuSystem->getCurrentScreen();
            if (menuSystem->menuOpen() || !screen || !screen->scrollBy(e.wheel.y * 80)) pressButton(e.wheel.y > 0 ? BUTTON_DPAD_UP : BUTTON_DPAD_DOWN);
            return true;
        }
        default:
            return false;
    }
}

void MenuApplication::handleConsolesLoaded(std::vector<ListItem>* consolesPtr) {
    if (!consolesPtr) return;
    auto scraper = currentScraper();
    const bool fromCatalog = currentSite == kAllSites || (scraper && scraper->browseFromCatalog() && !Catalog::Consoles(currentSite).empty());
    // The consoles opened last come first (newest first); the rest keep the site's order.
    std::vector<std::string> keys;
    for (const auto& c : *consolesPtr) keys.push_back(SitesModel::ConsoleRecentKey(currentSite, c.label));
    std::vector<ListItem> ordered;
    const size_t pinned = !consolesPtr->empty() && consolesPtr->front().downloadUrl == "all:" ? 1 : 0;   // All games stays on top
    for (size_t i : SitesModel::OrderByRecent(keys, recentConsoles_, pinned)) ordered.push_back((*consolesPtr)[i]);
    auto screen = std::make_shared<ConsolesScreen>(currentSite, std::move(ordered), fromCatalog ? Catalog::AgeText() : "",
                                                   [this](const ListItem& item) { openConsole(item); });
    menuSystem->popScreen();
    menuSystem->pushScreen(screen);
    delete consolesPtr;
}

// A on a console: its games (the folder the downloads go to comes from the console's name).
void MenuApplication::openConsole(const ListItem& item) {
    const std::string mappedFolder = getFolderForScrapedConsole(item.label);
    if (!mappedFolder.empty()) printf("[ConsoleMap] Selected '%s' maps to '%s'\n", item.label.c_str(), mappedFolder.c_str());
    else printf("[ConsoleMap] Selected '%s' has NO mapping\n", item.label.c_str());
    currentConsoleName = item.label;   // member variable for persistence
    recordConsole(item.label);
    menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading games..."));
    fetchGamesAsync(item.downloadUrl, 1, false);
}

void MenuApplication::handleGamesLoaded(GameListData* gameData) {
    if (!gameData) return;
    auto currentScreen = menuSystem->getCurrentScreen();
    auto listScreen = std::dynamic_pointer_cast<ListScreen>(currentScreen);
    if (listScreen && gameData->pagination.currentPage > 1) {
        listScreen->setLoadingMore(false);
        if (!listScreen->showsFilterResults()) listScreen->appendItems(gameData->games, gameData->pagination);
        delete gameData;
        return;
    }
    auto onPageChange = [this, gameData](int page) {
        auto currentScreen2 = menuSystem->getCurrentScreen();
        auto listScreen2 = std::dynamic_pointer_cast<ListScreen>(currentScreen2);
        if (listScreen2 && page > 1) {
            listScreen2->setLoadingMore(true);
            std::string currentBaseUrl = listScreen2->getCurrentPaginationBaseUrl();
            fetchGamesAsync(currentBaseUrl, page, false);
        } else {
            std::string baseUrl = gameData->baseUrl;
            menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading page " + std::to_string(page)));
            fetchGamesAsync(baseUrl, page, true);
        }
    };
    auto newListScreen = std::make_shared<ListScreen>(
        gameData->title,
        currentSite,
        gameData->games,
        renderer,
        [](const ListItem&) {},
        onPageChange,
        gameData->pagination
    );
    newListScreen->setArtConsole(Catalog::ConsoleKeyFor(gameData->consoleName));   // installed cover pack, if any
    if (gameData->baseUrl.rfind("all:", 0) == 0) {
        // All Sites: a game opens on its own site, like a search result (the page then picks the best one).
        std::weak_ptr<ListScreen> weak = newListScreen;
        newListScreen->onItemSelected2 = [this, weak](const ListItem& game, int index) {
            int siteIdx = findSiteIndexById(game.site);
            if (siteIdx < 0) return;
            currentSiteIndex = siteIdx;
            currentSite = game.site;
            currentConsoleName = game.console;
            auto screen = weak.lock();
            SDL_Texture* cover = screen && index >= 0 ? screen->getTextureAt(index) : nullptr;
            menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading game details..."));
            fetchGameDetailsAsync(game, cover, game.console);
        };
        newListScreen->setTallGridMode(true);
        newListScreen->enableGameSearch(gameData->baseUrl.substr(4));
        newListScreen->setSourceNote(Catalog::AgeText());
        menuSystem->popScreen();
        menuSystem->pushScreen(newListScreen);
        delete gameData;
        return;
    }
    newListScreen->onItemSelected2 = [this, newListScreen](const ListItem& game, int index) {
        auto scraper = currentScraper();
        if (scraper && scraper->opensList(game.downloadUrl)) {   // a ROM pack (or a zip in one): list its files
            menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading files..."));
            fetchGamesAsync(game.downloadUrl, 1, false, game.label);
            return;
        }
        SDL_Texture* iconTexture = index >= 0 ? newListScreen->getTextureAt(index) : nullptr;
        menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading game details..."));
        fetchGameDetailsAsync(game, iconTexture, currentConsoleName);
    };
    newListScreen->setTallGridMode(true);
    if (gameData->fromCatalog) newListScreen->setSourceNote(Catalog::AgeText());
    menuSystem->popScreen();
    menuSystem->pushScreen(newListScreen);
    delete gameData;
}

void MenuApplication::handleGameDetailsLoaded(DetailsWithTexture* detailsWithTex) {
    if (!detailsWithTex) return;
    menuSystem->popScreen();
    auto screen = std::make_shared<GameDetailsScreen>(detailsWithTex->details, detailsWithTex->texture);
    screen->setPlaceholderLogo(Sites::LogoPath(currentSite));
    screen->setSource(currentSite, detailsWithTex->gameUrl, detailsWithTex->listCoverUrl);
    screen->setListTitle(detailsWithTex->listTitle);
    // The art the page finds becomes Home's banner for this game (behind its cover).
    screen->setOnBannerArt([this, gameUrl = detailsWithTex->gameUrl](const std::string& art) {
        if (recent_.setHero(gameUrl, art) && !fixtures_) recent_.save(Platform::AppPath("recent.json"));
    });
    menuSystem->pushScreen(screen);
    // Home's "Continue browsing" (and its hero): the games opened lately.
    const GameDetails& d = detailsWithTex->details;
    ui::RecentGame g;
    g.gameUrl = detailsWithTex->gameUrl;
    g.title = !detailsWithTex->listTitle.empty() ? detailsWithTex->listTitle : d.title;
    g.site = currentSite;
    g.coverUrl = !detailsWithTex->listCoverUrl.empty() ? detailsWithTex->listCoverUrl : d.iconUrl;
    g.consoleName = d.consoleName;
    g.openedAt = (long long)std::time(nullptr);
    recordRecent(g);
    delete detailsWithTex;
}

void MenuApplication::recordRecent(const ui::RecentGame& game) {
    recent_.add(game);
    if (!fixtures_) recent_.save(Platform::AppPath("recent.json"));
    recordSite(game.site);
}

void MenuApplication::recordSite(const std::string& siteId) {
    if (siteId.empty() || (!recentSites_.empty() && recentSites_.front() == siteId)) return;
    recentSites_ = SitesModel::UseSite(std::move(recentSites_), siteId);
    saveRecentSites();
}

void MenuApplication::recordConsole(const std::string& label) {
    const std::string key = SitesModel::ConsoleRecentKey(currentSite, label);
    if (!recentConsoles_.empty() && recentConsoles_.front() == key) return;
    recentConsoles_ = SitesModel::UseSite(std::move(recentConsoles_), key, 200);
    saveRecentSites();
}

void MenuApplication::saveRecentSites() const {
    if (!fixtures_) SaveRecentSites(Platform::AppPath("recent_sites.json"), recentSites_, recentConsoles_);
}

void MenuApplication::openGameFromHome(const ListItem& game, SDL_Texture* cover) {
    if (fixtures_ && !Sites::IsStore(game.site)) { openFixtureGame(game.downloadUrl, cover); return; }   // store games: their page offline
    const int siteIdx = findSiteIndexById(game.site);
    if (siteIdx < 0) {
        std::cerr << "[Home] can't open \"" << game.label << "\": no site \"" << game.site << "\"" << std::endl;
        return;
    }
    currentSiteIndex = siteIdx;              // details and downloads use this site's scraper
    currentSite = game.site;
    currentConsoleName = game.console;       // and this console's ROM folder
    auto scraper = currentScraper();
    if (scraper && scraper->opensList(game.downloadUrl)) {   // a ROM pack: its files
        menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading files..."));
        fetchGamesAsync(game.downloadUrl, 1, false, game.label);
        return;
    }
    menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading game details..."));
    fetchGameDetailsAsync(game, cover, game.console);
}

void MenuApplication::fetchRecentlyAddedAsync(const std::string& site, const std::string& consoleName) {
    if (fixtures_) {   // offline: the sample games
        if (home_) home_->setRecentlyAdded(site, fixtureItems_);
        return;
    }
    const int idx = findSiteIndexById(site);
    auto scraper = idx >= 0 ? siteRegistry[idx].scraper : nullptr;
    if (!scraper) {   // a site that's gone: no row (and no asking again)
        if (home_) home_->setRecentlyAdded(site, {});
        return;
    }
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // 1337x before its check was passed: no row, rather than the check opening at startup.
    if (site == X1337Scraper::kId && !SiteCheck::App().HasSession()) {
        if (home_) home_->setRecentlyAdded(site, {});
        return;
    }
#endif
    const unsigned gen = menuSystem->navGeneration();
    std::thread([scraper, site, consoleName, gen]() {
        auto* out = new HomeAdded{site, {}};
        // The site's consoles (catalog first, as the console list does), then the one the
        // last game was on: same label, else the same ROM folder, else the only one.
        std::vector<ListItem> consoles;
        if (scraper->browseFromCatalog() && !scraper->builtInConsoles()) consoles = Catalog::Consoles(site);
        if (consoles.empty()) consoles = scraper->fetchConsoles();
        const std::string wantName = UiUtils::StripTrailingCount(consoleName);
        const std::string wantFolder = getFolderForScrapedConsole(consoleName);
        const ListItem* pick = nullptr;
        for (const auto& c : consoles)
            if (!pick && UiUtils::StripTrailingCount(c.label) == wantName) pick = &c;
        for (const auto& c : consoles)
            if (!pick && !wantFolder.empty() && getFolderForScrapedConsole(c.label) == wantFolder) pick = &c;
        if (!pick && consoles.size() == 1) pick = &consoles[0];
        if (pick && !pick->downloadUrl.empty()) {
            auto page = scraper->fetchGames(pick->downloadUrl, 1);
            for (auto& g : page.first) {
                if (out->games.size() >= ui::RecentGames::kMax) break;
                g.site = site;
                if (g.console.empty()) g.console = UiUtils::StripTrailingCount(pick->label);
                out->games.push_back(std::move(g));
            }
        }
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_HOME_ADDED; event.user.data1 = out; event.user.data2 = (void*)(uintptr_t)gen;
        SDL_PushEvent(&event);
    }).detach();
}

void MenuApplication::handlePatchNotesLoaded(std::vector<std::string>* linesPtr) {
    auto currentScreen = menuSystem->getCurrentScreen();
    auto patchScreen = std::dynamic_pointer_cast<PatchNotesScreen>(currentScreen);
    if (patchScreen && linesPtr) patchScreen->setNotes(*linesPtr);
    if (linesPtr) delete linesPtr;
}

// ===================== Screen / Animation Update ===================== //
void MenuApplication::updateCurrentScreenAnimations(bool& needsRedraw) {
    auto currentScreen = menuSystem->getCurrentScreen();
    if (!currentScreen) return;
    if (auto listScreen = std::dynamic_pointer_cast<ListScreen>(currentScreen)) {
        listScreen->updateAnalogScroll();
        needsRedraw = true;
    } else if (auto patchScreen = std::dynamic_pointer_cast<PatchNotesScreen>(currentScreen)) {
        patchScreen->update();
        needsRedraw = true;
    } else {
        currentScreen->tick();
        needsRedraw = true;
    }
}

// ===================== Async Fetch Helpers ===================== //
// "All Sites": "All games", then every console, each game counted once.
void MenuApplication::openAllSites() {
    currentSiteIndex = -1;
    currentSite = kAllSites;
    menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading every game"));
    const unsigned gen = menuSystem->navGeneration();
    std::thread([gen]() {   // nothing of the app: it may be gone (Exit) before the catalog answers
        std::vector<ListItem> consoles;
        size_t total = 0;
        for (const auto& c : Catalog::BrowseConsoles()) {
            ListItem it;
            it.label = c.name + " (" + std::to_string(c.games) + ")";
            it.downloadUrl = "all:" + c.key;
            it.consoleKey = c.key;
            consoles.push_back(it);
            total += c.games;
        }
        if (!consoles.empty()) {
            ListItem all;
            all.label = "All games (" + std::to_string(total) + ")";
            all.downloadUrl = "all:";
            consoles.insert(consoles.begin(), all);
        }
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_CONSOLES_LOADED; event.user.data1 = new std::vector<ListItem>(consoles); event.user.data2 = (void*)(uintptr_t)gen;
        SDL_PushEvent(&event);
    }).detach();
}

void MenuApplication::fetchConsolesAsync() {
    const unsigned gen = menuSystem->navGeneration();
    // Everything the worker needs, taken now: the app may be gone (Exit) or on another site by the time it answers.
    const int idx = currentSiteIndex;
    auto scraper = (idx >= 0 && idx < (int)siteRegistry.size()) ? siteRegistry[idx].scraper : nullptr;
    const std::string siteId = (idx >= 0 && idx < (int)siteRegistry.size()) ? siteRegistry[idx].id : "";
    std::thread([scraper, siteId, gen]() {
        // Catalog first (instant); live scraping if the catalog doesn't cover this site.
        std::vector<ListItem> consoles;
        if (scraper && scraper->browseFromCatalog() && !scraper->builtInConsoles()) consoles = Catalog::Consoles(siteId);
        if (consoles.empty() && scraper) consoles = scraper->fetchConsoles();
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_CONSOLES_LOADED; event.user.data1 = new std::vector<ListItem>(consoles); event.user.data2 = (void*)(uintptr_t)gen;
        SDL_PushEvent(&event);
    }).detach();
}


void MenuApplication::fetchGamesAsync(const std::string& baseUrl, int page, bool showLoadingScreen, const std::string& title) {
    const unsigned gen = menuSystem->navGeneration();
    // Everything the worker needs, taken now: the app may be gone (Exit) or on another game
    // (the menu's Home) by the time the site answers, and the UI thread changes these strings.
    auto scraper = currentScraper();
    const std::string siteId = currentSite, consoleName = currentConsoleName;
    auto allBrowse = allBrowse_;
    std::thread([scraper, siteId, consoleName, allBrowse, baseUrl, page, title, gen]() {
        GameListData* gameData = new GameListData();
        std::vector<ListItem> catalogGames;
        if (baseUrl.rfind("all:", 0) == 0) {
            // All Sites: every game once, a page at a time (the whole list would be too big). The
            // games with a cover, recognised and with screenshots or a trailer first, then the rest; A-Z in each.
            std::shared_ptr<const Catalog::BrowseList> list;
            {
                std::lock_guard<std::mutex> lock(allBrowse->m);
                auto& slot = allBrowse->lists[baseUrl];
                if (page == 1 || !slot) slot = Catalog::Browse(baseUrl.substr(4), AllSitesHasMedia(baseUrl.substr(4)));
                list = slot;
            }
            const size_t n = list ? Catalog::BrowseCount(*list) : 0;
            if (list)
                for (const auto& r : Catalog::BrowsePage(*list, (size_t)(page - 1) * kAllPageSize, kAllPageSize))
                    gameData->games.push_back(GlobalResultItem(r));
            gameData->pagination.currentPage = page;
            gameData->pagination.totalPages = std::max<int>(1, (int)((n + kAllPageSize - 1) / kAllPageSize));
            gameData->pagination.baseUrl = baseUrl;
            gameData->fromCatalog = true;
        } else if (page == 1 && scraper && scraper->browseFromCatalog() && Catalog::Games(siteId, baseUrl, catalogGames)) {
            // Whole console from the catalog: every game at once, no paging.
            gameData->games = std::move(catalogGames);
            gameData->pagination.currentPage = 1;
            gameData->pagination.totalPages = 1;
            gameData->pagination.baseUrl = baseUrl;
            gameData->fromCatalog = true;
        } else {
            auto result = scraper ? scraper->fetchGames(baseUrl, page) : std::make_pair(std::vector<ListItem>(), PaginationInfo());
            gameData->games = result.first;
            gameData->pagination = result.second;
        }
        // Console label without its trailing game count, e.g. "GBA ROMs (1963)" -> "GBA ROMs"
        gameData->title = std::regex_replace(title.empty() ? consoleName : title, std::regex(R"(\s*\(\d+\)\s*$)"), "");
        if (gameData->title.empty()) gameData->title = "Games";
        gameData->baseUrl = baseUrl;
        gameData->consoleName = consoleName;   // the console the list was asked for
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_GAMES_LOADED; event.user.data1 = gameData; event.user.data2 = (void*)(uintptr_t)gen;
        SDL_PushEvent(&event);
    }).detach();
}

void MenuApplication::fetchGameDetailsAsync(const ListItem& game, SDL_Texture* iconTexture, const std::string& consoleName) {
    std::cout << "[MenuApplication] fetchGameDetailsAsync called for game: " << game.label << std::endl;
    std::cout << "[MenuApplication] downloadUrl: " << game.downloadUrl << std::endl;
    std::cout << "[MenuApplication] consoleName: " << consoleName << std::endl;
    const unsigned gen = menuSystem->navGeneration();
    auto scraper = currentScraper();   // taken now: the app may be gone (Exit) or on another site when the page answers
    std::thread([scraper, game, iconTexture, consoleName, gen]() {
        std::cout << "[MenuApplication] Current scraper available: " << (scraper != nullptr) << std::endl;
        GameDetails details = scraper ? scraper->fetchGameDetails(game.downloadUrl) : GameDetails{};
        // A page the site didn't show (Vimm's human check): what the list knew.
        if (details.title.empty() && !details.verifyUrl.empty()) details.title = game.label;
        if (details.iconUrl.empty() && !details.verifyUrl.empty()) details.iconUrl = game.imagePath;
        // The ROM folder comes from the list's console, unless the site already
        // resolved it (Internet Archive knows each game's console itself).
        if (details.mappedFolder.empty()) {
            if (!consoleName.empty()) details.consoleName = consoleName;
            details.mappedFolder = getFolderForScrapedConsole(details.consoleName);
        }
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_GAME_DETAILS_LOADED; event.user.data1 = new DetailsWithTexture{details, iconTexture, game.downloadUrl, game.imagePath, game.label}; event.user.data2 = (void*)(uintptr_t)gen;
        SDL_PushEvent(&event);
    }).detach();
}

void MenuApplication::fetchPatchNotesAsync(std::shared_ptr<PatchNotesScreen> patchScreen) {
    std::thread([patchScreen]() {
        std::string notes = ScrapeLatestGitHubReleaseNotes("https://github.com/StefanAngelovski/Plunder/releases/");
        std::vector<std::string> lines; size_t pos = 0, prev = 0;
        while ((pos = notes.find('\n', prev)) != std::string::npos) { lines.push_back(notes.substr(prev, pos - prev)); prev = pos + 1; }
        if (prev < notes.size()) lines.push_back(notes.substr(prev));
        SDL_Event event; SDL_zero(event);
        event.type = SDL_USEREVENT; event.user.code = EVENT_PATCH_NOTES_LOADED; event.user.data1 = new std::vector<std::string>(lines);
        SDL_PushEvent(&event);
    }).detach();
}

// ===================== Misc Helpers ===================== //
void MenuApplication::showNoInternetAndExit() {
    using namespace UiUtils;
    while (!HttpUtils::hasInternet()) {
        Touch::BeginFrame();
        ui::Backdrop(renderer, nullptr);
        constexpr int kTapExit = 1;   // the dialog's Exit button
        ui::Dialog(renderer, "No internet connection", {"Connect to Wi-Fi to browse ROM sites.", "Press any button to exit."}, {"Exit"}, 0,
                   kTapExit);
        SDL_RenderPresent(renderer);
        SDL_Event e; bool exitLoop = false;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { running = false; exitLoop = true; break; }
            const bool tapExit = e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && [&] {
                const Touch::Hit hit = Touch::HitTest(e.button.x, e.button.y);
                return hit.kind == Touch::Hit::Item && hit.value == kTapExit;
            }();
            if (e.type == SDL_KEYDOWN || e.type == SDL_CONTROLLERBUTTONDOWN || tapExit) { running = false; exitLoop = true; break; }
        }
        if (exitLoop) return;
        SDL_Delay(16);
    }
}

void MenuApplication::cleanup() {
    // Stop the downloads first (they keep their partial files and come back paused).
    stopNotifier_ = true;
    if (downloadsNotifier_.joinable()) downloadsNotifier_.join();
    Downloads::SetApp(nullptr);
    downloads_.reset();
    Platform::DownloadsChanged(0, -1, "");
    // The screens free their textures (and audio) as they go: before the renderer and SDL do.
    delete menuSystem;
    menuSystem = nullptr;
    home_.reset();
    UiUtils::ShutdownFonts();
    font = nullptr;
    Platform::AttachWindow(nullptr);   // pages close before their parent window goes
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    IMG_Quit();
    TTF_Quit();
    SDL_Quit();
    Mix_CloseAudio();
}

// Keyboard and touch leave the style alone; a pad switches it to its own.
void MenuApplication::updatePadStyle(SDL_GameController* pad, bool devicesChanged) {
    if (devicesChanged || !builtInPadKnown_) {
        builtInPad_ = Platform::HasBuiltInGamepad();
        builtInPadKnown_ = true;
        styledPad_ = nullptr;   // a new controller may have the old one's address
    }
    if (!pad || pad == styledPad_) return;
    styledPad_ = pad;
    ui::SetPadStyle(ui::PadStyleFor(SDL_GameControllerGetType(pad), builtInPad_));
}

void MenuApplication::initController() {
    controller = nullptr;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            controller = SDL_GameControllerOpen(i);
            if (controller) break;
        }
    }
    updatePadStyle(controller, true);
    UiUtils::SetPadConnected(controller != nullptr);
#if defined(PLUNDER_PLATFORM_ANDROID)
    // A phone without a controller: show touch buttons, not controller hints.
    if (!controller) UiUtils::SetTouchMode(true);
#endif
}

// A controller plugged in or paired (Bluetooth) after start, or one going away.
void MenuApplication::handleControllerHotplug(const SDL_Event& e) {
    if (e.type == SDL_CONTROLLERDEVICEADDED) {
        if (!controller && SDL_IsGameController(e.cdevice.which)) {
            controller = SDL_GameControllerOpen(e.cdevice.which);
            if (controller) UiUtils::SetTouchMode(false);
        }
        updatePadStyle(controller, true);   // a device came: ask the OS about the built-in pad again
        UiUtils::SetPadConnected(controller != nullptr);
        return;
    }
    if (e.type != SDL_CONTROLLERDEVICEREMOVED) return;
    styledPad_ = nullptr;      // the removed pad's address may come back as another one
    builtInPadKnown_ = false;  // asked again at the next pad event
    if (!controller) return;
    SDL_Joystick* js = SDL_GameControllerGetJoystick(controller);
    if (!js || SDL_JoystickInstanceID(js) != e.cdevice.which) return;
    SDL_GameControllerClose(controller);
    controller = nullptr;
    for (int i = 0; i < SDL_NumJoysticks() && !controller; ++i)
        if (SDL_IsGameController(i)) controller = SDL_GameControllerOpen(i);
    updatePadStyle(controller, true);
    UiUtils::SetPadConnected(controller != nullptr);
#if defined(PLUNDER_PLATFORM_ANDROID)
    if (!controller) UiUtils::SetTouchMode(true);
#endif
}

void MenuApplication::setupScreens() {
    auto loadRomSite = [this](size_t siteIdx) {
        if (siteIdx >= siteRegistry.size()) return;
        currentSiteIndex = (int)siteIdx;
        currentSite = siteRegistry[siteIdx].id;
        recordSite(currentSite);
        showNoInternetAndExit();
        if (!running) return; // user chose to exit
    menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading consoles from " + siteRegistry[siteIdx].id));
        fetchConsolesAsync();
    };
    auto openSites = [this, loadRomSite]() {
        SitesScreen::Info info;
        // The sites used last come first (newest first); the rest keep the registry's order.
        std::vector<std::string> ids;
        for (const auto& sd : siteRegistry) ids.push_back(sd.id);
        const std::vector<size_t> order = SitesModel::OrderByRecent(ids, recentSites_);
        for (size_t idx : order) {
            const auto& sd = siteRegistry[idx];
            // The catalog knows each site's consoles and their game counts (nothing is fetched here).
            std::vector<std::string> labels;
            for (const auto& c : Catalog::Consoles(sd.id)) labels.push_back(c.label);
            const SitesModel::ConsoleTotals totals = SitesModel::TotalsOf(labels);
            info.sites.push_back({sd.id, SitesModel::SiteLine(sd.id, totals.consoles, totals.games), Sites::LogoPath(sd.id)});
        }
        const auto all = Catalog::BrowseConsoles();   // cached by the catalog: one pass per catalog, made when it loads
        info.allConsoles = all.size();
        for (const auto& c : all) info.allGames += c.games;
        menuSystem->pushScreen(std::make_shared<SitesScreen>(
            std::move(info), [this]() { openAllSites(); },
            [loadRomSite, order](size_t i) { if (i < order.size()) loadRomSite(order[i]); }));
    };
    auto openSearch = [this]() {
        // Global search across every site (catalog first, live sites on request).
        auto search = std::make_shared<ListScreen>("Search", "Global", std::vector<ListItem>{}, renderer,
                                                   [](const ListItem&) {}, nullptr, PaginationInfo());
        search->setTallGridMode(true);
        std::weak_ptr<ListScreen> weak = search;
        search->onItemSelected2 = [this, weak](const ListItem& game, int index) {
            int siteIdx = findSiteIndexById(game.site);
            if (siteIdx < 0) return;
            currentSiteIndex = siteIdx;            // details/download use this site's scraper
            currentSite = game.site;
            currentConsoleName = game.console;     // and this console's ROM folder
            auto screen = weak.lock();
            SDL_Texture* cover = screen && index >= 0 ? screen->getTextureAt(index) : nullptr;
            menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading game details..."));
            fetchGameDetailsAsync(game, cover, game.console);
        };
        menuSystem->pushScreen(search);
    };
    auto openPatchNotes = [this]() {
        auto patchScreen = std::make_shared<PatchNotesScreen>();
        menuSystem->pushScreen(patchScreen);
        if (fixtures_) patchScreen->setNotes(fixturePatchNotes());   // offline
        else fetchPatchNotesAsync(patchScreen);
    };
    auto openArtwork = [this]() { menuSystem->pushScreen(std::make_shared<ArtworkScreen>()); };
    auto openLibrary = [this]() {
        LibraryScreen::Actions actions;
        actions.openGame = [this](const Downloads::InstalledGame& g, SDL_Texture* cover) {
            // What Home's recent games carry: the game page loads the rest from the site.
            ListItem item;
            item.label = g.title;
            item.imagePath = g.coverUrl;
            item.downloadUrl = g.gameUrl;
            item.site = g.site;
            item.console = g.consoleName;
            openGameFromHome(item, cover);
        };
        // A store game: its page, from its store's source (Play / Install / Store page).
        actions.openStoreGame = [this](const Stores::StoreGame& g, SDL_Texture* cover) {
            Stores::Remember({g});
            openGameFromHome(StoreListItem(g), cover);
        };
        if (fixtures_) actions.sizeOf = fixtureLibrarySizes();   // the fixture's files don't exist
        // Sample store games instead of the computer's launchers ("library-empty": none).
        if (fixtures_ && SDL_getenv("PLUNDER_START") && std::string(SDL_getenv("PLUNDER_START")) != "library-empty")
            Stores::LoadFixture(Platform::AppPath("fixtures/ui/stores.json"), Platform::AppPath("fixtures/ui"));
        menuSystem->pushScreen(std::make_shared<LibraryScreen>(actions));
    };
    auto openSettings = [this, openArtwork, openPatchNotes]() {
        SettingsScreen::Actions a;
        a.openThemes = [this]() { menuSystem->pushScreen(std::make_shared<ThemesScreen>()); };
        a.openArchive = [this]() { menuSystem->pushScreen(std::make_shared<ArchiveLoginScreen>()); };
        a.openRetro = [this]() { menuSystem->pushScreen(std::make_shared<RetroLoginScreen>()); };
        a.openVimm = [this]() { menuSystem->pushScreen(std::make_shared<VimmSessionScreen>()); };
        a.openRomFolders = [this]() { menuSystem->pushScreen(std::make_shared<RomFoldersScreen>()); };
        a.openArtwork = openArtwork;
        a.openPatchNotes = openPatchNotes;
        a.relayout = [this]() { updateLayoutSize(); };
        if (fixtures_) {
            a.offline = true;                                     // no update check
            a.cacheBytes = []() { return 186LL * 1024 * 1024 + 412LL * 1024; };   // and nothing deleted
        }
        menuSystem->pushScreen(std::make_shared<SettingsScreen>(a));
    };
    // The Guide menu (Guide button, Esc on Home, left-edge swipe): the same destinations.
    using namespace UiUtils;
    // Indices into the list below, which the portrait tab bar also uses (setTabTargets: Home 0, Sites 1,
    // Search 2, Downloads 3, Settings 6): keep them in step when the list changes.
    menuSystem->setMenuTargets({
        {"Home", Icon::Home, nullptr, nullptr},
        {"Rom Sites", Icon::Public, nullptr, openSites},
        {"Search", Icon::Search, nullptr, openSearch},
        {"Downloads", Icon::Download, [this]() { const int n = downloads_->summary().active; return n > 0 ? std::to_string(n) : std::string(); },
         [this]() { menuSystem->openDownloads(); }},
        {"Library", Icon::Gamepad, nullptr, openLibrary},
        {"Artwork", Icon::Photos, nullptr, openArtwork},
        {"Settings", Icon::Settings, nullptr, openSettings},
        {"Exit", Icon::ExitToApp, nullptr, [this]() { running = false; }},
    });
    menuSystem->setTabTargets({{"Home", 0}, {"Sites", 1}, {"Search", 2}, {"Downloads", 3}, {"Settings", 6}});
    // A PC window: the same destinations across the top (Settings and Exit as round buttons on the right).
    // Windows: the top bar's own close button quits, so no Exit button beside Settings.
    menuSystem->setTopTargets({{"Home", 0}, {"Rom Sites", 1}, {"Search", 2}, {"Downloads", 3}, {"Library", 4}, {"Artwork", 5}},
                              Platform::OwnTitleBar() ? std::vector<int>{6} : std::vector<int>{6, 7}, 3);
    menuSystem->setMenuStatus([this]() {
        const Downloads::Summary sm = downloads_->summary();
        if (sm.active <= 0) return std::string();
        return std::to_string(sm.active) + " downloading" + (sm.percent >= 0 ? " \xC2\xB7 " + std::to_string(sm.percent) + "%" : std::string());
    });
    // Home, the start screen (the bottom of the stack: the menu's Home clears back to it).
    HomeScreen::Actions actions;
    actions.openGame = [this](const ListItem& game, SDL_Texture* cover) { openGameFromHome(game, cover); };
    actions.openSites = openSites;
    actions.loadRecentlyAdded = [this](const std::string& site, const std::string& console) { fetchRecentlyAddedAsync(site, console); };
    home_ = std::make_shared<HomeScreen>(&recent_, actions);
    menuSystem->pushScreen(home_);
    // The Downloads screen, from the Guide menu, the downloads pill or a game page (never twice on top).
    menuSystem->setOpenDownloads([this]() {
        if (std::dynamic_pointer_cast<DownloadsScreen>(menuSystem->getCurrentScreen())) return;
        menuSystem->pushScreen(std::make_shared<DownloadsScreen>());
    });
    openStartScreen({{"sites", openSites}, {"settings", openSettings}, {"search", openSearch}, {"patch-notes", openPatchNotes},
                     {"downloads", [this]() { menuSystem->openDownloads(); }}, {"library", openLibrary}});
}

// ===================== Screenshot harness ===================== //
// PLUNDER_START=<screen> opens a screen at start. The one place to add screens that come later.
void MenuApplication::openStartScreen(const std::map<std::string, std::function<void()>>& destinations) {
    const char* env = SDL_getenv("PLUNDER_START");
    std::string start = env ? env : "home";
    if (start == "downloads-empty") start = "downloads";   // the same screen, an empty queue (initialize)
    if (start == "library-empty") start = "library";       // likewise: nothing installed
    // The Library with its Remove confirmation open, or a game's row while it is being removed.
    // Any "library-<states>": LibraryScreen::showForScreenshot (states joined by commas).
    if (start.rfind("library-", 0) == 0) {
        destinations.at("library")();
        if (auto lib = std::dynamic_pointer_cast<LibraryScreen>(menuSystem->getCurrentScreen()))
            lib->showForScreenshot(start.substr(8));
        return;
    }
    if (start == "home" || start == "home-new" || start == "home-recent") return;   // the fixtures differ (initialize)
    if (start == "home-touch") { UiUtils::SetTouchMode(true); return; }              // as after a tap: no focus, Menu button
    // Global search with the sample results of fixtures/ui/search.json: "search" (browsing, the
    // console chips), "search-typing" (the keyboard up), "search-filtered" (a console chosen, the
    // focus on the chips).
    if ((start == "search" || start == "search-typing" || start == "search-filtered") && !fixtureItems_.empty()) {
        destinations.at("search")();
        openFixtureSearch(start);
        return;
    }
    // Its Filters sheet ("search-filters"), with the Console list open ("search-filters-list"), or a
    // long Console list dragged down ("search-filters-scrolled").
    if ((start == "search-filters" || start == "search-filters-list" || start == "search-filters-scrolled") &&
        !fixtureItems_.empty()) {
        destinations.at("search")();
        openFixtureSearch("search");
        if (auto list = std::dynamic_pointer_cast<ListScreen>(menuSystem->getCurrentScreen()))
            list->showFiltersForScreenshot(start.size() > 15 ? start.substr(15) : "");
        return;
    }
    // Settings: "settings-scrolled" (About in view), "settings-clear" (the cache dialog),
    // "settings-effects" (the focus on Reduce effects: the accent, effects and intro rows), and its
    // sub-screens "settings-themes", "settings-folders", "settings-archive", "settings-vimm".
    if (start == "settings-scrolled" || start == "settings-clear" || start == "settings-effects") {
        destinations.at("settings")();
        if (auto s = std::dynamic_pointer_cast<SettingsScreen>(menuSystem->getCurrentScreen())) s->showForScreenshot(start.substr(9));
        return;
    }
    // "-typing" / "-edit": A pressed on the first row, which opens the keyboard (the path editor).
    if (start == "settings-themes") { menuSystem->pushScreen(std::make_shared<ThemesScreen>()); return; }
    // Downloads > Add torrent: "add-torrent" (the magnet link and file), "add-torrent-files" (a sample file list).
    if (start == "add-torrent" || start == "add-torrent-files") {
        destinations.at("downloads")();
        auto add = std::make_shared<AddTorrentScreen>();
        if (start == "add-torrent-files") add->showFilesForScreenshot();
        menuSystem->pushScreen(add);
        return;
    }
    std::shared_ptr<Screen> sub;
    if (start == "settings-folders" || start == "settings-folders-edit") sub = std::make_shared<RomFoldersScreen>();
    if (start == "settings-archive" || start == "settings-archive-typing") sub = std::make_shared<ArchiveLoginScreen>();
    if (start == "settings-vimm" || start == "settings-vimm-typing") sub = std::make_shared<VimmSessionScreen>();
    if (sub) {
        menuSystem->pushScreen(sub);
        if (start.find("-typing") != std::string::npos || start.find("-edit") != std::string::npos) {
            SDL_Event a;
            SDL_zero(a);
            a.type = a.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
            a.cbutton.button = BUTTON_A;
            a.cbutton.state = SDL_PRESSED;
            sub->handleInput(a, *menuSystem);
        }
        return;
    }
    auto dest = destinations.find(start);
    if (dest != destinations.end()) { dest->second(); return; }
    if (start == "grid") { openFixtureGames(false); return; }
    if (start == "grid-filtered") {   // a site filter with a long search (the pill ellipsizes)
        openFixtureGames(false);
        if (auto list = std::dynamic_pointer_cast<ListScreen>(menuSystem->getCurrentScreen())) {
            list->showFiltered("legend of the mystical ninja and the very long subtitle");
            list->focusControls();
        }
        return;
    }
    if (start == "grid-controls") {   // focus on the controls row (search, card size, cover shape)
        openFixtureGames(false);
        if (auto list = std::dynamic_pointer_cast<ListScreen>(menuSystem->getCurrentScreen())) list->focusControls();
        return;
    }
    // The game grid's Search & filter sheet (sample fields): "grid-filter", "grid-filter-typing"
    // (the keyboard up), "grid-filter-list" (a field's options open), "grid-filter-scrolled" (a long
    // list of options dragged down), "grid-filter-many" (more fields than fit, dragged down).
    if (start == "grid-filter" || start == "grid-filter-typing" || start == "grid-filter-list" ||
        start == "grid-filter-scrolled" || start == "grid-filter-many") {
        openFixtureGames(false);
        if (auto list = std::dynamic_pointer_cast<ListScreen>(menuSystem->getCurrentScreen()))
            list->showFiltersForScreenshot(start.size() > 11 ? start.substr(12) : "");
        return;
    }
    if (start == "consoles") { openFixtureConsoles(); return; }
    if (start == "game") { openFixtureGames(true); return; }
    // The game page's states: "game-installed" (Moonlit Manor, installed), "game-removing" (its Remove under way), and its overlays
    // "game-remove", "game-sources", "game-popup", "game-media" (sample screenshots in the Media
    // row, focused), "game-viewer" (the screenshot viewer), "game-touch" (touch mode).
    if (start.rfind("game-", 0) == 0) {
        const std::string what = start.substr(5);
        if (what == "touch") UiUtils::SetTouchMode(true);   // as after a tap: no focus, the back button
        const bool installedGame = what == "installed" || what == "remove" || what == "removing";
        const bool otherGame = installedGame || what == "noconsole" || what == "console" || what == "idle";
        openFixtureGames(!otherGame);
        if (installedGame) openFixtureGame("fixture://moonlit-manor", nullptr);   // queue.json: installed, with files
        // "game-idle": Mecha Garden (not queued); "game-noconsole" the same with no console known,
        // "game-console" that with the console picker open.
        if (what == "noconsole" || what == "console" || what == "idle") {
            for (size_t i = 0; i < fixtureItems_.size(); ++i)
                if (fixtureItems_[i].downloadUrl == "fixture://mecha-garden" && what != "idle") {
                    fixtureDetails_[i].mappedFolder.clear();
                    fixtureDetails_[i].consoleName.clear();
                }
            openFixtureGame("fixture://mecha-garden", nullptr);
        }
        auto page = std::dynamic_pointer_cast<GameDetailsScreen>(menuSystem->getCurrentScreen());
        if (!page) return;
        std::vector<SDL_Texture*> shots;
        if (what == "media" || what == "viewer")
            for (size_t i = 2; i < fixtureItems_.size() && shots.size() < 2; ++i)   // other games' covers stand in
                if (SDL_Texture* tex = IMG_LoadTexture(renderer, fixtureItems_[i].imagePath.c_str())) shots.push_back(tex);
        page->showForScreenshot(what, shots);
        if (what == "console") page->handleTap(0, *menuSystem);   // Choose console: the picker
        return;
    }
    if (start == "kit-grid" || start == "kit-grid-scrolled") {   // ui::Grid and ui::Row
        menuSystem->pushScreen(std::make_shared<KitGridScreen>(start == "kit-grid-scrolled"));
        return;
    }
    // The UI kit gallery; "kit-<section>" scrolls to a section, "kit-dialog" opens the dialog.
    if (start == "kit" || start.rfind("kit-", 0) == 0) {
        menuSystem->pushScreen(std::make_shared<KitGallery>(start.size() > 4 ? start.substr(4) : ""));
        return;
    }
    if (start == "menu") { menuSystem->toggleMenu(); return; }
    // Settings > Artwork with the sample pack list; "artwork-typing": its search keyboard up;
    // "artwork-downloading": a pack downloading (its progress bar).
    if (start == "artwork" || start == "artwork-typing" || start == "artwork-downloading") {
        std::ifstream in(Platform::AppPath("fixtures/ui/art-manifest.json"));
        std::stringstream json;
        json << in.rdbuf();
        auto art = std::make_shared<ArtworkScreen>(json.str());
        if (start == "artwork-downloading") art->showDownloadingForScreenshot("SFC", 0.42f);
        menuSystem->pushScreen(art);
        if (start == "artwork-typing") {
            SDL_Event y;
            SDL_zero(y);
            y.type = y.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
            y.cbutton.button = BUTTON_Y;
            y.cbutton.state = SDL_PRESSED;
            art->handleInput(y, *menuSystem);
        }
        return;
    }
    // A loading screen; "toast": the "Saved: <game>" message over Home.
    if (start == "loading") { menuSystem->pushScreen(std::make_shared<LoadingScreen>("Loading game details...")); return; }
    if (start == "toast") { DownloadsOverlay::ShowToastForScreenshot("Moonlit Manor"); return; }
    std::cerr << "PLUNDER_START=" << start << ": screen not available yet, showing the start screen" << std::endl;
}

// fixtures/ui/patch-notes.txt: the Patch notes screen's lines in fixtures mode (no network).
std::vector<std::string> MenuApplication::fixturePatchNotes() const {
    std::vector<std::string> lines;
    std::ifstream in(Platform::AppPath("fixtures/ui/patch-notes.txt"));
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

// The sample games of fixtures/ui/games.json, once at start in fixtures mode. Their ids
// ("fixture://pocket-quest") are the ones queue.json and recent.json use.
void MenuApplication::loadFixtureGames() {
    const std::string dir = Platform::AppPath("fixtures/ui");
    json_object* root = json_object_from_file((dir + "/games.json").c_str());
    if (!root) { std::cerr << "Fixtures not found in " << dir << std::endl; return; }
    auto str = [](json_object* o, const char* k) {
        json_object* v = nullptr;
        return json_object_object_get_ex(o, k, &v) ? std::string(json_object_get_string(v)) : std::string();
    };
    json_object* games = nullptr;
    json_object_object_get_ex(root, "games", &games);
    for (size_t i = 0; games && i < json_object_array_length(games); ++i) {
        json_object* g = json_object_array_get_idx(games, i);
        ListItem it;
        it.label = str(g, "label");
        it.imagePath = dir + "/" + str(g, "cover");
        const std::string id = str(g, "id");
        it.downloadUrl = "fixture://" + (id.empty() ? std::to_string(i) : id);
        it.genre = str(g, "genre");
        it.rating = str(g, "rating");
        it.size = str(g, "size");
        it.site = str(root, "site");
        it.console = it.consoleName = str(root, "console");
        fixtureItems_.push_back(it);
        GameDetails d;
        d.title = it.label;
        d.iconUrl = it.imagePath;
        d.publisher = str(g, "publisher");
        d.genre = it.genre;
        d.releaseDate = str(g, "releaseDate");
        d.fileSize = it.size;
        d.about = str(g, "about");
        d.consoleName = it.console;
        d.mappedFolder = str(root, "consoleId");
        d.downloadUrl = "https://example.invalid/" + std::to_string(i) + ".zip";
        fixtureDetails_.push_back(d);
    }
    fixtureTitle_ = str(root, "title");
    json_object_put(root);
}

// fixtures/ui/search.json's results in the search screen just opened (see openStartScreen).
void MenuApplication::openFixtureSearch(const std::string& start) {
    auto list = std::dynamic_pointer_cast<ListScreen>(menuSystem->getCurrentScreen());
    const std::string dir = Platform::AppPath("fixtures/ui");
    json_object* root = json_object_from_file((dir + "/search.json").c_str());
    if (!list || !root) { if (root) json_object_put(root); return; }
    auto str = [](json_object* o, const char* k) {
        json_object* v = nullptr;
        return json_object_object_get_ex(o, k, &v) ? std::string(json_object_get_string(v)) : std::string();
    };
    auto num = [](json_object* o, const char* k) {
        json_object* v = nullptr;
        return json_object_object_get_ex(o, k, &v) ? json_object_get_int(v) : 0;
    };
    std::vector<ListItem> results;
    json_object* arr = nullptr;
    json_object_object_get_ex(root, "results", &arr);
    for (size_t i = 0; arr && i < json_object_array_length(arr); ++i) {
        json_object* g = json_object_array_get_idx(arr, i);
        ListItem it;
        it.label = str(g, "label");
        it.imagePath = dir + "/" + str(g, "cover");
        it.downloadUrl = "fixture://search-" + std::to_string(i);
        it.site = str(g, "site");
        it.console = it.consoleName = str(g, "console");
        it.size = str(g, "size");
        it.siteCount = std::max(1, num(g, "sites"));
        results.push_back(it);
    }
    const std::string query = str(root, "query");
    const size_t sites = (size_t)std::max(0, num(root, "sites"));
    json_object_put(root);
    // Typing: the first letters only, as if the rest were still to come.
    if (start == "search-typing") list->showSearchFixture(query.substr(0, 4), results, sites, true, "");
    else list->showSearchFixture(query, results, sites, false, start == "search-filtered" ? "Game Boy Advance" : "");
}

// The sample consoles of fixtures/ui/consoles.json as the consoles page (A opens the sample games).
void MenuApplication::openFixtureConsoles() {
    json_object* root = json_object_from_file((Platform::AppPath("fixtures/ui") + "/consoles.json").c_str());
    if (!root) return;
    std::vector<ListItem> consoles;
    json_object* arr = nullptr;
    json_object_object_get_ex(root, "consoles", &arr);
    for (size_t i = 0; arr && i < json_object_array_length(arr); ++i) {
        ListItem it;
        it.label = json_object_get_string(json_object_array_get_idx(arr, i));
        it.downloadUrl = "fixture://console-" + std::to_string(i);
        consoles.push_back(it);
    }
    json_object_put(root);
    currentSite = "Hexrom";
    menuSystem->pushScreen(std::make_shared<ConsolesScreen>(currentSite, consoles, "catalog updated 2 h ago",
                                                            [this](const ListItem&) { openFixtureGames(false); }));
}

// The sample games as a game list; the first game's page on top if asked.
void MenuApplication::openFixtureGames(bool openFirstGame) {
    if (fixtureItems_.empty()) return;
    currentSite = fixtureItems_[0].site;
    currentConsoleName = fixtureItems_[0].console;
    // A long list on page 1 of 38, as a site gives it: the sample games five times over.
    std::vector<ListItem> games;
    for (int copy = 0; copy < 5; ++copy) games.insert(games.end(), fixtureItems_.begin(), fixtureItems_.end());
    PaginationInfo pages;
    pages.totalPages = 38;
    auto list = std::make_shared<ListScreen>(fixtureTitle_, currentSite, games, renderer, [this](const ListItem& it) { openFixtureGame(it.downloadUrl, nullptr); }, nullptr, pages);
    list->setTallGridMode(true);
    menuSystem->pushScreen(list);
    if (openFirstGame) openFixtureGame(fixtureItems_[0].downloadUrl, nullptr);
}

std::function<long long(const Downloads::InstalledGame&)> MenuApplication::fixtureLibrarySizes() const {
    std::map<std::string, long long> sizes;
    if (json_object* root = json_object_from_file(Platform::AppPath("fixtures/ui/queue-library.json").c_str())) {
        json_object* list = nullptr;
        if (json_object_object_get_ex(root, "librarySizes", &list) && json_object_is_type(list, json_type_object)) {
            json_object_object_foreach(list, key, val) sizes[key] = json_object_get_int64(val);
        }
        json_object_put(root);
    }
    return [sizes](const Downloads::InstalledGame& g) {
        auto it = sizes.find(g.gameUrl);
        return it == sizes.end() ? 0LL : it->second;
    };
}

bool MenuApplication::openFixtureGame(const std::string& url, SDL_Texture* cover) {
    for (size_t i = 0; i < fixtureItems_.size(); ++i) {
        if (fixtureItems_[i].downloadUrl != url) continue;
        const ListItem& it = fixtureItems_[i];
        currentSite = it.site;
        currentConsoleName = it.console;
        if (!cover) cover = IMG_LoadTexture(renderer, it.imagePath.c_str());   // kept for the app's life (screenshots only)
        auto page = std::make_shared<GameDetailsScreen>(fixtureDetails_[i], cover);
        page->setPlaceholderLogo(Sites::LogoPath(currentSite));
        page->setSource(currentSite, it.downloadUrl, it.imagePath);
        page->setListTitle(it.label);
        menuSystem->pushScreen(page);
        ui::RecentGame g;   // in memory only (recordRecent never saves in fixtures mode)
        g.gameUrl = it.downloadUrl;
        g.title = it.label;
        g.site = it.site;
        g.coverUrl = it.imagePath;
        g.consoleName = it.console;
        g.openedAt = (long long)std::time(nullptr);
        recordRecent(g);
        return true;
    }
    return false;
}

// PLUNDER_SCREENSHOT=<file.png>: after PLUNDER_SCREENSHOT_FRAMES frames (default 90) save the
// frame as it is on screen (full output resolution) and quit.
void MenuApplication::saveScreenshotIfDue() {
    if (screenshotPath_.empty() || ++frameCount_ < screenshotFrames_) return;
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer, &w, &h);
    SDL_Surface* shot = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (shot && SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, shot->pixels, shot->pitch) == 0 &&
        IMG_SavePNG(shot, screenshotPath_.c_str()) == 0)
        std::cout << "Screenshot " << w << "x" << h << " -> " << screenshotPath_ << std::endl;
    else
        std::cerr << "Screenshot failed: " << SDL_GetError() << std::endl;
    if (shot) SDL_FreeSurface(shot);
    running = false;
}
