// ListScreen.cpp
// Responsibilities:
//  - The list's items, pages (requestPage), search and filter, cover packs
//  - Controller and touch input: the grid, the controls row, L / R pages
//  - Asynchronous image downloading & texture creation
// Drawing is in ListScreenDraw.cpp.

#include <cmath>
#include "../../utils/include/Touch.h"
#include "include/ListScreen.h"
#include "../../art/ArtPacks.h"
#include "../../art/CoverShape.h"
#include <set>
#include <sys/stat.h>  
#include "../../utils/include/Theme.h"
#include "../../utils/include/ImageLoader.h"
#include "../../platform/Platform.h"
#include "../../catalog/include/Catalog.h"
#include "../../scraper/Sites.h"
#include "GridModel.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include <algorithm>

// --- Constructor ----------------------------------------------------------------------------
ListScreen::ListScreen(const std::string& title, const std::string& romSite, const std::vector<ListItem>& initialItems, SDL_Renderer* renderer,
           std::function<void(const ListItem&)> onSelect,
           std::function<void(int)> pageChangeCallback,
           const PaginationInfo& paginationInfo)
    : title(title), items(initialItems), onItemSelected1(onSelect), onPageChange(pageChangeCallback), pagination(paginationInfo), romSite(romSite)
{
    // The tab bar's taps are checked first: the list's ids stay below the chrome's (ui::kChromeTapBase).
    static_assert(kTapShape + 1000000 <= ui::kChromeTapBase, "the list's tap ids run into the menu's and tab bar's");
    consoleUrl = paginationInfo.baseUrl;
    if (romSite == "Global") {
        // New results (a key typed, a chip chosen, a site answering a live search): the focus
        // stays on the same game when it is still there, else the list starts at the top. A
        // site answering (`update`) leaves the view where it is when nothing follows the focus
        // (touch) or the game kept its place; a controller's focus is followed when it moved.
        global = std::make_unique<GlobalSearchController>([this](const std::vector<ListItem>& results, bool update) {
            const int before = grid_.focused();
            const int keep = SearchGroups::RefocusIndex(items, before, results);
            const bool found = before >= 0 && before < (int)items.size() && keep < (int)results.size() &&
                               results[keep].site == items[before].site && results[keep].downloadUrl == items[before].downloadUrl;
            replaceItems(results, PaginationInfo());
            grid_.replace((int)items.size(), keep, found && update && (UiUtils::TouchMode() || keep == before));
        });
    } else if ((scraper = Sites::Create(romSite))) {
        // The search field searches the site; its filters are chips that apply as they change.
        searchBar_ = std::make_unique<SearchBar>("Search " + title);
        siteSearch_ = true;
        std::vector<FilterField> fields = scraper->filterFields();
        if (!fields.empty())
            filterBar_ = std::make_unique<FilterBar>(std::move(fields), [this](const std::vector<int>& choices) {
                runSiteFilter(searchBar_->text(), choices);
            });
    }
    textures.resize(items.size(), nullptr);
    resetPages();
    grid_.onActivate = [this](int index) {
        if (index < 0 || index >= (int)items.size()) return;
        if (onItemSelected1) onItemSelected1(items[index]);
        if (onItemSelected2) onItemSelected2(items[index], index);
    };
    // Down from the last row (or a drag to the bottom): the next page.
    grid_.onNeedMore = [this]() {
        if (pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages && onPageChange && !loadingMore)
            requestPage(pagination.currentPage + 1);
    };
    // Up from the first row: global search's chips (or field), else the filter chips when they
    // have a line of their own (Portrait), else the controls row (the chips are in it).
    grid_.onLeaveUp = [this]() {
        playMove();
        if (global) { global->focusUp(); return; }
        if (filterBar_ && ui::Layout().cls == ui::SizeClass::Portrait) { onChips_ = true; filterBar_->focus(); return; }
        onControls_ = true;
        controlsCursor_ = GridModel::EntryCursor(hasSearchSlot(), Art::CurrentCardSize());
    };
    mkdir("cache", 0755);
    mkdir("cache/images", 0755);
    applyArt(0);   // global search items carry their console
    queueInitialDownloads();
    startImageLoaderThreads(renderer);
    moveSound = Mix_LoadWAV("sounds/move.wav");
    if (moveSound) Mix_VolumeChunk(moveSound, MIX_MAX_VOLUME);
    Mix_Volume(-1, MIX_MAX_VOLUME);
    if (global) global->start();
}

