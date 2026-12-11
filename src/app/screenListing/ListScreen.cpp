// ListScreen.cpp
// Responsibilities:
//  - Display a paginated grid of game items (with smooth scrolling & lazy image loading)
//  - Handle controller input for navigation, pagination, and filtering
//  - Asynchronous image downloading & texture creation
//

#include <cmath>
#include "../../utils/include/Touch.h"
#include "include/ListScreen.h"
#include "../../art/ArtPacks.h"
#include "../../art/CoverShape.h"
#include <set>
#include <sys/stat.h>  
#include "../../utils/include/Theme.h"
#include "../../utils/include/ImageLoader.h"
#include "../../catalog/include/Catalog.h"
#include "../../scraper/Sites.h"
#include "../consolePolicies/ConsoleIcons.h"
#include "../../utils/include/NameMatch.h"
#include "../../model/Consoles.h"
#include <algorithm>


// === Helpers (anonymous namespace) ============================================================
namespace {

} // namespace
// ==============================================================================================

// --- Constructor ----------------------------------------------------------------------------
ListScreen::ListScreen(const std::string& title, const std::string& romSite, const std::vector<ListItem>& initialItems, SDL_Renderer* renderer,
           std::function<void(const ListItem&)> onSelect,
           std::function<void(int)> pageChangeCallback,
           const PaginationInfo& paginationInfo)
    : title(title), items(initialItems), onItemSelected1(onSelect), onPageChange(pageChangeCallback), pagination(paginationInfo), romSite(romSite)
{
    consoleUrl = paginationInfo.baseUrl;
    if (romSite == "Global") {
        global = std::make_unique<GlobalSearchController>([this](const std::vector<ListItem>& results) {
            applyNewResult(results, PaginationInfo(), true);
        });
    } else if ((scraper = Sites::Create(romSite))) {
        filterForm = std::make_unique<FilterForm>(scraper->filterFields(),
            [this](const std::string& search, const std::vector<int>& choices) { runSiteFilter(search, choices); });
    }
    textures.resize(items.size(), nullptr);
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
    for (auto& kv : iconTextures) if (kv.second) owned.insert(kv.second);
    for (auto texture : owned) SDL_DestroyTexture(texture);
    // unique_ptr modals auto-clean
}

