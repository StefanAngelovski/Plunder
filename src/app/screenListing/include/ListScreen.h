#pragma once
#include <set>
#include <string>
#include <fstream>           
#include <iostream>   
#include <vector>
#include <functional>
#include <thread>
#include <mutex>
#include <queue>
#include <map>
#include <atomic>

// SDL
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>
#include <SDL2/SDL_image.h> 

// Other imports
#include "OnscreenKeyboard.h"
#include "../../globalSearch/include/GlobalSearchController.h"
#include <unordered_map>
#include "../../Screen.h"
#include "../../../model/ListItem.h"
#include "../../../model/PaginationInfo.h"
#include "../../../utils/include/HttpUtils.h"   
#include "../../../scraper/SiteScraper.h"
#include "FilterBar.h"
#include "SearchBar.h"
#include "../../../utils/include/StringUtils.h"
#include "../../../utils/include/UiUtils.h"
#include "../../menuApp/include/MenuSystem.h"
#include "../../ControllerButtons.h"
#include "../../loadingScreen/include/LoadingScreen.h"
#include "../../../model/GameDetails.h"
#include "../../../ui/Grid.h"
#include "../../../ui/InlineTrailerMath.h"

// A list of games (a console's games on a site, All Sites, a ROM pack's files, global search
// results): a ui::Grid of ui::Card covers under a ui::Header with a page pill. Above the grid
// (Up from the first row): the site's filter chips (FilterBar), and above them the controls
// row: the search field, the card size (S M L) and the cover shape (Portrait Square Wide).
// Drawing: ListScreenDraw.cpp.
class ListScreen : public Screen {
public:
    SDL_Renderer* renderer;
private:
    std::string title;
    std::vector<ListItem> items;
    std::vector<SDL_Texture*> textures;
    ui::Grid grid_;
    PaginationInfo pagination;
    std::function<void(int)> onPageChange;
    // The list's pages: the site page its first item is on, and how many items a page holds
    // (the first page's count), for the page pill and L / R.
    int firstPage_ = 1, perPage_ = 0;
    void resetPages();
    float stickCarry_ = 0.0f;     // sub-pixel stick scrolling left over from the last frame
    Uint32 lastStickTick = 0;

    // The controls row: focused (Up from the chips, or the first row), and the cursor in it
    // (GridModel slots). The filter chips' row: focused (Up from the first row).
    bool onControls_ = false;
    bool onChips_ = false;
    int controlsCursor_ = 0;
    bool hasControls() const { return !global; }
    bool hasSearchSlot() const { return (bool)searchBar_; }
    bool handleControls(const SDL_Event& e);
    void chooseSize(int option);
    void chooseShape(int option);
    void openSearch();            // the search field types
    void playMove();

    // Touch ids (cards are 0..n-1; FilterBar and GlobalSearchController have their own ranges).
    static constexpr int kTapControls = 3000000, kTapBack = kTapControls, kTapSize = kTapControls + 10,
                         kTapShape = kTapControls + 20;

    // Drawing (ListScreenDraw.cpp).
    SDL_Rect drawTop(SDL_Renderer* r);   // header, pill, controls row / search bar; returns the grid's area
    void drawControls(SDL_Renderer* r, int y, const std::string& pill, int& bottom);
    void drawItem(SDL_Renderer* r, int index, SDL_Rect box, bool focused, bool imageMode, const SDL_Rect& area);
    void drawResult(SDL_Renderer* r, const ListItem& it, SDL_Rect box, SDL_Texture* icon, const std::string& key,
                    bool focused, int touchId);
    void drawFooter(SDL_Renderer* r);
    void drawEmpty(SDL_Renderer* r, const SDL_Rect& area);
    bool imageMode() const;
    bool manySites() const;
    bool modalOpen() const { return filterBar_ && filterBar_->listOpen(); }   // a chip's list

    void loadTexture(SDL_Renderer* renderer, int index);

    // Trailers inside the focused Wide card (Android; ListScreenTrailer.cpp). The media lookup runs on
    // a thread and is cached per game; a card shows its trailer after focus has rested on it for 1 s.
    struct TrailerLookup {
        std::mutex mutex;
        struct Entry { bool done = false; std::string url, youtubeId; };
        std::map<std::string, Entry> byGame;   // "console key \t title"
        bool busy = false;                      // one lookup at a time
    };
    std::shared_ptr<TrailerLookup> trailers_ = std::make_shared<TrailerLookup>();
    ui::RestTracker rest_;
    bool focusedSeen_ = false;     // drawItem saw a focused card this frame (else the rest restarts)
    void trailerFrame(SDL_Renderer* r, int index, SDL_Rect box, bool withSub, const SDL_Rect& area);

    // Multithreaded image loading
    std::map<int, std::string> pendingDownloads; // index -> image URL
    struct ReadyImage { int index; std::string path; std::string url; };
    std::queue<ReadyImage> readyImages;           // finished downloads (url guards against stale indices)
    // Every texture created, by image URL: reused when the list is replaced
    // (search results) and freed in the destructor.
    std::unordered_map<std::string, SDL_Texture*> textureByUrl;
    std::mutex downloadMutex;
    std::atomic<bool> stopThreads{false};
    void startImageLoaderThreads(SDL_Renderer* renderer);
    void stopImageLoaderThreads();
    void updateTextures(SDL_Renderer* renderer);
    std::vector<std::thread> loaderThreads;
    void queueInitialDownloads();