ListScreen::~ListScreen() {
    if (moveSound) {
        Mix_FreeChunk(moveSound);
        moveSound = nullptr;
    }
    stopThreads = true;
    stopImageLoaderThreads();
    std::set<SDL_Texture*> owned;
    for (auto texture : textures) if (texture) owned.insert(texture);
    for (auto& kv : textureByUrl) if (kv.second) owned.insert(kv.second);
    for (auto& kv : logoTextures) if (kv.second) owned.insert(kv.second);
    for (auto texture : owned) SDL_DestroyTexture(texture);
    // unique_ptr modals auto-clean
}

// The list's items replaced (the focus and the view are the caller's: grid_.replace).
void ListScreen::replaceItems(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination) {
    items = newItems;
    applyArt(0);
    pagination = newPagination;
    resetPages();
    textures.assign(items.size(), nullptr);
    for (size_t i = 0; i < items.size(); ++i) {
        auto it = textureByUrl.find(items[i].imagePath);
        if (it != textureByUrl.end()) textures[i] = it->second;
    }
    std::lock_guard<std::mutex> lock(downloadMutex);
    pendingDownloads.clear();   // indices refer to the old list
}

void ListScreen::applyNewResult(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination, bool replace) {
    if (replace) {
        replaceItems(newItems, newPagination);
        grid_.replace((int)items.size(), 0, false);   // the top of the new list
    } else {
        // When appending (pagination), check if we got empty results
        if (newItems.empty() && newPagination.currentPage > 1) {
            // No more results found - adjust totalPages to prevent further pagination attempts
            pagination.totalPages = pagination.currentPage - 1;
        } else {
            appendItems(newItems, newPagination);
        }
    }
}

// The list now starts on pagination.currentPage; a page holds as many items as it has (0 = unknown).
void ListScreen::resetPages() {
    firstPage_ = std::max(1, pagination.currentPage);
    perPage_ = (int)items.size();
}

// Search & filter (Y dialog): the catalog answers instantly when it covers this
// console and no site-only filter is chosen; otherwise the site is asked.
void ListScreen::runSiteFilter(const std::string& search, const std::vector<int>& choices) {
    const bool hasSearch = search.find_first_not_of(' ') != std::string::npos;
    const bool siteOnlyChoices = std::any_of(choices.begin(), choices.end(), [](int c) { return c != 0; });
    filterSearch = search;
    filterChoices = choices;
    filterActive = false;
    if (!siteOnlyChoices && !consoleUrl.empty() && (!scraper || scraper->browseFromCatalog())) {
        std::vector<ListItem> results;
        bool covered = hasSearch ? Catalog::Search(romSite, consoleUrl, search, results)
                                 : Catalog::Games(romSite, consoleUrl, results);
        if (covered) {
            PaginationInfo local;
            local.baseUrl = consoleUrl;
            applyNewResult(results, local, true);
            return;
        }
    }
    if (!scraper) return;
    if (!hasSearch && !siteOnlyChoices) {   // filter cleared: back to the console's own list
        auto result = scraper->fetchGames(consoleUrl, 1);
        applyNewResult(result.first, result.second, true);
        return;
    }
    filterActive = true;
    auto result = scraper->filterGames(consoleUrl, search, choices, 1);
    applyNewResult(result.first, result.second, true);
}

// Typing in the search field is done: the site searched when the text changed (with the chips'
// choices). True when it did (the list was replaced).
bool ListScreen::finishSiteSearch() {
    if (!searchBar_ || searchBar_->text() == filterSearch) return false;
    runSiteFilter(searchBar_->text(), filterBar_ ? filterBar_->choices() : std::vector<int>{});
    return true;
}

// The next page: of the site's search / filter results while they're shown, else of the
// list (MenuApplication fetches it in the background).
void ListScreen::requestPage(int page) {
    loadingMore = true;
    if (filterActive) runSitePaginate(page);
    else if (onPageChange) onPageChange(page);
    else loadingMore = false;
}

