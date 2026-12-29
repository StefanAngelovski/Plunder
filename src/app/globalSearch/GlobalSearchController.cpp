#include <algorithm>
#include <set>
#include <thread>

#include "include/GlobalSearchController.h"
#include "../../catalog/include/LiveSearch.h"
#include "../../scraper/Sites.h"
#include "../../scraper/Stores/include/StoreScraper.h"
#include "../../stores/StoreCatalog.h"
#include "../../stores/StoreLibrary.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Sheet.h"
#include "../../model/Consoles.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../ControllerButtons.h"

using namespace UiUtils;

namespace {
std::string withCommas(size_t n) {
    std::string s = std::to_string(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

bool hasText(const std::string& s) { return s.find_first_not_of(' ') != std::string::npos; }

// Tap ids (offsets from kTapBase): the filter panel, the Filters button, the chips.
constexpr int kTapOutside = 0, kTapPanel = 1, kTapField = 10, kTapLive = 20, kTapDone = 21, kTapClosePull = 22,
              kTapFiltersButton = 30, kTapSortOption = 40, kTapOption = 1000, kTapChip = 100000;

// Sheet fields: Console, Site, Sort; then the two buttons.
constexpr int kSheetFields = 4, kSheetLive = 4, kSheetDone = 5, kSheetItems = 6;

// A store game as a global result (one source: its store).
Catalog::GlobalResult storeResult(const Stores::StoreGame& g) {
    Catalog::GlobalResult r;
    r.title = g.title;
    r.consoleKey = "PC";
    r.consoleName = "PC";
    r.sources.push_back({g.title, Stores::StoreName(g.store), "PC", Stores::StoreLink(g), !g.coverPath.empty() ? g.coverPath : g.coverUrl});
    return r;
}
bool isOwnedStoreResult(const Catalog::GlobalResult& r) {
    if (r.sources.empty() || !Sites::IsStore(r.sources.front().site)) return false;
    Stores::StoreGame g;
    return Stores::Find(r.sources.front().url, g) && g.owned;
}
}  // namespace

GlobalSearchController::GlobalSearchController(ApplyFn apply) : apply_(std::move(apply)) {}

void GlobalSearchController::start() {
    groups_ = Catalog::ConsoleGroups();
    sites_ = Catalog::Sites();
    for (const auto& id : Sites::Ids())   // the PC stores (not in the catalog: searched live)
        if (Sites::IsStore(id) && std::find(sites_.begin(), sites_.end(), id) == sites_.end()) sites_.push_back(id);
    if (Stores::Supported() && Stores::Games().empty()) Stores::Refresh();
    mode_ = Mode::Typing;
    keyboardOpen_ = true;
    keyboard_.resetPosition(); keyboard_.resetCaret();
    refresh();
}

// ---- Options -----------------------------------------------------------------------

const std::vector<std::string>& GlobalSearchController::sortOptions() {
    static const std::vector<std::string> opts = {"Best match", "Title A-Z", "Title Z-A"};
    return opts;
}

const std::vector<std::string>& GlobalSearchController::showOptions() {
    static const std::vector<std::string> opts = {"All games", "Owned games"};
    return opts;
}

std::vector<std::string> GlobalSearchController::consoleOptions() const {
    std::vector<std::string> o = {"All consoles"};
    for (const auto& g : groups_) o.push_back(g.name + "  (" + withCommas(g.games) + ")");
    return o;
}

std::string GlobalSearchController::consoleKey() const {
    return consoleIdx_ > 0 && consoleIdx_ <= (int)groups_.size() ? groups_[consoleIdx_ - 1].key : "";
}

std::vector<std::string> GlobalSearchController::siteOptions() const {
    std::vector<std::string> o = {"All sites"};
    for (const auto& s : sites_) o.push_back(s);
    return o;
}

std::string GlobalSearchController::site() const {
    return siteIdx_ > 0 && siteIdx_ <= (int)sites_.size() ? sites_[siteIdx_ - 1] : "";
}

bool GlobalSearchController::filtersActive() const { return consoleIdx_ > 0 || siteIdx_ > 0 || ownedIdx_ > 0; }

// ---- Searching -----------------------------------------------------------------------

ListItem GlobalResultItem(const Catalog::GlobalResult& r) {
    const Catalog::Source& s = r.sources.front();
    ListItem it;
    it.label = r.title;
    it.imagePath = s.image;
    it.downloadUrl = s.url;
    it.site = s.site;
    it.console = s.consoleLabel;
    it.consoleName = r.consoleName.empty() ? Catalog::ConsoleNameFor(s.consoleLabel) : r.consoleName;
    std::vector<std::string> seen;
    for (const auto& x : r.sources)
        if (std::find(seen.begin(), seen.end(), x.site) == seen.end()) seen.push_back(x.site);
    it.siteCount = (int)seen.size();
    if (Sites::IsStore(s.site)) {   // a store game: Installed, Owned or its price
        Stores::StoreGame g;
        if (Stores::Find(s.url, g)) {
            it.owned = g.owned;
            it.size = g.installed ? "Installed" : g.owned ? "Owned" : g.price;
        }
    }
    return it;
}

void GlobalSearchController::applyResults(const std::vector<Catalog::GlobalResult>& results, bool live, bool update) {
    std::vector<ListItem> items;
    items.reserve(results.size());
    std::set<std::string> sites;
    for (const auto& r : results) {
        items.push_back(GlobalResultItem(r));
        for (const auto& s : r.sources) sites.insert(s.site);
    }
    liveMode_ = live;
    applyItems(std::move(items), sites.size(), update);
}

// New results: the chips follow (the chosen one stays), the list shows the chosen console's.
void GlobalSearchController::applyItems(std::vector<ListItem> items, size_t sites, bool update) {
    results_ = std::move(items);
    resultSites_ = sites;
    rebuildChips();
    if (focus_ == Focus::Chips && !showChips()) focus_ = Focus::Field;
    apply_(SearchGroups::OfConsole(results_, console_), update);
}

void GlobalSearchController::rebuildChips() {
    // The cursor stays on its console while the chips reorder; the row scrolls only when the
    // chosen chip moved (a finger's drag of the row is kept while results come in).
    const std::string at = chipCursor_ >= 0 && chipCursor_ < (int)chips_.size() ? chips_[chipCursor_].console : console_;
    const int selectedBefore = chips_.empty() ? -1 : SearchGroups::ChipIndex(chips_, console_);
    chips_ = SearchGroups::Chips(SearchGroups::GroupByConsole(results_), console_);
    chipCursor_ = SearchGroups::ChipIndex(chips_, at);
    if (SearchGroups::ChipIndex(chips_, console_) != selectedBefore) revealChip_ = true;
}

void GlobalSearchController::chooseChip(int index) {
    if (index < 0 || index >= (int)chips_.size()) return;
    console_ = chips_[index].console;
    chipCursor_ = index;
    rebuildChips();
    chipCursor_ = SearchGroups::ChipIndex(chips_, console_);
    revealChip_ = true;
    apply_(SearchGroups::OfConsole(results_, console_), false);
}

void GlobalSearchController::moveChipCursor(int index) {
    chipCursor_ = std::max(0, std::min(index, (int)chips_.size() - 1));
    revealChip_ = true;
}

void GlobalSearchController::refresh() {
    liveMessage_.clear();
    liveFailed_.clear();
    // Nothing typed and no filters: show nothing rather than every game.
    if (!hasText(text_) && !filtersActive()) { applyResults({}, false); return; }
    std::vector<Catalog::GlobalResult> results;
    // Owned games: the stores' games the user has, nothing from the ROM sites.
    const bool storeSite = site().empty() || Sites::IsStore(site());
    if (!ownedOnly() && (site().empty() || !Sites::IsStore(site()))) {
        Catalog::GlobalQuery q;
        q.text = text_;
        q.consoleKey = consoleKey();
        q.site = site();
        q.sort = (Catalog::SortOrder)sortIdx_;
        results = Catalog::GlobalSearch(q);
    }
    if (storeSite && (consoleKey().empty() || consoleKey() == "PC")) {
        std::vector<Catalog::GlobalResult> stores = storeResults();
        if (!stores.empty()) {
            for (auto& r : stores) results.push_back(std::move(r));
            if (sortIdx_ == (int)Catalog::SortOrder::BestMatch) results = Catalog::Rank(results, text_);
            else {
                const bool az = sortIdx_ == (int)Catalog::SortOrder::TitleAZ;
                std::stable_sort(results.begin(), results.end(), [az](const Catalog::GlobalResult& a, const Catalog::GlobalResult& b) {
                    return az ? Catalog::CleanTitle(a.title) < Catalog::CleanTitle(b.title) : Catalog::CleanTitle(b.title) < Catalog::CleanTitle(a.title);
                });
            }
        }
    }
    applyResults(results, false);
}

// The stores' part of the results: the user's games matching the text at once, then (once the
// stores have answered for this text) their whole catalogs with the user's state matched in.
std::vector<Catalog::GlobalResult> GlobalSearchController::storeResults() const {
    if (!Stores::Supported()) return {};
    const std::string only = Sites::IsStore(site()) ? StoreScraper::StoreOf(site()) : "";
    std::vector<Catalog::GlobalResult> out;
    if (ownedOnly() || storeText_ != text_ || !hasText(text_)) {
        if (!hasText(text_) && !ownedOnly()) return out;
        const auto mine = Stores::LibraryMatches(Stores::Games(), only, text_);
        Stores::Remember(mine);
        for (const auto& g : mine) out.push_back(storeResult(g));
        return out;
    }
    for (const auto& r : storeFound_)
        if (only.empty() || r.sources.front().site == site()) out.push_back(r);
    return out;
}

void GlobalSearchController::startStoreSearch() {
    if (!Stores::Supported() || !hasText(text_) || ownedOnly()) return;
    std::shared_ptr<StoreState> state = storeSearch_;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->running) return;
        state->running = true;
        state->ready = false;
        state->query = text_;
    }
    const std::string query = text_;
    std::thread([state, query]() {
        // Every searchable store at once; the user's games of the rest (EA, Ubisoft) by title.
        std::vector<std::thread> asks;
        std::mutex m;
        std::vector<Catalog::GlobalResult> all;
        const auto library = Stores::Games();
        for (const auto& store : Stores::CatalogStores()) {
            asks.emplace_back([&, store]() {
                const auto mine = Stores::LibraryMatches(library, store, query);
                std::vector<Stores::StoreGame> games =
                    Stores::CatalogSearchable(store) ? Stores::WithLibrary(Stores::SearchCatalog(store, query), mine) : mine;
                Stores::Remember(games);
                std::lock_guard<std::mutex> l(m);
                for (const auto& g : games) all.push_back(storeResult(g));
            });
        }
        for (auto& t : asks) t.join();
        std::lock_guard<std::mutex> lock(state->mutex);
        state->results = std::move(all);
        state->running = false;
        state->ready = true;
    }).detach();
}