    bool loadingMore = false;

    Mix_Chunk* moveSound = nullptr;

    // The site this list belongs to (null for global search), its filter chips (when it has
    // filters), and the last search / choices applied.
    std::shared_ptr<SiteScraper> scraper;
    std::unique_ptr<FilterBar> filterBar_;
    std::string filterSearch;
    std::vector<int> filterChoices;
    bool filterActive = false;            // the list currently shows filter results from the site
    // Global search across all sites (romSite == "Global")
    std::unique_ptr<GlobalSearchController> global;
    std::string sourceNote;
    std::string consoleUrl;               // console this list came from
    std::string artConsole_;              // device folder key for cover packs ("" = per item / none)
    void applyArt(size_t from);
    // Covers that couldn't be had (guarded by downloadMutex), and site logos
    // drawn in their place (by site id).
    std::set<std::string> failedImages;
    std::set<std::string> coversInFlight;   // being downloaded by a loader thread
    void queueCover(int index);
    std::map<std::string, SDL_Texture*> logoTextures;
    SDL_Texture* logoFor(SDL_Renderer* renderer, const std::string& site);
    // Search field in the controls row. A site's list (siteSearch_): searches the site when typing
    // is done (Done, or a tap elsewhere). All Sites game lists (searchGames_): searches the catalog
    // for the console's games as you type; the browsed list (browseItems_) comes back when the
    // field is cleared.
    std::unique_ptr<SearchBar> searchBar_;
    bool siteSearch_ = false;
    bool finishSiteSearch();   // the site searched for the field's new text; false: unchanged
    bool searchGames_ = false;
    std::string searchConsoleKey_;
    bool showingSearch_ = false;            // items are search results; browse list saved below
    std::vector<ListItem> browseItems_;
    PaginationInfo browsePagination_;
    int browseFirstPage_ = 1, browsePerPage_ = 0;
    void applySearch();

public:
    // Overload: support both callback signatures
    ListScreen(const std::string& title, const std::string& romSite, const std::vector<ListItem>& initialItems, SDL_Renderer* renderer,
               std::function<void(const ListItem&)> onSelect,
               std::function<void(int)> pageChangeCallback = nullptr,
               const PaginationInfo& paginationInfo = PaginationInfo());
    std::string romSite;
    ~ListScreen();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollToFraction(float fraction) override;
    bool scrollBy(int dyPixels) override;
    bool dragX(int dxPixels) override;

    int getSelectedIndex() const { return grid_.focused(); }
    SDL_Texture* getTextureAt(int idx) const { return (idx >= 0 && idx < (int)textures.size()) ? textures[idx] : nullptr; }
    // The screenshot harness: global search showing these results (GlobalSearchController::showFixture).
    void showSearchFixture(const std::string& text, const std::vector<ListItem>& results, size_t sites, bool typing,
                           const std::string& console);
    // The screenshot harness: the controls row focused.
    void focusControls();
    // The screenshot harness: the list as if the site's filter had searched for `search`.
    void showFiltered(const std::string& search);
    // The screenshot harness: sample filter chips ("" the chips focused, "typing" the search
    // field typing, "list" the Region chip's list open, "scrolled" that list dragged, "many"
    // more chips than fit, dragged), or global search's Filters sheet ("list": its Console list open).
    void showFiltersForScreenshot(const std::string& what);

    // Allow setting the item selected callbacks after construction
    std::function<void(const ListItem&)> onItemSelected1;
    std::function<void(const ListItem&, int)> onItemSelected2;

    // Tall grid mode for games listing
    bool tallGridMode = false;
    void setTallGridMode(bool tall) { tallGridMode = tall; }
    // All Sites game list: a "Search games" field over the catalog ("" = every console).
    void enableGameSearch(const std::string& consoleKey);
    // Game lists of one console: installed cover packs for it replace site covers.
    void setArtConsole(const std::string& folderKey);

    void updateAnalogScroll();

    void appendItems(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination);

    void setLoadingMore(bool loading) { loadingMore = loading; }
    // Showing the site's search / filter results: a page of the plain list arriving now is stale.
    bool showsFilterResults() const { return filterActive; }

    // Shown in the footer, e.g. "catalog updated 3 h ago".
    void setSourceNote(const std::string& note) { sourceNote = note; }

    PaginationInfo const& getPagination() const { return pagination; }
    
    // Get the current pagination base URL (for MenuApplication onPageChange callback)
    std::string getCurrentPaginationBaseUrl() const { return pagination.baseUrl; }

private:
    // Split out bulky constructor site-specific code for readability
    void runSiteFilter(const std::string& search, const std::vector<int>& choices);
    void runSitePaginate(int page);
    void requestPage(int page);
    void replaceItems(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination);
    void applyNewResult(const std::vector<ListItem>& newItems, const PaginationInfo& newPagination, bool replace = true);
};