void ListScreen::runSitePaginate(int page) {
    if (scraper) {
        auto result = filterActive ? scraper->filterGames(consoleUrl, filterSearch, filterChoices, page)
                                   : scraper->fetchGames(pagination.baseUrl, page);
        applyNewResult(result.first, result.second, page == 1);
    }
    loadingMore = false;
}

// Queue up images for visible and just-offscreen items (preload extra rows).
namespace {
// Covers the loader thread can fetch: site URLs and pack files (absolute paths).
bool isCoverSource(const std::string& path) { return path.find("http") == 0 || Platform::IsLocalPath(path); }
}  // namespace

void ListScreen::queueInitialDownloads() {
    constexpr int kPreload = 30;   // the first screens' worth, before the grid is laid out
    for (int index = 0; index < kPreload && index < (int)items.size(); ++index) queueCover(index);
}

// Queue an item's cover unless it is queued, downloading or known to be missing
// (the render loop asks every frame while a cover is missing).
void ListScreen::queueCover(int index) {
    if (index < 0 || index >= (int)items.size()) return;
    const std::string& url = items[index].imagePath;
    if (!isCoverSource(url)) return;   // site URLs and pack files
    std::lock_guard<std::mutex> lock(downloadMutex);
    if (coversInFlight.count(url) || failedImages.count(url) || pendingDownloads.count(index)) return;
    pendingDownloads[index] = url;
}