void GlobalSearchController::startLive() {
    if (!hasText(text_)) {
        liveMessage_ = "Type something first, then search the sites live.";
        return;
    }
    std::shared_ptr<LiveState> state = live_;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->running) return;
        state->running = true;
        state->ready = false;
        state->query = text_;
        state->total = state->done = 0;
        state->failed.clear();
        state->results.clear();
    }
    liveMessage_.clear();
    liveFailed_.clear();
    liveDone_ = liveTotal_ = 0;
    std::string query = text_;
    std::thread([state, query]() {
        LiveSearch::SearchAllSites(query, [state](const LiveSearch::Progress& p) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->total = p.total;
            state->done = p.done;
            state->failed = p.failed;
            state->results = p.results;
            state->ready = true;
        });
        std::lock_guard<std::mutex> lock(state->mutex);
        state->running = false;
        state->ready = true;
    }).detach();
}

bool GlobalSearchController::liveRunning() const {
    std::lock_guard<std::mutex> lock(live_->mutex);
    return live_->running;
}

// Live progress: each site that answers adds its results (the list, chips and counts follow).
void GlobalSearchController::update() {
    // The store search: once the stores answered for the current text, the results grow; a
    // pause in the typing asks them for the new text.
    {
        bool apply = false;
        {
            std::lock_guard<std::mutex> lock(storeSearch_->mutex);
            if (storeSearch_->ready) {
                storeSearch_->ready = false;
                if (storeSearch_->query == text_) {
                    storeText_ = text_;
                    storeFound_ = storeSearch_->results;
                    apply = true;
                }
            }
        }
        if (apply && !liveMode_) refresh();
        if (!liveMode_ && hasText(text_) && storeText_ != text_ && SDL_GetTicks() - typedAt_ > 600) {
            bool running;
            {
                std::lock_guard<std::mutex> lock(storeSearch_->mutex);
                running = storeSearch_->running;
            }
            if (!running) startStoreSearch();
        }
    }
    std::vector<Catalog::GlobalResult> results;
    bool finished;
    {
        std::lock_guard<std::mutex> lock(live_->mutex);
        if (!live_->ready) return;
        live_->ready = false;
        if (live_->query != text_) return;   // user typed something else meanwhile
        results = live_->results;
        liveDone_ = live_->done;
        liveTotal_ = live_->total;
        liveFailed_ = live_->failed;
        finished = !live_->running;
    }
    // Respect the console / site filters for live results too.
    std::vector<Catalog::GlobalResult> kept;
    for (auto& r : results) {
        if (!consoleKey().empty() && r.consoleKey != consoleKey()) continue;
        if (!site().empty() && r.sources.front().site != site()) continue;
        if (ownedOnly() && !isOwnedStoreResult(r)) continue;
        kept.push_back(std::move(r));
    }
    // The catalog's results stay until the sites have some (or have all answered).
    if (!finished && kept.empty()) return;
    if (finished && kept.empty()) liveMessage_ = "The sites returned no matches either.";
    applyResults(kept, true, liveMode_);   // live already: the same search grown
}

