#pragma once
#include "../../../ui/Sheet.h"
#include <SDL2/SDL.h>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../../catalog/include/Catalog.h"
#include "../../../model/ListItem.h"
#include "../../../utils/include/UiUtils.h"
#include "../../screenListing/include/OnscreenKeyboard.h"
#include "../../screenListing/include/SearchBar.h"
#include "../SearchGroups.h"

// A merged catalog result as a list item: the shown listing opens, "N sites" badge.
ListItem GlobalResultItem(const Catalog::GlobalResult& r);

// Drives the global "Search all sites" screen (a ListScreen in global mode).
//
//   Typing   - on-screen keyboard at the bottom (above the footer); results update on every
//              key press in compact rows above it.
//   Browsing - keyboard closed; the console chips ("All consoles", "GBA · 6", ...) under the
//              field, and the results of the chosen console as rows (cover, title, console,
//              size, sites).
//   Filters  - sheet with Console / Site / Sort and "Search sites live". A console chosen there
//              searches that console only (also with nothing typed: every game of it); the
//              chips are hidden then (one console).
//
// Results come from the catalog (instant, offline). "Search sites live" asks every ROM site
// directly instead (slower, but always current); its results arrive site by site, and the
// chips, counts and rows follow as they do (the chosen chip stays chosen, the hosting screen
// keeps the focus on the same game: SearchGroups::RefocusIndex).
class GlobalSearchController {
public:
    enum class Mode { Typing, Browsing, Filters };
    // Where the controller's focus is while browsing (Results: the hosting screen's list).
    enum class Focus { Results, Field, FiltersButton, Chips };
    // The results to show; update: the same query's results grown (a site answered a live
    // search), so the view may stay where it is.
    using ApplyFn = std::function<void(const std::vector<ListItem>&, bool update)>;

    explicit GlobalSearchController(ApplyFn apply);

    void start();                 // open in Typing mode
    void update();                // call every frame: picks up live search progress
    bool handleInput(const SDL_Event& e);  // true if consumed
    // Taps on the chips, the Filters button and the filter panel (ids registered while
    // drawing); true if consumed.
    bool tap(int id);
    static constexpr int kTapBase = 2000000;   // ids from kTapBase up are the controller's
    // A sideways finger drag (+ = right): scrolls the chips when they don't fit. True if taken.
    bool dragChips(int dx);
    // A vertical drag / a finger on the scrollbar while the Filters sheet's list of options is
    // open: scrolls that list. False otherwise (the hosting screen scrolls its own).
    bool scrollBy(int dyPixels);
    bool scrollToFraction(float fraction);

    Mode mode() const { return mode_; }
    bool compact() const { return mode_ == Mode::Typing; }
    // A game tapped while typing: put the keyboard away (system keyboard too).
    void finishTyping();
    // Controller: Up from the top row of results moves onto the chips (or the field).
    void focusUp();
    bool barFocused() const { return mode_ == Mode::Browsing && focus_ != Focus::Results; }
    // The chip row shows while browsing results (or with a console chosen).
    bool showChips() const;

    // Layout: the field's height, the chip row's, and the keyboard's top while typing. The
    // keyboard sits above the footer (its hints, and the portrait tab bar).
    int barHeight() const;
    int chipsHeight() const;
    int keyboardTop() const;

    // Text for the hosting screen
    std::string title() const;
    std::string emptyTitle() const;
    std::string emptyHint() const;
    std::string footerStatus() const;
    bool liveRunning() const;
    std::vector<UiUtils::Hint> hints() const;

    // Drawing: the field and the Filters button across the content width at y; the chips in
    // `band` (clipped to it, scrolled to keep the cursor in view); the keyboard or the filter
    // sheet on top.
    void renderBar(SDL_Renderer* renderer, int y);
    void renderChips(SDL_Renderer* renderer, SDL_Rect band);
    void renderOverlay(SDL_Renderer* renderer);