// Spawn a small pool of threads to download images in the background.
void ListScreen::startImageLoaderThreads(SDL_Renderer* renderer) {
    int numThreads = 8; // Tuned for faster icon loading
    for (int i = 0; i < numThreads; ++i) {
        loaderThreads.emplace_back([this]() {
            while (!stopThreads) {
                int idx = -1;
                std::string url;
                {
                    std::lock_guard<std::mutex> lock(downloadMutex);
                    if (!pendingDownloads.empty()) {
                        auto it = pendingDownloads.begin();
                        idx = it->first;
                        url = it->second;
                        pendingDownloads.erase(it);
                        if (!coversInFlight.insert(url).second) idx = -1;   // another thread has it
                    }
                }
                if (idx >= 0 && !url.empty()) {
                    // A pack cover is already a local file; site covers are cached downloads.
                    const bool local = Platform::IsLocalPath(url);
                    std::string filename = local ? url : ImageLoader::CachePath(url);
                    struct stat st;
                    bool cached = stat(filename.c_str(), &st) == 0 && st.st_size > 0;
                    if (local && !cached) {
                        std::lock_guard<std::mutex> lock(downloadMutex);
                        failedImages.insert(url);
                        coversInFlight.erase(url);
                        continue;
                    }
                    bool ok = cached || HttpUtils::downloadImage(url, filename);
                    // Vimm answers missing box art with a tiny "Image not found" picture.
                    if (ok && url.find("vimm.net/image.php") != std::string::npos &&
                        stat(filename.c_str(), &st) == 0 && st.st_size < 1024) {
                        ok = false;
                    }
                    std::lock_guard<std::mutex> lock(downloadMutex);
                    if (ok) readyImages.push({idx, filename, url});
                    else failedImages.insert(url);
                    coversInFlight.erase(url);
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }
        });
    }
}

void ListScreen::stopImageLoaderThreads() {
    for (auto& t : loaderThreads) {
        if (t.joinable()) t.join();
    }
    loaderThreads.clear();
}

// Consume finished downloads and convert them to SDL_Textures.
void ListScreen::updateTextures(SDL_Renderer* renderer) {
    std::lock_guard<std::mutex> lock(downloadMutex);
    while (!readyImages.empty()) {
        ReadyImage ready = readyImages.front();
        readyImages.pop();
        SDL_Texture* tex = nullptr;
        auto known = textureByUrl.find(ready.url);
        if (known != textureByUrl.end()) {
            tex = known->second;
        } else if (SDL_Surface* surface = ImageLoader::Load(ready.path)) {  // WebP decoded by bundled libwebp
            tex = SDL_CreateTextureFromSurface(renderer, surface);
            SDL_FreeSurface(surface);
            textureByUrl[ready.url] = tex;
        }
        // The list may have been replaced since this download was queued.
        if (tex && ready.index >= 0 && ready.index < (int)items.size() && ready.index < (int)textures.size() &&
            items[ready.index].imagePath == ready.url && !textures[ready.index]) {
            textures[ready.index] = tex;
        }
    }
}

SDL_Texture* ListScreen::logoFor(SDL_Renderer* renderer, const std::string& site) {
    auto it = logoTextures.find(site);
    if (it != logoTextures.end()) return it->second;
    SDL_Texture* tex = nullptr;
    std::string path = Sites::LogoPath(site);
    if (!path.empty())
        if (SDL_Surface* surface = ImageLoader::Load(path)) {
            tex = SDL_CreateTextureFromSurface(renderer, surface);
            SDL_FreeSurface(surface);
            if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
    logoTextures[site] = tex;   // misses too: a missing file isn't retried every frame
    return tex;
}

void ListScreen::enableGameSearch(const std::string& consoleKey) {
    searchBar_ = std::make_unique<SearchBar>("Search games");
    siteSearch_ = false;
    searchGames_ = true;
    searchConsoleKey_ = consoleKey;
}

// The catalog's matches for the search text, best first (All Sites game lists).
void ListScreen::applySearch() {
    if (!searchBar_->hasText()) {
        if (showingSearch_) {
            showingSearch_ = false;
            applyNewResult(browseItems_, browsePagination_, true);
            firstPage_ = browseFirstPage_;   // the browsed pages, not one page of all of them
            perPage_ = browsePerPage_;
            browseItems_.clear();
        }
        return;
    }
    if (!showingSearch_) {
        browseItems_ = items;
        browsePagination_ = pagination;
        browseFirstPage_ = firstPage_;
        browsePerPage_ = perPage_;
        showingSearch_ = true;
        loadingMore = false;
    }
    Catalog::GlobalQuery q;
    q.text = searchBar_->text();
    q.consoleKey = searchConsoleKey_;
    std::vector<ListItem> results;
    for (const auto& r : Catalog::GlobalSearch(q)) results.push_back(GlobalResultItem(r));
    applyNewResult(results, PaginationInfo(), true);
}

// Opportunistic single-item texture load (used when ensuring a specific index is ready).
void ListScreen::loadTexture(SDL_Renderer* renderer, int index) {
    if (index < 0 || index >= items.size() || index >= textures.size()) return;
    if (textures[index]) return;
    // If image is already cached locally, load instantly
    std::string filename;
    if (!items[index].imagePath.empty() && items[index].imagePath.find("http") == 0) {
        filename = ImageLoader::CachePath(items[index].imagePath);
        std::ifstream file(filename);
        if (file.good()) {
            file.close();
            SDL_Surface* surface = ImageLoader::Load(filename);
            if (surface) {
                textures[index] = SDL_CreateTextureFromSurface(renderer, surface);
                SDL_FreeSurface(surface);
                textureByUrl[items[index].imagePath] = textures[index];
            }
            return;
        }
        // Not cached, queue for download
        queueCover(index);
        return;
    }
    // If imagePath is already a local file
    std::ifstream fileLocal(items[index].imagePath);
    if (fileLocal.good()) {
        fileLocal.close();
        SDL_Surface* surface = ImageLoader::Load(items[index].imagePath);
        if (surface) {
            textures[index] = SDL_CreateTextureFromSurface(renderer, surface);
            SDL_FreeSurface(surface);
        }
    }
}

// Installed cover packs replace site covers (items[from..]).
void ListScreen::applyArt(size_t from) {
    Art::ApplyCovers(items, from, artConsole_, Catalog::ConsoleKeyFor, Art::Packs());
}

void ListScreen::setArtConsole(const std::string& folderKey) {
    artConsole_ = folderKey;
    applyArt(0);
    std::lock_guard<std::mutex> lock(downloadMutex);
    pendingDownloads.clear();   // queued site covers some items no longer use
}

void ListScreen::appendItems(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination) {
    // Prevent multiple appends at once
    if (loadingMore) {
        loadingMore = false; // Reset loading state as we're now appending
    }
    if (showingSearch_) {   // a page that was on its way when the search started
        browseItems_.insert(browseItems_.end(), newItems.begin(), newItems.end());
        browsePagination_ = newPagination;
        return;
    }
    const size_t prevSize = items.size();
    items.insert(items.end(), newItems.begin(), newItems.end());
    applyArt(prevSize);
    textures.resize(items.size(), nullptr);
    pagination = newPagination;
    if (perPage_ <= 0) perPage_ = (int)newItems.size();   // the first page was empty
    // The view stays where it is; the new rows appear below (the grid sees them next frame).
}

static_assert(FilterBar::kTapBase + GridModel::kFilterTapEnd < GlobalSearchController::kTapBase,
              "the filter chips' tap ids run into global search's");

// --- Scrolling ------------------------------------------------------------------------------
bool ListScreen::scrollToFraction(float fraction) {
    // A sheet up: its scrollbar (an open list of options, or the fields), not the grid's.
    if (modalOpen()) return filterBar_->scrollToFraction(fraction);
    if (global && global->mode() == GlobalSearchController::Mode::Filters) return global->scrollToFraction(fraction);
    fraction = std::max(0.0f, std::min(1.0f, fraction));
    return grid_.scrollBy((int)std::lround(grid_.scroll() - fraction * grid_.maxScroll()));
}

// A sideways drag: a chip row (global search's, or the filters), when it is wider than the screen.
bool ListScreen::dragX(int dxPixels) {
    if (modalOpen()) return false;
    if (filterBar_) return filterBar_->dragX(dxPixels);
    return global && global->dragChips(dxPixels);
}

bool ListScreen::scrollBy(int dyPixels) {
    // A sheet up: drags scroll its open list of options (or its fields), not the grid behind.
    if (modalOpen()) return filterBar_->scrollBy(dyPixels);
    if (global && global->mode() == GlobalSearchController::Mode::Filters) return global->scrollBy(dyPixels);
    return grid_.scrollBy(dyPixels);
}

// Analog stick: smooth scrolling, faster the further it's pushed (all OSes).
void ListScreen::updateAnalogScroll() {
    Uint32 now = SDL_GetTicks();
    float dt = lastStickTick ? std::min(0.1f, (now - lastStickTick) / 1000.0f) : 0.0f;
    lastStickTick = now;
    if (modalOpen()) return;
    float amount = StickScrollAmount(FirstController());
    if (amount == 0.0f) { stickCarry_ = 0.0f; return; }
    // Up to 2 screens a second (about 16 rows of small cards on a handheld).
    stickCarry_ += amount * 2.0f * UiUtils::SCREEN_H * dt;
    const int px = (int)stickCarry_;
    if (px != 0) {
        stickCarry_ -= px;
        onControls_ = onChips_ = false;
        grid_.scrollBy(-px);
    }
}

// --- Input Handling -----------------------------------------------------------------------
namespace {
// Presses A on a screen (after a tap moved its focus).
void sendA(Screen& screen, MenuSystem& menuSystem) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    screen.handleInput(ev, menuSystem);
}
}  // namespace

void ListScreen::playMove() {
    if (moveSound) Mix_PlayChannel(-1, moveSound, 0);
}

void ListScreen::showFiltered(const std::string& search) {
    filterSearch = search;
    filterActive = siteSearch_;
    if (siteSearch_) searchBar_->setText(search);
}

void ListScreen::showFiltersForScreenshot(const std::string& what) {
    if (global) { global->showFiltersFixture(what); return; }
    std::vector<FilterField> fields{{"Sort by", {"Most downloaded", "Title A-Z", "Newest"}},
                                    {"Region", {"Any region", "USA", "Europe", "Japan", "World", "Korea", "China", "Brazil", "Spain",
                                                "Italy", "Germany", "France", "Australia", "Netherlands", "Sweden", "Asia"}}};
    if (what == "many")   // more fields than fit: the rows scroll
        for (const char* label : {"Genre", "Language", "Year", "Players", "Rating", "Size"})
            fields.push_back({label, {std::string("Any ") + label, "One", "Two", "Three", "Four", "Five"}});
    filterBar_ = std::make_unique<FilterBar>(std::move(fields), [](const std::vector<int>&) {});
    if (!searchBar_) searchBar_ = std::make_unique<SearchBar>("Search " + title);
    siteSearch_ = true;
    onChips_ = true;
    if (what == "typing") { searchBar_->setText("zel"); searchBar_->startTyping(); onChips_ = false; }
    if (what == "list" || what == "scrolled") {
        filterBar_->setChoices({0, 2});   // Region: Europe chosen, so the chip and Clear show it
        filterBar_->openForScreenshot(1);
        if (what == "scrolled") filterBar_->scrollBy(-4 * (ui::Kit().chipH + ui::space::s3));
    }
    if (what == "many") { filterBar_->setChoices({1, 3}); filterBar_->dragX(-400); }
}

void ListScreen::showSearchFixture(const std::string& text, const std::vector<ListItem>& results, size_t sites, bool typing,
                                   const std::string& console) {
    if (global) global->showFixture(text, results, sites, typing, console);
}

void ListScreen::focusControls() {
    if (!hasControls()) return;
    onControls_ = true;
    controlsCursor_ = GridModel::EntryCursor(hasSearchSlot(), Art::CurrentCardSize());
}

// A new card size or cover shape: saved, and the grid re-lays-out on the next frame keeping
// the focused game in view (ui::Grid::layout).
void ListScreen::chooseSize(int option) {
    Art::SetCurrentCardSize(GridModel::SizeAt(option));
    controlsCursor_ = GridModel::CursorOf(GridModel::Part::Size, option, hasSearchSlot());
}

void ListScreen::chooseShape(int option) {
    Art::SetCurrentCoverShape(GridModel::ShapeAt(option));
    controlsCursor_ = GridModel::CursorOf(GridModel::Part::Shape, option, hasSearchSlot());
}

void ListScreen::openSearch() {
    if (searchBar_) { onChips_ = false; searchBar_->startTyping(); }
}

// The controls row has the focus: Left / Right move along it, A chooses, Down or B go back
// to the grid. True if the event was used.
bool ListScreen::handleControls(const SDL_Event& e) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return false;
    using namespace GridModel;
    const bool search = hasSearchSlot();
    switch (e.cbutton.button) {
        case BUTTON_DPAD_LEFT:
        case BUTTON_DPAD_RIGHT: {
            const bool right = e.cbutton.button == BUTTON_DPAD_RIGHT;
            // The filter chips sit between the search field and the size (on Portrait, under the row).
            const Slot at = SlotAt(controlsCursor_, search);
            const bool chipsInRow = filterBar_ && ui::Layout().cls != ui::SizeClass::Portrait;
            if (chipsInRow && ((right && at.part == Part::Search) || (!right && at.part == Part::Size && at.option == 0))) {
                onControls_ = false;
                onChips_ = true;
                if (right) filterBar_->focusFirst();
                else filterBar_->focusLast();
                playMove();
                return true;
            }
            const int next = StepCursor(controlsCursor_, right ? 1 : -1, search);
            if (next != controlsCursor_) playMove();
            controlsCursor_ = next;
            return true;
        }
        case BUTTON_DPAD_DOWN:   // the filter chips when they have a line of their own (Portrait), else the grid
            onControls_ = false;
            if (filterBar_ && ui::Layout().cls == ui::SizeClass::Portrait) { onChips_ = true; filterBar_->focus(); }
            playMove();
            return true;
        case BUTTON_B:   // back to the grid (B on the grid leaves the screen)
            onControls_ = false;
            playMove();
            return true;
        case BUTTON_DPAD_UP:
            return true;
        case BUTTON_A: {
            const Slot slot = SlotAt(controlsCursor_, search);
            if (slot.part == Part::Search) openSearch();
            else if (slot.part == Part::Size) chooseSize(slot.option);
            else chooseShape(slot.option);
            return true;
        }
    }
    return false;
}

void ListScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (global && global->tap(id)) return;
    // A game tapped while the keyboard is up: close it, then open the game.
    if (global && global->compact()) global->finishTyping();
    if (searchBar_ && searchBar_->typing()) {
        searchBar_->finishTyping();
        if (siteSearch_ && finishSiteSearch()) return;   // a new list: the tap was on the old one
    }
    if (modalOpen()) { filterBar_->tap(id); return; }
    if (filterBar_ && filterBar_->tap(id)) return;
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id >= kTapSize && id < kTapSize + GridModel::kOptions) { chooseSize(id - kTapSize); return; }
    if (id >= kTapShape && id < kTapShape + GridModel::kOptions) { chooseShape(id - kTapShape); return; }
    if (id < 0 || id >= (int)items.size()) return;
    onControls_ = onChips_ = false;
    grid_.setFocused(id);
    sendA(*this, menuSystem);
}

void ListScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (global && global->handleInput(e)) return;
    // Typing in the search field: it gets everything.
    if (searchBar_ && searchBar_->typing()) {
        searchBar_->handleInput(e);
        const bool changed = searchBar_->changed();
        if (siteSearch_) { if (!searchBar_->typing()) finishSiteSearch(); }   // the site: when done
        else if (changed) applySearch();                                      // the catalog: as you type
        return;
    }
    // A filter chip's list: gets all input while open.
    if (modalOpen()) { filterBar_->handleInput(e, true); return; }
    if (onControls_ && handleControls(e)) return;
    if (onChips_ && filterBar_) {
        if (filterBar_->handleInput(e, true)) return;
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            const Uint8 b = e.cbutton.button;
            const bool portrait = ui::Layout().cls == ui::SizeClass::Portrait;
            if (b == BUTTON_DPAD_UP && portrait) {   // the controls row, above
                onChips_ = false;
                onControls_ = true;
                controlsCursor_ = GridModel::EntryCursor(hasSearchSlot(), Art::CurrentCardSize());
                playMove();
                return;
            }
            if (b == BUTTON_DPAD_UP) return;   // the top already
            if ((b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) && !portrait) {   // past an end: the field, or the size
                onChips_ = false;
                onControls_ = true;
                controlsCursor_ = b == BUTTON_DPAD_LEFT ? GridModel::CursorOf(GridModel::Part::Search, 0, hasSearchSlot())
                                                        : GridModel::CursorOf(GridModel::Part::Size, 0, hasSearchSlot());
                playMove();
                return;
            }
            if (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) return;
            if (b == BUTTON_DPAD_DOWN || b == BUTTON_B) { onChips_ = false; playMove(); return; }   // the grid
        }
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const bool morePages = pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages;
    switch (e.cbutton.button) {
        case BUTTON_Y:   // Search: the field types, or the dialog opens
            openSearch();
            return;
        case BUTTON_B:
            menuSystem.popScreen();
            return;
        case BUTTON_LEFTSHOULDER: {   // the previous page's first item
            if (pagination.totalPages <= 1) return;
            const int target = GridModel::PageJump(grid_.focused(), perPage_, (int)items.size(), -1);
            if (target >= 0) { onControls_ = onChips_ = false; grid_.setFocused(target); playMove(); return; }
            // On the first loaded page: load the one before it in its place.
            if (firstPage_ <= 1 || !scraper) return;
            const int page = firstPage_ - 1;
            auto result = filterActive ? scraper->filterGames(consoleUrl, filterSearch, filterChoices, page)
                                       : scraper->fetchGames(pagination.baseUrl, page);
            applyNewResult(result.first, result.second, true);
            return;
        }
        case BUTTON_RIGHTSHOULDER: {   // the next page's first item; not loaded yet: load it
            if (pagination.totalPages <= 1) return;
            const int target = GridModel::PageJump(grid_.focused(), perPage_, (int)items.size(), 1);
            onControls_ = onChips_ = false;
            if (target < (int)items.size()) { grid_.setFocused(target); playMove(); }
            else {
                if (!items.empty()) grid_.setFocused((int)items.size() - 1);
                if (morePages && onPageChange && !loadingMore) requestPage(pagination.currentPage + 1);
            }
            return;
        }
    }
    if (onControls_ || onChips_) return;
    if (e.cbutton.button == BUTTON_DPAD_LEFT || e.cbutton.button == BUTTON_DPAD_RIGHT ||
        e.cbutton.button == BUTTON_DPAD_DOWN || e.cbutton.button == BUTTON_DPAD_UP) {
        const int before = grid_.focused();
        grid_.handle(e);
        if (grid_.focused() != before) playMove();
        return;
    }
    grid_.handle(e);   // A
}