// ---- Input -----------------------------------------------------------------------------

void GlobalSearchController::openFilters() {
    focus_ = Focus::Results;
    mode_ = Mode::Filters;
    sheetFocus_ = 0;
    closePulldown();
}

void GlobalSearchController::openPulldown() {
    if (sheetFocus_ == 0) { pullAll_ = consoleOptions(); pullIdx_ = consoleIdx_; }
    else if (sheetFocus_ == 1) { pullAll_ = siteOptions(); pullIdx_ = siteIdx_; }
    else if (sheetFocus_ == 3) { pullAll_ = showOptions(); pullIdx_ = ownedIdx_; }
    else { pullAll_ = sortOptions(); pullIdx_ = sortIdx_; }
    // Console and Site: a search field over the list (Y, or tap it).
    if (sheetFocus_ == 0 || sheetFocus_ == 1) pullSearch_ = std::make_unique<SearchBar>(sheetFocus_ == 0 ? "Search consoles" : "Search sites");
    else pullSearch_.reset();
    pullAlso_.clear();
    if (sheetFocus_ == 0) {
        pullAlso_.push_back("");
        for (const auto& g : groups_) {
            std::string full;
            for (const auto& c : AllConsoles())
                if (c.id == g.key) full = c.name;
            pullAlso_.push_back(full);
        }
    }
    pullMap_.clear();
    for (int i = 0; i < (int)pullAll_.size(); ++i) pullMap_.push_back(i);
    pullOptions_ = pullAll_;
    pulldown_ = true;
    pullScroll_.reset();
}