void ListScreen::applyNewResult(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination, bool replace) {
    if (replace) {
        items = newItems;
        applyArt(0);
        pagination = newPagination;
        selectedIndex = 0;
        scrollPos = scrollTarget = 0.0f;
        textures.assign(items.size(), nullptr);
        for (size_t i = 0; i < items.size(); ++i) {
            auto it = textureByUrl.find(items[i].imagePath);
            if (it != textureByUrl.end()) textures[i] = it->second;
        }
        std::lock_guard<std::mutex> lock(downloadMutex);
        pendingDownloads.clear();   // indices refer to the old list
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
bool isCoverSource(const std::string& path) { return path.find("http") == 0 || (!path.empty() && path[0] == '/'); }
}  // namespace

void ListScreen::queueInitialDownloads() {
    int preloadRows = VISIBLE_ROWS + 2; // Preload 2 extra rows
    for (int row = 0; row < preloadRows; row++) {
        for (int col = 0; col < GRID_COLUMNS; col++) {
            int index = getIndexFromGrid(row, col, GRID_COLUMNS);
            if (index >= 0 && index < items.size() && isCoverSource(items[index].imagePath)) {
                queueCover(index);
            }
        }
    }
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
                    const bool local = url[0] == '/';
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

SDL_Texture* ListScreen::consoleIcon(SDL_Renderer* renderer, const ListItem& item) {
    const std::string cacheKey = item.consoleKey.empty() ? item.label : "#" + item.consoleKey;
    auto it = iconTextures.find(cacheKey);
    if (it != iconTextures.end()) return it->second;
    SDL_Texture* tex = nullptr;
    const std::string path = item.consoleKey.empty() ? ConsoleIconPath(item.label) : ConsoleIconPathForKey(item.consoleKey);
    if (SDL_Surface* surface = ImageLoader::Load(path)) {
        tex = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_FreeSurface(surface);
        if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    iconTextures[cacheKey] = tex;   // misses too
    return tex;
}

void ListScreen::setConsoleIcons(bool on) {
    consoleIcons_ = on;
    if (on && !searchBar_) {
        searchBar_ = std::make_unique<SearchBar>("Search consoles");
        allConsoles_ = items;
    }
}

void ListScreen::enableGameSearch(const std::string& consoleKey) {
    searchBar_ = std::make_unique<SearchBar>("Search games");
    searchGames_ = true;
    searchConsoleKey_ = consoleKey;
}

// Console rows matching the search text: by name ("game boy"), initials ("snes",
// "n64") or folder key ("gba", "psx"). Game lists: the catalog's matches, best first.
void ListScreen::applySearch() {
    const std::string& query = searchBar_->text();
    if (searchGames_) {
        if (!searchBar_->hasText()) {
            if (showingSearch_) {
                showingSearch_ = false;
                applyNewResult(browseItems_, browsePagination_, true);
                browseItems_.clear();
            }
            return;
        }
        if (!showingSearch_) {
            browseItems_ = items;
            browsePagination_ = pagination;
            showingSearch_ = true;
            loadingMore = false;
        }
        Catalog::GlobalQuery q;
        q.text = query;
        q.consoleKey = searchConsoleKey_;
        std::vector<ListItem> results;
        for (const auto& r : Catalog::GlobalSearch(q)) results.push_back(GlobalResultItem(r));
        applyNewResult(results, PaginationInfo(), true);
        return;
    }
    std::vector<ListItem> shown;
    for (const auto& item : allConsoles_) {
        std::string name, count;
        UiUtils::SplitTrailingCount(item.label, name, count);
        std::vector<std::string> names{name};
        const std::string key = item.consoleKey.empty() ? getFolderForScrapedConsole(name) : item.consoleKey;
        if (!key.empty()) names.push_back(key[0] == '@' ? key.substr(1) : key);
        for (const auto& c : AllConsoles())   // full name too: All Sites lists "GB", sites "GBA ROMs"
            if (c.id == key) names.push_back(c.name);
        if (NameMatch::Matches(query, names)) shown.push_back(item);
    }
    applyNewResult(shown, pagination, true);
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

// --- Render -------------------------------------------------------------------------------

void ListScreen::render(SDL_Renderer* renderer, TTF_Font* font) {
    (void)font;
    using namespace UiUtils;
    updateTextures(renderer);
    const ThemeColors& t = Theme::getInstance().colors();
    DrawBackground(renderer);

    // ---- Layout ----------------------------------------------------------------
    if (global) global->update();
    const bool searchTyping = searchBar_ && searchBar_->typing();
    const bool imageMode = global ? !global->compact() : tallGridMode && !searchTyping;   // compact rows above the keyboard
    const int contentTop = HEADER_H + 8 + (global ? GlobalSearchController::kBarHeight + 6 : 0) +
                           (searchBar_ ? SearchBar::kHeight + 6 : 0);
    const int contentBottom = (global && global->compact()) ? global->keyboardTop() - 34
                            : searchTyping ? searchBar_->keyboardTop() - 34
                            : SCREEN_H - FOOTER_H - 4;
    int gridColumns, cardW, cardH, gapX, gapY, visibleRows;
    if (imageMode) {
        gapX = 24; gapY = 24;
        // Settings -> Cover Shape (wide, square, portrait) and Card Size (4 / 5 / 6 columns on 16:9).
        const Art::GridLayout grid = Art::LayoutFor(Art::CurrentCoverShape(), Art::CurrentCardSize(), SCREEN_W - 2 * MARGIN_X, gapX);
        gridColumns = grid.columns;
        cardW = grid.cardW;
        cardH = grid.cardH;
    } else {
        gapX = 16; gapY = 12;
        gridColumns = std::max(2, std::min(5, (SCREEN_W - 2 * MARGIN_X + gapX) / (340 + gapX)));   // 3 on 16:9
        cardW = (SCREEN_W - 2 * MARGIN_X - (gridColumns - 1) * gapX) / gridColumns;
        cardH = 60;
    }
    visibleRows = std::max(1, (contentBottom - contentTop + gapY) / (cardH + gapY));
    currentGridColumns = gridColumns;
    currentVisibleRows = visibleRows;
    const int rowStep = cardH + gapY;
    const int totalRows = getTotalRows(gridColumns);

    // ---- Header ----------------------------------------------------------------
    std::string pill;
    if (pagination.totalPages > 1)
        pill = "Page " + std::to_string(pagination.currentPage) + " of " + std::to_string(pagination.totalPages);
    else if (searchBar_ && searchBar_->hasText())
        pill = searchGames_ ? std::to_string(items.size()) + (items.size() == 1 ? " result" : " results")
                            : std::to_string(items.size()) + " of " + std::to_string(allConsoles_.size()) + " consoles";
    else if (!items.empty())
        pill = std::to_string(items.size()) + (imageMode ? " games" : " consoles");
    if (global) DrawHeader(renderer, global->title(), "All sites", global->pill());
    else DrawHeader(renderer, title, romSite, pill);

    // ---- Smooth scroll -----------------------------------------------------------
    rowStepPx = (float)rowStep;
    visibleRowsF = (float)(contentBottom - contentTop + gapY) / (float)rowStep;
    maxScroll = std::max(0.0f, (float)totalRows - visibleRowsF);
    {
        Uint32 now = SDL_GetTicks();
        float dt = lastScrollTick ? std::min(0.1f, (now - lastScrollTick) / 1000.0f) : 0.0f;
        lastScrollTick = now;
        scrollTarget = std::max(0.0f, std::min(scrollTarget, maxScroll));
        scrollPos += (scrollTarget - scrollPos) * (1.0f - std::exp(-dt * 14.0f));
        if (std::fabs(scrollTarget - scrollPos) < 0.002f) scrollPos = scrollTarget;
        scrollPos = std::max(0.0f, std::min(scrollPos, maxScroll));
    }
    const int scrollBase = (int)std::floor(scrollPos);
    const float scrollFrac = scrollPos - scrollBase;

    // Live lists (paged by the site): fetch the next page while two screens of
    // rows are still left below, so scrolling doesn't wait for it.
    if (!loadingMore && onPageChange && pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages &&
        (float)totalRows - (scrollPos + visibleRowsF) < 2.0f * visibleRowsF) {
        requestPage(pagination.currentPage + 1);
    }

    // Queue cover downloads for visible + next rows (never load synchronously here).
    for (int row = 0; row < visibleRows + 2; ++row) {
        for (int col = 0; col < gridColumns; ++col) {
            int index = getIndexFromGrid(scrollBase + row, col, gridColumns);
            if (index >= 0 && index < (int)items.size() && !textures[index] &&
                isCoverSource(items[index].imagePath)) {
                queueCover(index);
            }
        }
    }

    // ---- Cards (clipped to the content area so rows scroll under the header) ----
    SDL_Rect clip{0, contentTop - 16, SCREEN_W, contentBottom - contentTop + 24};
    SDL_RenderSetClipRect(renderer, &clip);
    const int gridW = gridColumns * cardW + (gridColumns - 1) * gapX;
    const int startX = (SCREEN_W - gridW) / 2;
    const int pulse = (int)(18 * (0.5f + 0.5f * std::sin(SDL_GetTicks() / 260.0f)));
    TTF_Font* titleFont = GetFont(17);
    TTF_Font* titleFontBold = GetFont(17, true);

    for (int row = -1; row <= visibleRows + 1; ++row) {
        for (int col = 0; col < gridColumns; ++col) {
            int index = getIndexFromGrid(scrollBase + row, col, gridColumns);
            if (index < 0 || index >= (int)items.size()) continue;
            int y = contentTop + (int)std::lround((row - scrollFrac) * rowStep);
            if (y > contentBottom || y + cardH < contentTop - 16) continue;
            SDL_Rect card{startX + col * (cardW + gapX), y, cardW, cardH};
            const bool barFocus = (global && global->barFocused()) || (searchBar_ && searchBar_->focused());
            const bool sel = index == selectedIndex && !TouchMode() && !barFocus;   // no selection look with touch / on the field
            const int radius = imageMode ? 16 : 12;
            SDL_Color fill = sel ? Mix(t.cardBackground, t.accentPrimary, 0.12f) : t.cardBackground;

            DrawShadow(renderer, card, radius, sel ? 26 : 16, sel ? 140 : 80, sel ? 10 : 6);
            FillRoundedRect(renderer, card, radius, fill);
            StrokeRoundedRect(renderer, card, radius, 1, WithAlpha(t.textPrimary, 18));
            if (sel) DrawFocusRing(renderer, card, radius, t.accentPrimary, 3, 3);
            if (!(filterForm && filterForm->visible()) && card.y + cardH / 2 > contentTop && card.y + cardH / 2 < contentBottom)
                Touch::AddItem(card, index);

            const std::string label = items[index].label.empty() ? "(No title)" : items[index].label;
            if (imageMode) {
                const int inset = 8;
                SDL_Rect art{card.x + inset, card.y + inset, card.w - 2 * inset, card.h - 2 * inset - 58};
                SDL_Texture* tex = index < (int)textures.size() ? textures[index] : nullptr;
                if (tex) {
                    int texW = 0, texH = 0;
                    SDL_QueryTexture(tex, nullptr, nullptr, &texW, &texH);
                    SDL_Rect src{0, 0, texW, texH};
                    float boxAspect = (float)art.w / art.h, texAspect = texH ? (float)texW / texH : boxAspect;
                    if (texAspect > boxAspect) { int cw = (int)(texH * boxAspect); src.x = (texW - cw) / 2; src.w = cw; }
                    else { int ch = (int)(texW / boxAspect); src.y = (texH - ch) / 6; src.h = ch; }  // keep box-art logos (top) visible
                    SDL_SetTextureAlphaMod(tex, 255);
                    SDL_RenderCopy(renderer, tex, &src, &art);
                } else {
                    bool noCover = items[index].imagePath.empty();
                    if (!noCover) {
                        std::lock_guard<std::mutex> lock(downloadMutex);
                        noCover = failedImages.count(items[index].imagePath) > 0;
                    }
                    SDL_Texture* logo = noCover ? logoFor(renderer, items[index].site.empty() ? romSite : items[index].site) : nullptr;
                    FillRoundedRect(renderer, art, 10, Lighten(fill, noCover ? 0.04f : 0.04f + pulse / 900.0f));
                    if (logo) {
                        // The site's logo, whole and centred, a little faded: "no cover art".
                        int lw = 0, lh = 0;
                        SDL_QueryTexture(logo, nullptr, nullptr, &lw, &lh);
                        int maxW = art.w * 3 / 4, maxH = art.h / 2;
                        if (lw > 0 && lh > 0) {
                            float scale = std::min((float)maxW / lw, (float)maxH / lh);
                            SDL_Rect dst{0, 0, (int)(lw * scale), (int)(lh * scale)};
                            dst.x = art.x + (art.w - dst.w) / 2;
                            dst.y = art.y + (art.h - dst.h) / 2;
                            SDL_SetTextureAlphaMod(logo, 170);
                            SDL_RenderCopy(renderer, logo, nullptr, &dst);
                        }
                    } else if (!noCover) {
                        DrawSpinner(renderer, art.x + art.w / 2, art.y + art.h / 2, 12, WithAlpha(t.textSecondary, 160));
                    }
                }
                MaskCorners(renderer, art, 10, fill);

                TTF_Font* tf = sel ? titleFontBold : titleFont;
                if (!items[index].site.empty()) {
                    // Global result: one title line + "Console · Site"
                    int ty = art.y + art.h + 8;
                    DrawText(renderer, tf, Ellipsize(tf, label, art.w), art.x + 2, ty, sel ? t.textPrimary : t.textSecondary);
                    TTF_Font* mf = GetFont(14);
                    std::string meta = items[index].consoleName + "  ·  " + items[index].siteBadge();
                    DrawText(renderer, mf, Ellipsize(mf, meta, art.w), art.x + 2, ty + 24, WithAlpha(t.textSecondary, 200));
                    continue;
                }
                std::vector<std::string> lines = WrapText(tf, label, art.w);
                if (lines.size() > 2) {
                    std::string rest = lines[1];
                    for (size_t i = 2; i < lines.size(); ++i) rest += " " + lines[i];
                    lines.resize(2);
                    lines[1] = rest;
                }
                int ty = art.y + art.h + 8;
                for (auto& l : lines) {
                    DrawText(renderer, tf, Ellipsize(tf, l, art.w), art.x + 2, ty, sel ? t.textPrimary : t.textSecondary);
                    ty += 22;
                }
            } else {
                std::string name, count;
                SplitTrailingCount(label, name, count);
                if (!items[index].site.empty()) {
                    // Global result (compact list while typing)
                    TTF_Font* nf = sel ? GetFont(17, true) : GetFont(17);
                    TTF_Font* mf = GetFont(13);
                    TTF_Font* pf = GetFont(13, true);
                    const int pad = 16;
                    int pillW = PillWidth(pf, items[index].siteBadge(), 9);
                    if (sel) FillRoundedRect(renderer, SDL_Rect{card.x + 7, card.y + 12, 4, card.h - 24}, 2, t.accentPrimary);
                    int maxW = card.w - 2 * pad - pillW - 10;
                    DrawText(renderer, nf, Ellipsize(nf, label, maxW), card.x + pad, card.y + 9, sel ? t.textPrimary : Mix(t.textSecondary, t.textPrimary, 0.45f));
                    DrawText(renderer, mf, Ellipsize(mf, items[index].consoleName, maxW), card.x + pad, card.y + 33, WithAlpha(t.textSecondary, 200));
                    DrawPill(renderer, pf, items[index].siteBadge(), card.x + card.w - pad - pillW, card.y + (card.h - 22) / 2,
                             WithAlpha(t.textPrimary, 16), t.textSecondary, 9, 22);
                    continue;
                }
                TTF_Font* nf = sel ? GetFont(18, true) : GetFont(18);
                TTF_Font* cf = GetFont(14, true);
                int pad = 18;
                int countW = count.empty() ? 0 : PillWidth(cf, count, 10) + 12;
                // accent bar on the selected row
                if (sel) FillRoundedRect(renderer, SDL_Rect{card.x + 8, card.y + 14, 4, card.h - 28}, 2, t.accentPrimary);
                int textX = card.x + pad;
                if (consoleIcons_) {
                    if (SDL_Texture* icon = consoleIcon(renderer, items[index])) {
                        const int is = std::min(36, card.h - 20);
                        const SDL_Color c = sel ? t.accentPrimary : Mix(t.textSecondary, t.textPrimary, 0.3f);
                        SDL_SetTextureColorMod(icon, c.r, c.g, c.b);
                        SDL_Rect dst{card.x + pad + 2, card.y + (card.h - is) / 2, is, is};
                        SDL_RenderCopy(renderer, icon, nullptr, &dst);
                    }
                    textX += std::min(36, card.h - 20) + 14;
                }
                std::string shown = Ellipsize(nf, name, card.x + card.w - pad - countW - textX);
                DrawText(renderer, nf, shown, textX, card.y + (card.h - TextHeight(nf)) / 2, sel ? t.textPrimary : Mix(t.textSecondary, t.textPrimary, 0.45f));
                if (!count.empty()) {
                    int pw = PillWidth(cf, count, 10);
                    DrawPill(renderer, cf, count, card.x + card.w - pad - pw, card.y + (card.h - 24) / 2,
                             sel ? WithAlpha(t.accentPrimary, 60) : WithAlpha(t.textPrimary, 16),
                             sel ? t.textHighlight : t.textSecondary, 10, 24);
                }
            }
        }
    }
    SDL_RenderSetClipRect(renderer, nullptr);
    // Soft edges where rows scroll under the header / footer.
    if (scrollPos > 0.01f) DrawEdgeFade(renderer, contentTop - 16, 22, false);
    if (scrollPos < maxScroll - 0.01f) DrawEdgeFade(renderer, contentBottom - 26, 34, true);

    // ---- Empty state ---------------------------------------------------------------
    if (items.empty()) {
        int cy = (contentTop + contentBottom) / 2;
        std::string head = global ? global->emptyTitle() : searchGames_ ? "No games match"
                         : searchBar_ ? "No consoles match" : "Nothing here";
        std::string sub = global ? global->emptyHint() : searchGames_ ? "Try other words, or Search on the home screen for live results."
                        : searchBar_ ? "Try another name, like \"snes\" or \"game boy\"." : "Try another search or filter.";
        if (global && global->liveRunning()) DrawSpinner(renderer, SCREEN_W / 2, cy - 58, 16, t.accentPrimary);
        RenderTextCentered(renderer, GetFont(24, true), head, SCREEN_W / 2, cy - 16, Color(t.textPrimary));
        RenderTextCentered(renderer, GetFont(18), sub, SCREEN_W / 2, cy + 18, Color(t.textSecondary));
    }

    // ---- Scrollbar ---------------------------------------------------------------------
    if (totalRows > visibleRows) {
        int barH = contentBottom - contentTop;   // the whole list area, not just the whole rows in it
        float pos = maxScroll > 0.0f ? scrollPos / maxScroll : 0.0f;
        DrawScrollbar(renderer, SCREEN_W - 22, contentTop, barH, visibleRowsF / totalRows, pos);
        if (!(global && global->mode() == GlobalSearchController::Mode::Filters) && !(filterForm && filterForm->visible()))
            Touch::AddScrollbar(SDL_Rect{SCREEN_W - 23, contentTop, 8, barH});
    }

    bool modalVisible = filterForm && filterForm->visible();

    // ---- Footer (the modal draws its own hints) -----------------------------------
    if (global) {
        if (!global->compact() && global->mode() != GlobalSearchController::Mode::Filters) {
            std::string status = items.empty() ? global->footerStatus()
                                               : std::to_string(selectedIndex + 1) + " / " + std::to_string(items.size()) + "  ·  " + global->footerStatus();
            DrawFooterStatus(renderer, status, global->liveRunning());
            DrawHints(renderer, global->hints());
        }
    } else if (modalVisible || searchTyping) {
        // skip (the keyboard covers the footer)
    } else if (loadingMore) {
        DrawFooterStatus(renderer, "Loading more…", true);
    } else if (!items.empty()) {
        DrawFooterStatus(renderer, std::to_string(selectedIndex + 1) + " / " + std::to_string(items.size()) +
                                   (sourceNote.empty() || filterActive ? "" : "  ·  " + sourceNote));  // filter results come from the site
    }
    if (!modalVisible && !global && !searchTyping) {
        std::vector<Hint> hints = {{"DPAD", "Navigate"}};
        if (pagination.totalPages > 1) hints.push_back({"LR", "Page"});
        if (searchBar_ ? !TouchMode() : (filterForm && title != "Consoles")) hints.push_back({"Y", "Search"});   // touch: tap the field
        hints.push_back({"A", "Open"});
        hints.push_back({"B", "Back"});
        DrawHints(renderer, hints);
    }

    // ---- Global search bar + keyboard / filters -------------------------------------
    if (global) {
        global->renderBar(renderer, HEADER_H + 2);
        global->renderOverlay(renderer);
    }

    // ---- Console search field + its keyboard ------------------------------------------
    if (searchBar_) {
        searchBar_->renderBar(renderer, HEADER_H + 2);
        searchBar_->renderKeyboard(renderer);
    }

    // ---- Search & filter dialog ------------------------------------------------------
    if (modalVisible) filterForm->render(renderer);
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
    // Remember previous size and selection
    size_t prevSize = items.size();

    // Append new items and textures
    items.insert(items.end(), newItems.begin(), newItems.end());
    applyArt(prevSize);
    textures.resize(items.size(), nullptr);
    pagination = newPagination;

    (void)prevSize;   // the view stays where it is; the new rows appear below
    // Clamp selectedIndex to last real item
    if (selectedIndex >= (int)items.size()) selectedIndex = (int)items.size() - 1;
}

// --- Scrolling ------------------------------------------------------------------------------
// D-pad: ease the view so the selected row sits in the middle.
void ListScreen::centerOnSelection() {
    if (currentGridColumns <= 0 || items.empty()) return;
    float row = (float)(selectedIndex / currentGridColumns);
    scrollTarget = std::max(0.0f, std::min(row - (visibleRowsF - 1.0f) / 2.0f, maxScroll));
}

// Stick / finger scrolling: the selection follows into the visible rows.
void ListScreen::keepSelectionVisible() {
    if (currentGridColumns <= 0 || items.empty()) return;
    int col = selectedIndex % currentGridColumns;
    int row = selectedIndex / currentGridColumns;
    int first = (int)std::ceil(scrollPos - 0.2f);
    int last = std::max(first, (int)std::floor(scrollPos + visibleRowsF - 0.8f));
    int target = std::min(std::max(row, first), last);
    if (target != row) selectedIndex = std::min((int)items.size() - 1, target * currentGridColumns + col);
}

void ListScreen::scrollRows(float rows) {
    scrollPos = std::max(0.0f, std::min(scrollPos + rows, maxScroll));
    scrollTarget = scrollPos;
    keepSelectionVisible();
    // At the bottom: load the next page (it appears below).
    if (rows > 0 && scrollPos >= maxScroll - 0.01f && pagination.totalPages > 1 &&
        pagination.currentPage < pagination.totalPages && onPageChange && !loadingMore) {
        requestPage(pagination.currentPage + 1);
    }
}

bool ListScreen::scrollToFraction(float fraction) {
    if (filterForm && filterForm->visible()) return false;
    if (global && global->mode() == GlobalSearchController::Mode::Filters) return false;
    fraction = std::max(0.0f, std::min(1.0f, fraction));
    scrollRows(fraction * maxScroll - scrollPos);
    return true;
}

bool ListScreen::scrollBy(int dyPixels) {
    if (filterForm && filterForm->visible()) return false;
    // Filter panel up: drags step through its dropdown (D-pad), not the grid behind.
    if (global && global->mode() == GlobalSearchController::Mode::Filters) return false;
    scrollRows(-(float)dyPixels / rowStepPx);
    return true;
}

// Analog stick: smooth scrolling, faster the further it's pushed (all OSes).
void ListScreen::updateAnalogScroll() {
    Uint32 now = SDL_GetTicks();
    float dt = lastStickTick ? std::min(0.1f, (now - lastStickTick) / 1000.0f) : 0.0f;
    lastStickTick = now;
    if (filterForm && filterForm->visible()) return;
    float amount = StickScrollAmount(FirstController());
    if (amount != 0.0f) scrollRows(amount * 16.0f * dt);   // up to 16 rows per second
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

void ListScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (global && global->tap(id)) return;
    // A game tapped while the keyboard is up: close it, then open the game.
    if (global && global->compact()) global->finishTyping();
    if (searchBar_) searchBar_->finishTyping();
    if (filterForm && filterForm->visible()) { filterForm->tap(id); return; }
    if (id < 0 || id >= (int)items.size()) return;
    selectedIndex = id;
    sendA(*this, menuSystem);
}

void ListScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (global && global->handleInput(e)) return;
    if (searchBar_ && searchBar_->handleInput(e)) {
        if (searchBar_->changed()) applySearch();
        return;
    }
    // Search & filter dialog: gets all input while open; Y opens it on game lists.
    if (filterForm && filterForm->visible()) { filterForm->handleInput(e); return; }
    if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_Y) {
        bool isConsoleMenu = title == "Consoles";
        if (!isConsoleMenu && filterForm) filterForm->show(true);
        return;
    }
    int currentRow, currentCol;
    getGridPosition(selectedIndex, currentGridColumns, currentRow, currentCol);
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e.cbutton.button) {
            case BUTTON_DPAD_UP:
                if (selectedIndex - currentGridColumns >= 0) {
                    selectedIndex -= currentGridColumns;
                    if (moveSound) { Mix_PlayChannel(-1, moveSound, 0); }
                    centerOnSelection();
                } else if (global || searchBar_) {   // top row: onto the search field
                    if (global) global->focusBar();
                    else searchBar_->focus();
                    if (moveSound) { Mix_PlayChannel(-1, moveSound, 0); }
                    scrollTarget = 0.0f;
                }
                break;
            case BUTTON_DPAD_DOWN:
                if (selectedIndex + currentGridColumns < items.size()) {
                    selectedIndex += currentGridColumns;
                    if (moveSound) { Mix_PlayChannel(-1, moveSound, 0); }
                    centerOnSelection();
                } else if (pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages && onPageChange) {
                    if (!loadingMore) requestPage(pagination.currentPage + 1);
                }
                break;
            case BUTTON_DPAD_LEFT:
                if (selectedIndex % currentGridColumns > 0) {
                    selectedIndex--;
                    if (moveSound) { Mix_PlayChannel(-1, moveSound, 0); }
                }
                break;
            case BUTTON_DPAD_RIGHT:
                if (selectedIndex % currentGridColumns < currentGridColumns - 1 && selectedIndex + 1 < items.size()) {
                    selectedIndex++;
                    if (moveSound) { Mix_PlayChannel(-1, moveSound, 0); }
                }
                break;
            case BUTTON_LEFTSHOULDER:
                if (pagination.totalPages > 1 && pagination.currentPage > 1) {
                    int targetPage = pagination.currentPage - 1;
                    if (targetPage < 1) break;
                    {
                        if (!scraper) return;
                        auto result = filterActive ? scraper->filterGames(consoleUrl, filterSearch, filterChoices, targetPage)
                                                   : scraper->fetchGames(pagination.baseUrl, targetPage);
                        items = result.first; pagination = result.second; applyArt(0);
                        selectedIndex = 0; scrollPos = scrollTarget = 0.0f; textures.clear(); textures.resize(items.size(), nullptr);
                    }
                    return;
                }
                break;
            case BUTTON_RIGHTSHOULDER:
                if (pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages && onPageChange) {
                    int itemsPerPage = currentGridColumns * currentVisibleRows;
                    int newIndex = (pagination.currentPage) * itemsPerPage;
                    if (newIndex >= items.size()) newIndex = items.size() - 1;
                    selectedIndex = newIndex;
                    centerOnSelection();
                    if (!loadingMore) requestPage(pagination.currentPage + 1);
                }
                break;
            case BUTTON_B: // B = Go back
                menuSystem.popScreen();
                break;
            case BUTTON_A: // A = Select
                {
                    int index = selectedIndex;
                    if (index >= 0 && index < items.size()) {
                        if (onItemSelected1) onItemSelected1(items[index]);
                        if (onItemSelected2) onItemSelected2(items[index], index);
                    }
                }
                break;
        }

    }
}