    // The screenshot harness: these results for `text` (no catalog, no network), typing or
    // browsing, with `console` chosen (and the focus on the chips) when not "".
    void showFixture(const std::string& text, const std::vector<ListItem>& results, size_t sites, bool typing,
                     const std::string& console);
    // The screenshot harness: the Filters sheet open; "list": with the Console list open;
    // "scrolled": a long Console list, dragged down.
    void showFiltersFixture(const std::string& what);

private:
    struct LiveState {
        std::mutex mutex;
        bool running = false;
        bool ready = false;           // new progress since the last update()
        std::string query;
        int total = 0, done = 0;
        std::vector<std::string> failed;
        std::vector<Catalog::GlobalResult> results;
    };

    // The PC stores' whole-catalog search, beside the catalog's results: asked a moment after the
    // typing stops, on a worker (one at a time); the results stay for that text.
    struct StoreState {
        std::mutex mutex;
        bool running = false;
        bool ready = false;
        std::string query;
        std::vector<Catalog::GlobalResult> results;
    };

    void refresh();
    void startLive();
    void startStoreSearch();
    std::vector<Catalog::GlobalResult> storeResults() const;   // for the current text and filters
    bool ownedOnly() const { return ownedIdx_ > 0; }
    void applyResults(const std::vector<Catalog::GlobalResult>& results, bool live, bool update = false);
    void applyItems(std::vector<ListItem> items, size_t sites, bool update = false);
    void rebuildChips();
    void chooseChip(int index);
    void moveChipCursor(int index);
    bool filtersActive() const;
    std::string consoleKey() const;
    std::string site() const;
    void openFilters();
    void openPulldown();
    void choose(int shown);   // a row of the shown (filtered) options
    void closePulldown();
    std::vector<std::string> consoleOptions() const;
    std::vector<std::string> siteOptions() const;
    static const std::vector<std::string>& sortOptions();
    static const std::vector<std::string>& showOptions();

    ApplyFn apply_;
    Mode mode_ = Mode::Typing;
    std::string text_;
    bool keyboardOpen_ = true;
    OnscreenKeyboard keyboard_;
    Focus focus_ = Focus::Results;

    // Every result of the query, and the console chips over them.
    std::vector<ListItem> results_;
    size_t resultSites_ = 0;      // sites with any of them
    std::string console_;         // the chosen chip's console ("" = All consoles)
    std::vector<SearchGroups::Chip> chips_;
    int chipCursor_ = 0;
    float chipScroll_ = 0;
    int chipsViewW_ = 0;          // the chip row's last drawn width (for drags)
    bool revealChip_ = true;      // scroll the cursor (or the chosen chip) into view on the next draw

    std::vector<Catalog::ConsoleGroup> groups_;   // the catalog's consoles (the sheet's Console)
    std::vector<std::string> sites_;
    int consoleIdx_ = 0, siteIdx_ = 0, sortIdx_ = 0;
    int ownedIdx_ = 0;            // Show: 0 All games, 1 Owned games (PC store games the user owns)

    // Filters sheet
    int sheetFocus_ = 0;          // 0 console, 1 site, 2 sort, 3 show, 4 live search, 5 done
    bool pulldown_ = false;
    int pullIdx_ = 0;
    std::vector<std::string> pullOptions_;   // the options shown (filtered by pullSearch_)
    std::vector<std::string> pullAll_;       // every option of the open field
    std::vector<std::string> pullAlso_;      // other names of pullAll_[i] the search finds ("Game Boy" for GB)
    std::vector<int> pullMap_;               // pullOptions_[i] is pullAll_[pullMap_[i]]
    std::unique_ptr<SearchBar> pullSearch_;  // Console and Site: a field narrowing the list
    void filterPulldown();
    ui::SheetScroll pullScroll_;   // the open list's scroll
    bool sortSegmented_ = false;  // Sort's options fit side by side (Segmented; set while drawing)

    bool liveMode_ = false;
    std::string liveMessage_;
    std::vector<std::string> liveFailed_;
    int liveDone_ = 0, liveTotal_ = 0;
    std::shared_ptr<LiveState> live_ = std::make_shared<LiveState>();
    std::shared_ptr<StoreState> storeSearch_ = std::make_shared<StoreState>();
    std::string storeText_;           // the text the store results are for ("" = none yet)
    std::vector<Catalog::GlobalResult> storeFound_;
    Uint32 typedAt_ = 0;              // when the text last changed (the store search waits for a pause)
};