// The typed text changed: show the options that match, the cursor on the first match.
void GlobalSearchController::filterPulldown() {
    pullMap_ = SearchGroups::FilterOptions(pullAll_, pullSearch_ ? pullSearch_->text() : "", pullAlso_);
    pullOptions_.clear();
    for (int i : pullMap_) pullOptions_.push_back(pullAll_[i]);
    pullIdx_ = pullMap_.size() > 1 && pullSearch_ && pullSearch_->hasText() ? 1 : 0;
    pullScroll_.reset();
}

void GlobalSearchController::closePulldown() {
    if (pullSearch_) pullSearch_->finishTyping();
    pullSearch_.reset();
    pulldown_ = false;
}

// A choice in the sheet's pull-down. A console there replaces the chips' choice (the results
// are that console's only).
void GlobalSearchController::choose(int shown) {
    if (shown < 0 || shown >= (int)pullMap_.size()) return;
    const int option = pullMap_[shown];   // the shown row's place in the whole list
    if (sheetFocus_ == 0) {
        consoleIdx_ = option;
        if (consoleIdx_ > 0) console_.clear();
    } else if (sheetFocus_ == 1) siteIdx_ = option;
    else if (sheetFocus_ == 3) ownedIdx_ = option;
    else sortIdx_ = option;
    closePulldown();
    refresh();
}

bool GlobalSearchController::showChips() const {
    if (consoleIdx_ > 0) return false;   // one console, chosen in Filters
    if (mode_ == Mode::Filters && !keyboardOpen_) return !results_.empty() || !console_.empty();
    if (mode_ == Mode::Browsing) return !results_.empty() || !console_.empty();
    return !console_.empty();   // typing: only to show a chosen console
}

void GlobalSearchController::focusUp() { focus_ = showChips() ? Focus::Chips : Focus::Field; revealChip_ = true; }

bool GlobalSearchController::handleInput(const SDL_Event& e) {
    if (mode_ == Mode::Filters && pulldown_ && pullSearch_ && pullSearch_->typing()) {
        pullSearch_->handleInput(e);   // every event (Android's keyboard sends text, not buttons)
        if (pullSearch_->changed()) filterPulldown();
        return true;
    }
    if (mode_ == Mode::Typing) {
        // Every event goes to the keyboard: on Android, typed text arrives as
        // text-input / key events, not gamepad buttons.
        if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_Y) { openFilters(); return true; }
        std::string before = text_;
        bool open = true;
        keyboard_.handleInput(e, text_, open);
        if (text_ != before) { typedAt_ = SDL_GetTicks(); liveMode_ = false; refresh(); }
        if (!open) { mode_ = Mode::Browsing; keyboardOpen_ = false; focus_ = Focus::Results; }
        return true;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return mode_ != Mode::Browsing;  // swallow other events while overlays are up
    const Uint8 b = e.cbutton.button;

    if (mode_ == Mode::Filters) {
        if (pulldown_) {
            const int n = std::max(1, (int)pullOptions_.size());
            if (b == BUTTON_DPAD_DOWN) pullIdx_ = (pullIdx_ + 1) % n;
            else if (b == BUTTON_DPAD_UP) pullIdx_ = (pullIdx_ + n - 1) % n;
            else if (b == BUTTON_RIGHTSHOULDER) pullIdx_ = std::min(n - 1, pullIdx_ + 8);
            else if (b == BUTTON_LEFTSHOULDER) pullIdx_ = std::max(0, pullIdx_ - 8);
            else if (b == BUTTON_A) choose(pullIdx_);
            else if (b == BUTTON_B) closePulldown();
            else if (b == BUTTON_Y && pullSearch_) pullSearch_->startTyping();
            pullScroll_.reveal = true;   // the cursor moved: into view
            return true;
        }
        const bool onSort = sheetFocus_ == 2 && sortSegmented_;   // Sort's options side by side
        const int sorts = (int)sortOptions().size();
        if (b == BUTTON_DPAD_DOWN) sheetFocus_ = (sheetFocus_ + 1) % kSheetItems;
        else if (b == BUTTON_DPAD_UP) sheetFocus_ = (sheetFocus_ + kSheetItems - 1) % kSheetItems;
        else if (onSort && (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT)) {
            const int to = std::max(0, std::min(sorts - 1, sortIdx_ + (b == BUTTON_DPAD_RIGHT ? 1 : -1)));
            if (to != sortIdx_) { sortIdx_ = to; refresh(); }
        } else if (b == BUTTON_DPAD_LEFT && sheetFocus_ == kSheetDone) sheetFocus_ = kSheetLive;
        else if (b == BUTTON_DPAD_RIGHT && sheetFocus_ == kSheetLive) sheetFocus_ = kSheetDone;
        else if (b == BUTTON_A) {
            if (onSort) { sortIdx_ = (sortIdx_ + 1) % sorts; refresh(); }
            else if (sheetFocus_ < kSheetFields) openPulldown();
            else if (sheetFocus_ == kSheetLive) { startLive(); mode_ = Mode::Browsing; keyboardOpen_ = false; }
            else mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing;
        } else if (b == BUTTON_B || b == BUTTON_X) {
            mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing;
        }
        return true;
    }

    // Browsing. Y types, X opens the filters, L / R step through the console chips, from anywhere.
    if (b == BUTTON_Y) { focus_ = Focus::Results; mode_ = Mode::Typing; keyboardOpen_ = true; keyboard_.resetPosition(); keyboard_.resetCaret(); return true; }
    if (b == BUTTON_X) { openFilters(); return true; }
    if ((b == BUTTON_LEFTSHOULDER || b == BUTTON_RIGHTSHOULDER) && showChips()) {
        const int at = SearchGroups::ChipIndex(chips_, console_);
        chooseChip(ui::MenuStep(at, (int)chips_.size(), b == BUTTON_LEFTSHOULDER ? -1 : 1));
        return true;
    }
    const Focus below = showChips() ? Focus::Chips : Focus::Results;
    switch (focus_) {
        case Focus::Results:
            return false;   // the hosting screen's list
        case Focus::Chips:
            if (b == BUTTON_DPAD_LEFT) moveChipCursor(chipCursor_ - 1);
            else if (b == BUTTON_DPAD_RIGHT) moveChipCursor(chipCursor_ + 1);
            else if (b == BUTTON_DPAD_UP) focus_ = Focus::Field;
            else if (b == BUTTON_DPAD_DOWN || b == BUTTON_B) focus_ = Focus::Results;
            else if (b == BUTTON_A) chooseChip(chipCursor_);
            else return false;
            return true;
        case Focus::Field:
        case Focus::FiltersButton:
            if (b == BUTTON_DPAD_DOWN) focus_ = below;
            else if (b == BUTTON_B) focus_ = Focus::Results;
            else if (b == BUTTON_DPAD_RIGHT) focus_ = Focus::FiltersButton;
            else if (b == BUTTON_DPAD_LEFT) focus_ = Focus::Field;
            else if (b == BUTTON_A) {
                if (focus_ == Focus::Field) { focus_ = Focus::Results; mode_ = Mode::Typing; keyboardOpen_ = true; keyboard_.resetPosition(); keyboard_.resetCaret(); }
                else openFilters();
            } else if (b != BUTTON_DPAD_UP) return false;
            if (focus_ == Focus::Chips) revealChip_ = true;
            return true;
    }
    return false;
}

void GlobalSearchController::finishTyping() {
    if (mode_ != Mode::Typing) return;
    mode_ = Mode::Browsing;
    keyboardOpen_ = false;
    focus_ = Focus::Results;
    if (SDL_IsTextInputActive()) SDL_StopTextInput();
}

bool GlobalSearchController::tap(int id) {
    if (id < kTapBase) return false;
    const int t = id - kTapBase;
    if (mode_ != Mode::Filters) {
        if (t >= kTapChip && t < kTapChip + (int)chips_.size()) {
            chooseChip(t - kTapChip);
            return true;
        }
        if (t == kTapFiltersButton) { openFilters(); return true; }
        return false;
    }
    auto close = [this] { closePulldown(); mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing; };
    if (t >= kTapChip) return true;
    if (t >= kTapOption) {
        const int idx = t - kTapOption;
        if (pulldown_ && idx < (int)pullOptions_.size()) choose(idx);
    } else if (t >= kTapSortOption && t < kTapSortOption + (int)sortOptions().size()) {
        sheetFocus_ = 2;
        if (sortIdx_ != t - kTapSortOption) { sortIdx_ = t - kTapSortOption; refresh(); }
    } else if (t >= kTapField && t < kTapField + kSheetFields) {
        const int field = t - kTapField;
        if (pulldown_ && sheetFocus_ == field) closePulldown();   // tap the open field again: close it
        else { sheetFocus_ = field; openPulldown(); }
    } else if (t == kTapClosePull) {
        if (pullSearch_ && pullSearch_->typing()) pullSearch_->finishTyping();   // a tap outside: the keyboard goes first
        else closePulldown();
    } else if (t == kTapLive) {
        closePulldown();
        startLive();
        mode_ = Mode::Browsing;
        keyboardOpen_ = false;
    } else if (t == kTapDone || t == kTapOutside) {
        close();
    }
    return true;   // kTapPanel and anything else on the panel: swallowed
}

bool GlobalSearchController::scrollBy(int dyPixels) {
    return mode_ == Mode::Filters && pulldown_ && pullScroll_.scrollBy(dyPixels);
}

bool GlobalSearchController::scrollToFraction(float fraction) {
    return mode_ == Mode::Filters && pulldown_ && pullScroll_.scrollToFraction(fraction);
}

bool GlobalSearchController::dragChips(int dx) {
    if (mode_ == Mode::Filters || !showChips() || chips_.empty() || chipsViewW_ <= 0) return false;
    std::vector<int> widths;
    for (const auto& c : chips_) widths.push_back(ui::ChipWidth(c.label));
    const float maxScroll = (float)std::max(0, SearchGroups::ChipsWidth(widths, ui::space::s2) - chipsViewW_);
    if (maxScroll <= 0) return false;
    chipScroll_ = std::max(0.0f, std::min(chipScroll_ - dx, maxScroll));
    revealChip_ = false;
    return true;
}

void GlobalSearchController::showFixture(const std::string& text, const std::vector<ListItem>& results, size_t sites,
                                         bool typing, const std::string& console) {
    text_ = text;
    mode_ = typing ? Mode::Typing : Mode::Browsing;
    keyboardOpen_ = typing;
    console_ = console;
    liveMode_ = false;
    applyItems(results, sites);
    chipCursor_ = SearchGroups::ChipIndex(chips_, console_);
    focus_ = !typing && !console.empty() ? Focus::Chips : Focus::Results;
}

void GlobalSearchController::showFiltersFixture(const std::string& what) {
    openFilters();
    if (what == "list" || what == "scrolled") {
        // No catalog in the harness: consoles stand in for its list ("scrolled": a long one,
        // dragged down a way, the cursor carried along into view).
        groups_.clear();
        std::vector<const char*> names{"Game Boy Advance", "Super Nintendo", "PlayStation", "Nintendo 64", "Mega Drive",
                                       "Game Boy", "Nintendo DS", "PSP", "Dreamcast"};
        if (what == "scrolled")
            names.insert(names.end(), {"Game Boy Color", "NES", "Master System", "Game Gear", "Saturn", "PlayStation 2",
                                       "GameCube", "Wii", "Atari 2600", "Atari 7800", "Neo Geo", "Neo Geo Pocket",
                                       "TurboGrafx-16", "WonderSwan", "Virtual Boy", "Sega CD", "32X", "3DO", "Jaguar",
                                       "Lynx", "ColecoVision", "Intellivision"});
        for (const char* n : names) {
            Catalog::ConsoleGroup g;
            g.name = n;
            g.key = n;
            g.games = 1200;
            groups_.push_back(g);
        }
        openPulldown();
        pullIdx_ = 2;
        if (what == "scrolled") pullScroll_.scrollBy(-9 * (ui::SheetRowHeight() + ui::SheetRowGap()));
    }
}

// ---- Layout and text for the host screen -------------------------------------------------

int GlobalSearchController::barHeight() const { return ui::Kit().buttonH; }
int GlobalSearchController::chipsHeight() const { return ui::Kit().chipH + 2 * ui::space::s1; }
int GlobalSearchController::keyboardTop() const { return OnscreenKeyboard::Docked().y; }

std::string GlobalSearchController::title() const { return "Search"; }

std::string GlobalSearchController::emptyTitle() const {
    const bool running = liveRunning();
    if (!console_.empty() && !results_.empty()) return "No " + console_ + " games match";
    if (running) return "Searching the sites\xE2\x80\xA6";
    if (!liveMessage_.empty()) return "No matches";
    if (!hasText(text_) && !filtersActive()) {
        size_t total = Catalog::TotalGames();
        return total ? "Search " + withCommas(total) + " games" : "Catalog not loaded yet";
    }
    return "No matches in the catalog";
}

std::string GlobalSearchController::emptyHint() const {
    const bool running = liveRunning();
    if (!console_.empty() && !results_.empty())
        return std::to_string(results_.size()) + (results_.size() == 1 ? " match" : " matches") +
               " on other consoles: choose All consoles.";
    if (running) return SearchGroups::ProgressText(liveDone_, liveTotal_) + " This takes a few seconds.";
    if (!liveMessage_.empty()) {
        const std::string failed = SearchGroups::FailedText(liveFailed_);
        return failed.empty() ? liveMessage_ : liveMessage_ + " " + failed + ".";
    }
    if (!hasText(text_) && !filtersActive())
        return Catalog::TotalGames() ? "Type a title, or pick a console in Filters." : "You can still search the sites live from Filters.";
    return "Try other words, or Filters > Search sites live.";
}

std::string GlobalSearchController::footerStatus() const {
    if (liveRunning()) return SearchGroups::ProgressText(liveDone_, liveTotal_);
    if (liveMode_) {
        const std::string failed = SearchGroups::FailedText(liveFailed_);
        return failed.empty() ? "Live results from the sites" : "Live results \xC2\xB7 " + failed;
    }
    return Catalog::AgeText();
}

std::vector<Hint> GlobalSearchController::hints() const {
    if (mode_ == Mode::Typing) {
        if (TouchMode()) return {{"B", "Done"}};
        return OnscreenKeyboard::TypingHints("Done", {{"Y", "Filters"}}, false);
    }
    // Touch: the field types and the Filters button opens filters, so no footer buttons for them.
    if (TouchMode()) return {{"B", "Back"}};
    if (focus_ == Focus::Chips) return {{"DPAD", "Move"}, {"A", "Show"}, {"B", "Results"}};
    std::vector<Hint> h;
    if (showChips() && chips_.size() > 1) h.push_back({"LR", "Console"});
    h.insert(h.end(), {{"Y", "Type"}, {"X", "Filters"}, {"A", "Open"}, {"B", "Back"}});
    return h;
}

// ---- Drawing -------------------------------------------------------------------------------

// The field (glass, the kit's search field look) with the result count at its right end, and
// the Filters button after it.
void GlobalSearchController::renderBar(SDL_Renderer* r, int y) {
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    const int M = L.marginX, h = barHeight();
    const bool typing = mode_ == Mode::Typing;
    const bool portrait = L.cls == ui::SizeClass::Portrait;

    // Filters button: the icon alone on Portrait; "Filters · 1" when a filter is on.
    int active = 0;
    if (consoleIdx_ > 0) ++active;
    if (siteIdx_ > 0) ++active;
    if (sortIdx_ > 0) ++active;
    if (ownedIdx_ > 0) ++active;
    const std::string label = active ? "Filters \xC2\xB7 " + std::to_string(active) : "Filters";
    const ui::ButtonKind kind = portrait ? ui::ButtonKind::Icon : ui::ButtonKind::Secondary;
    const int bw = ui::ButtonWidth(kind, Icon::Tune, label);
    const int bx = SCREEN_W - M - bw;
    ui::Button(r, bx, y, kind, Icon::Tune, label, barFocused() && focus_ == Focus::FiltersButton,
               kTapBase + kTapFiltersButton);

    const SDL_Rect f{M, y, bx - ui::space::s3 - M, h};
    const bool ring = typing || (barFocused() && focus_ == Focus::Field && !TouchMode());
    const int rad = ui::radius::md;
    if (ring) DrawGlow(r, f, rad, 18, WithAlpha(t.accentPrimary, 90));
    FillRoundedRect(r, f, rad, WithAlpha(t.textPrimary, ring ? 30 : 20));
    StrokeRoundedRect(r, f, rad, 1, ring ? WithAlpha(t.accentPrimary, 140) : WithAlpha(t.textPrimary, 32));
    if (ring && !typing) DrawFocusRing(r, f, rad, t.accentPrimary, 3, 3);
    // Tapping the field types (Y), or brings the system keyboard back (A).
    Touch::AddButton(f, typing ? BUTTON_A : BUTTON_Y);

    const int pad = h * 14 / 46;
    DrawIcon(r, Icon::Search, f.x + pad + h * 9 / 46, f.y + h / 2, h * 22 / 46, ring ? t.accentPrimary : lo);
    int right = f.x + f.w - pad;
    const std::string note = liveRunning() ? SearchGroups::ProgressText(liveDone_, liveTotal_)
                                           : SearchGroups::CountText(results_.size(), resultSites_);
    TTF_Font* nf = ui::Font(ui::Style::Label);
    TTF_Font* tf = ui::Font(ui::Style::Body);
    const int tx = f.x + pad + h * 18 / 46 + 10;
    // The note gives way to the text on a narrow field (keeps at least a third for the text).
    if (!note.empty() && TextWidth(nf, note) < (right - tx) * 2 / 3) {
        right -= TextWidth(nf, note);
        DrawText(r, nf, note, right, f.y + (h - TextHeight(nf)) / 2, lo);
        right -= ui::space::s3;
    }
    const bool empty = text_.empty();
    const bool nativeHint = OnscreenKeyboard::NativeHint(typing);   // Android's box shows it, and drops it at once
    if (empty && !nativeHint) DrawText(r, tf, Ellipsize(tf, "Search every site", right - tx), tx, f.y + (h - TextHeight(tf)) / 2, lo);
    if (!empty || typing) keyboard_.drawText(r, tf, text_, SDL_Rect{tx, f.y, right - tx, h}, t.textPrimary, typing, "Search every site", lo);
}

// The console chips in one line, scrolled sideways to keep the cursor (or the chosen chip) in
// view; clipped to `band`, and only their visible part takes taps.
void GlobalSearchController::renderChips(SDL_Renderer* r, SDL_Rect band) {
    if (chips_.empty()) return;
    const int gap = ui::space::s2, inset = ui::space::s1;
    std::vector<int> widths;
    for (const auto& c : chips_) widths.push_back(ui::ChipWidth(c.label));
    const int viewW = band.w - 2 * inset;
    chipsViewW_ = viewW;
    const float maxScroll = (float)std::max(0, SearchGroups::ChipsWidth(widths, gap) - viewW);
    const bool cursorShown = barFocused() && focus_ == Focus::Chips && !TouchMode();
    const int selected = SearchGroups::ChipIndex(chips_, console_);
    if (revealChip_) {
        // A neighbour's edge peeks out, so there is plainly more to see.
        chipScroll_ = SearchGroups::ChipScroll(widths, gap, cursorShown ? chipCursor_ : selected, viewW,
                                               ui::Kit().chipH, chipScroll_);
        revealChip_ = false;
    }
    chipScroll_ = std::max(0.0f, std::min(chipScroll_, maxScroll));

    SDL_RenderSetClipRect(r, &band);
    int x = band.x + inset - (int)chipScroll_;
    const int y = band.y + inset;
    for (size_t i = 0; i < chips_.size(); ++i) {
        const SDL_Rect c{x, y, widths[i], ui::Kit().chipH};
        if (c.x + c.w > band.x && c.x < band.x + band.w) {
            ui::Chip(r, x, y, chips_[i].label, (int)i == selected, cursorShown && (int)i == chipCursor_, -1);
            SDL_Rect seen;
            if (mode_ != Mode::Filters && SDL_IntersectRect(&c, &band, &seen)) Touch::AddItem(seen, kTapBase + kTapChip + (int)i);
        }
        x += widths[i] + gap;
    }
    SDL_RenderSetClipRect(r, nullptr);
}

void GlobalSearchController::renderOverlay(SDL_Renderer* r) {
    if (mode_ == Mode::Typing) {
        // Keyboard docked above the footer, which lists its controls (ListScreen::drawFooter).
        const SDL_Rect k = OnscreenKeyboard::Docked();
        keyboard_.render(r, k.x, k.y, k.w);
        return;
    }
    if (mode_ != Mode::Filters) return;

    static const char* const labels[kSheetFields] = {"Console", "Site", "Sort", "Show"};
    if (pulldown_) {
        // The field's options in the sheet: a tap outside goes back to the fields.
        // Console and Site: the search field on top; while typing, the sheet rests on the keyboard.
        const int fieldH = pullSearch_ ? ui::SheetRowHeight() + ui::space::s3 : 0;
        const bool typing = pullSearch_ && pullSearch_->typing();
        const int lift = typing ? std::max(0, UiUtils::SCREEN_H - ui::Layout().footerH - pullSearch_->keyboardTop()) : 0;
        const int rows = std::max((int)pullAll_.size(), 1);   // the height of the whole list: it doesn't jump while filtering
        const SDL_Rect area = ui::Sheet(r, labels[sheetFocus_], "", fieldH + ui::SheetOptionsHeight(rows), kTapBase + kTapClosePull,
                                        kTapBase + kTapPanel, lift);
        const int chosenAll = sheetFocus_ == 0 ? consoleIdx_ : sheetFocus_ == 1 ? siteIdx_ : sheetFocus_ == 3 ? ownedIdx_ : sortIdx_;
        int chosen = -1;
        for (int i = 0; i < (int)pullMap_.size(); ++i)
            if (pullMap_[i] == chosenAll) chosen = i;
        SDL_Rect list = area;
        if (pullSearch_) {
            pullSearch_->renderField(r, SDL_Rect{area.x, area.y, area.w, ui::SheetRowHeight()}, false);
            list.y += fieldH;
            list.h = std::max(0, list.h - fieldH);
        }
        ui::SheetOptions(r, list, pullOptions_, pullIdx_, chosen, kTapBase + kTapOption, pullScroll_);
        if (typing) pullSearch_->renderKeyboard(r);
        else if (pullSearch_) ui::HintBar(r, {{"DPAD", "Choose"}, {"Y", "Search"}, {"A", "Select"}, {"B", "Cancel"}});
        else ui::HintBar(r, {{"DPAD", "Choose"}, {"LR", "Jump"}, {"A", "Select"}, {"B", "Cancel"}});
        return;
    }

    const int rowH = ui::SheetRowHeight(), gap = ui::SheetRowGap();
    const int contentH = ui::SheetRowsHeight(kSheetFields) + ui::space::s5 + ui::Kit().buttonH;
    const SDL_Rect area = ui::Sheet(r, "Filters", "Apply to every site", contentH, kTapBase + kTapOutside, kTapBase + kTapPanel);
    const std::string values[kSheetFields] = {consoleOptions()[consoleIdx_], siteOptions()[siteIdx_], sortOptions()[sortIdx_],
                                              showOptions()[ownedIdx_]};
    sortSegmented_ = ui::SheetSegmentedFits(labels[2], sortOptions(), area.w);
    for (int i = 0; i < kSheetFields; ++i) {
        const SDL_Rect row{area.x, area.y + i * (rowH + gap), area.w, rowH};
        const bool f = sheetFocus_ == i;
        if (i == 2 && sortSegmented_) ui::SheetSegmented(r, row, labels[i], sortOptions(), sortIdx_, f, kTapBase + kTapSortOption);
        else ui::SheetField(r, row, labels[i], values[i], f, kTapBase + kTapField + i);
    }
    // The buttons along the bottom: Search sites live at the left, Done at the right.
    const int by = area.y + area.h - ui::Kit().buttonH;
    const int doneW = std::max(ui::Kit().buttonH * 2, ui::ButtonWidth(ui::ButtonKind::Primary, 0, "Done"));
    ui::Button(r, area.x + area.w - doneW, by, ui::ButtonKind::Primary, 0, "Done", sheetFocus_ == kSheetDone, kTapBase + kTapDone, -1, doneW);
    const int liveW = std::min(area.w - doneW - ui::space::s3, ui::ButtonWidth(ui::ButtonKind::Secondary, Icon::Public, "Search sites live"));
    ui::Button(r, area.x, by, ui::ButtonKind::Secondary, Icon::Public, "Search sites live", sheetFocus_ == kSheetLive,
               kTapBase + kTapLive, -1, liveW);
    if (sheetFocus_ == 2 && sortSegmented_) ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Next"}, {"B", "Close"}});
    else ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Select"}, {"B", "Close"}});
}
