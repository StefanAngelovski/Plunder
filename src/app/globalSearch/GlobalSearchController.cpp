#include <algorithm>
#include <set>
#include <thread>

#include "include/GlobalSearchController.h"
#include "../../catalog/include/LiveSearch.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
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
              kTapFiltersButton = 30, kTapOption = 1000, kTapChip = 100000;

// The on-screen keyboard's panel: 4 rows of 50 + 3 gaps of 8, 16 padding above and below.
constexpr int kKeyboardH = 256;

// Sheet fields: Console, Site, Sort; then the two buttons.
constexpr int kSheetFields = 3, kSheetLive = 3, kSheetDone = 4, kSheetItems = 5;
}  // namespace

GlobalSearchController::GlobalSearchController(ApplyFn apply) : apply_(std::move(apply)) {}

void GlobalSearchController::start() {
    groups_ = Catalog::ConsoleGroups();
    sites_ = Catalog::Sites();
    mode_ = Mode::Typing;
    keyboardOpen_ = true;
    keyboard_.resetPosition();
    refresh();
}

// ---- Options -----------------------------------------------------------------------

const std::vector<std::string>& GlobalSearchController::sortOptions() {
    static const std::vector<std::string> opts = {"Best match", "Title A-Z", "Title Z-A"};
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

bool GlobalSearchController::filtersActive() const { return consoleIdx_ > 0 || siteIdx_ > 0; }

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
    Catalog::GlobalQuery q;
    q.text = text_;
    q.consoleKey = consoleKey();
    q.site = site();
    q.sort = (Catalog::SortOrder)sortIdx_;
    applyResults(Catalog::GlobalSearch(q), false);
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
    pulldown_ = false;
}

void GlobalSearchController::openPulldown() {
    if (sheetFocus_ == 0) { pullOptions_ = consoleOptions(); pullIdx_ = consoleIdx_; }
    else if (sheetFocus_ == 1) { pullOptions_ = siteOptions(); pullIdx_ = siteIdx_; }
    else { pullOptions_ = sortOptions(); pullIdx_ = sortIdx_; }
    pulldown_ = true;
}

// A choice in the sheet's pull-down. A console there replaces the chips' choice (the results
// are that console's only).
void GlobalSearchController::choose(int option) {
    if (sheetFocus_ == 0) {
        consoleIdx_ = option;
        if (consoleIdx_ > 0) console_.clear();
    } else if (sheetFocus_ == 1) siteIdx_ = option;
    else sortIdx_ = option;
    pulldown_ = false;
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
    if (mode_ == Mode::Typing) {
        // Every event goes to the keyboard: on Android, typed text arrives as
        // text-input / key events, not gamepad buttons.
        if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_Y) { openFilters(); return true; }
        std::string before = text_;
        bool open = true;
        keyboard_.handleInput(e, text_, open);
        if (text_ != before) refresh();
        if (!open) { mode_ = Mode::Browsing; keyboardOpen_ = false; focus_ = Focus::Results; }
        return true;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return mode_ != Mode::Browsing;  // swallow other events while overlays are up
    const Uint8 b = e.cbutton.button;

    if (mode_ == Mode::Filters) {
        if (pulldown_) {
            int n = (int)pullOptions_.size();
            if (b == BUTTON_DPAD_DOWN) pullIdx_ = (pullIdx_ + 1) % n;
            else if (b == BUTTON_DPAD_UP) pullIdx_ = (pullIdx_ + n - 1) % n;
            else if (b == BUTTON_RIGHTSHOULDER) pullIdx_ = std::min(n - 1, pullIdx_ + 8);
            else if (b == BUTTON_LEFTSHOULDER) pullIdx_ = std::max(0, pullIdx_ - 8);
            else if (b == BUTTON_A) choose(pullIdx_);
            else if (b == BUTTON_B) pulldown_ = false;
            return true;
        }
        if (b == BUTTON_DPAD_DOWN) sheetFocus_ = (sheetFocus_ + 1) % kSheetItems;
        else if (b == BUTTON_DPAD_UP) sheetFocus_ = (sheetFocus_ + kSheetItems - 1) % kSheetItems;
        else if (b == BUTTON_A) {
            if (sheetFocus_ < kSheetFields) openPulldown();
            else if (sheetFocus_ == kSheetLive) { startLive(); mode_ = Mode::Browsing; keyboardOpen_ = false; }
            else mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing;
        } else if (b == BUTTON_B || b == BUTTON_X) {
            mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing;
        }
        return true;
    }

    // Browsing. Y types, X opens the filters, L / R step through the console chips, from anywhere.
    if (b == BUTTON_Y) { focus_ = Focus::Results; mode_ = Mode::Typing; keyboardOpen_ = true; keyboard_.resetPosition(); return true; }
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
                if (focus_ == Focus::Field) { focus_ = Focus::Results; mode_ = Mode::Typing; keyboardOpen_ = true; keyboard_.resetPosition(); }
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
    auto close = [this] { pulldown_ = false; mode_ = keyboardOpen_ ? Mode::Typing : Mode::Browsing; };
    if (t >= kTapChip) return true;
    if (t >= kTapOption) {
        const int idx = t - kTapOption;
        if (pulldown_ && idx < (int)pullOptions_.size()) choose(idx);
    } else if (t >= kTapField && t < kTapField + kSheetFields) {
        const int field = t - kTapField;
        if (pulldown_ && sheetFocus_ == field) pulldown_ = false;   // tap the open field again: close it
        else { sheetFocus_ = field; openPulldown(); }
    } else if (t == kTapClosePull) {
        pulldown_ = false;
    } else if (t == kTapLive) {
        pulldown_ = false;
        startLive();
        mode_ = Mode::Browsing;
        keyboardOpen_ = false;
    } else if (t == kTapDone || t == kTapOutside) {
        close();
    }
    return true;   // kTapPanel and anything else on the panel: swallowed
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

// ---- Layout and text for the host screen -------------------------------------------------

int GlobalSearchController::barHeight() const { return ui::Kit().buttonH; }
int GlobalSearchController::chipsHeight() const { return ui::Kit().chipH + 2 * ui::space::s1; }
int GlobalSearchController::keyboardTop() const { return SCREEN_H - ui::Layout().footerH - kKeyboardH; }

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
        return {{"A", "Type"}, {"X", "Delete"}, {"Y", "Filters"}, {"B", "Done"}};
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
    const int w = DrawText(r, tf, Ellipsize(tf, empty ? std::string("Search every site") : text_, right - tx), tx,
                           f.y + (h - TextHeight(tf)) / 2, empty ? lo : t.textPrimary);
    if (typing && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{tx + (empty ? 0 : w) + 2, f.y + h / 5, 2, h - 2 * (h / 5)}, 0, t.accentPrimary);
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
    const ThemeColors& t = Theme::getInstance().colors();
    if (mode_ == Mode::Typing) {
        // Keyboard docked above the footer, which lists its controls (ListScreen::drawFooter).
        const int kbW = PanelWidth(712);
        keyboard_.render(r, GetFont(20), (SCREEN_W - kbW) / 2, keyboardTop() + 16, kbW, 224);
        return;
    }
    if (mode_ != Mode::Filters) return;

    DrawScrim(r);
    const int w = PanelWidth(640), h = 420;
    const int x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 - 10;
    // Taps: nothing behind the panel (the game grid) can be hit; outside closes it.
    Touch::Block();
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, kTapBase + kTapOutside);
    Touch::AddItem(SDL_Rect{x, y, w, h}, kTapBase + kTapPanel);
    DrawPanel(r, SDL_Rect{x, y, w, h}, 24);
    DrawText(r, GetFont(24, true), "Filters", x + 32, y + 26, t.textPrimary);
    DrawText(r, GetFont(15), "Apply to every site", x + 32, y + 60, t.textSecondary);

    TTF_Font* lf = GetFont(17);
    TTF_Font* vf = GetFont(18);
    const char* labels[kSheetFields] = {"Console", "Site", "Sort"};
    const std::string values[kSheetFields] = {consoleOptions()[consoleIdx_], siteOptions()[siteIdx_], sortOptions()[sortIdx_]};
    const int fieldX = x + 150, fieldW = w - 150 - 32, rowsTop = y + 96, step = 58;
    for (int i = 0; i < kSheetFields; ++i) {
        SDL_Rect field{fieldX, rowsTop + i * step, fieldW, 46};
        bool f = sheetFocus_ == i && !pulldown_;
        DrawText(r, lf, labels[i], x + 32, field.y + (field.h - TextHeight(lf)) / 2, f ? t.textPrimary : t.textSecondary);
        FillRoundedRect(r, field, 12, f ? Lighten(t.backgroundDark, 0.06f) : WithAlpha(t.backgroundDark, 170));
        if (f) DrawFocusRing(r, field, 12, t.accentPrimary, 2, 2);
        DrawText(r, vf, Ellipsize(vf, values[i], fieldW - 50), field.x + 16, field.y + (field.h - TextHeight(vf)) / 2, t.textPrimary);
        for (int k = 0; k < 5; ++k)   // chevron
            FillRoundedRect(r, SDL_Rect{field.x + field.w - 29 + k, field.y + field.h / 2 - 2 + k, 11 - 2 * k, 2}, 0, t.textSecondary);
        Touch::AddItem(SDL_Rect{x + 16, field.y - 4, fieldX + fieldW - x - 16, field.h + 8}, kTapBase + kTapField + i);
    }

    // Buttons
    SDL_Rect live{x + 32, y + h - 32 - 50, 260, 50};
    SDL_Rect done{x + w - 32 - 160, y + h - 32 - 50, 160, 50};
    bool fLive = sheetFocus_ == kSheetLive && !pulldown_, fDone = sheetFocus_ == kSheetDone && !pulldown_;
    FillRoundedRect(r, live, 14, fLive ? t.accentPrimary : WithAlpha(t.accentPrimary, 36));
    if (fLive) DrawFocusRing(r, live, 14, t.accentPrimary, 3, 3);
    RenderTextCenteredInBox(r, GetFont(17, true), "Search sites live", live, Color(fLive ? t.backgroundDark : t.textPrimary));
    FillRoundedRect(r, done, 14, fDone ? t.accentPrimary : Lighten(t.cardBackground, 0.10f));
    if (fDone) DrawFocusRing(r, done, 14, t.accentPrimary, 3, 3);
    RenderTextCenteredInBox(r, GetFont(17, true), "Done", done, Color(fDone ? t.backgroundDark : t.textPrimary));
    Touch::AddItem(live, kTapBase + kTapLive);
    Touch::AddItem(done, kTapBase + kTapDone);

    if (pulldown_) {
        const int maxVisible = 7, itemH = 40;
        int total = (int)pullOptions_.size();
        int visible = std::min(maxVisible, total);
        int first = std::min(std::max(0, pullIdx_ - visible / 2), std::max(0, total - visible));
        SDL_Rect list{fieldX, rowsTop + sheetFocus_ * step + 50, fieldW, visible * itemH + 12};
        if (list.y + list.h > SCREEN_H - 20) list.y = rowsTop + sheetFocus_ * step - list.h - 4;
        // An open list: a tap anywhere else closes it (the fields stay tappable).
        Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, kTapBase + kTapClosePull);
        for (int i = 0; i < kSheetFields; ++i)
            Touch::AddItem(SDL_Rect{x + 16, rowsTop + i * step - 4, fieldX + fieldW - x - 16, 54}, kTapBase + kTapField + i);
        Touch::AddItem(list, kTapBase + kTapPanel);
        DrawShadow(r, list, 14, 24, 150, 8);
        FillRoundedRect(r, list, 14, Lighten(t.cardBackground, 0.06f));
        StrokeRoundedRect(r, list, 14, 1, WithAlpha(t.textPrimary, 26));
        for (int i = 0; i < visible; ++i) {
            int idx = first + i;
            SDL_Rect row{list.x + 6, list.y + 6 + i * itemH, list.w - 12 - (total > visible ? 12 : 0), itemH};
            bool sel = idx == pullIdx_;
            if (sel) FillRoundedRect(r, row, 10, WithAlpha(t.accentPrimary, 60));
            Touch::AddItem(row, kTapBase + kTapOption + idx);
            DrawText(r, vf, Ellipsize(vf, pullOptions_[idx], row.w - 24), row.x + 14, row.y + (itemH - TextHeight(vf)) / 2,
                     sel ? t.textPrimary : t.textSecondary);
        }
        if (total > visible)
            DrawScrollbar(r, list.x + list.w - 14, list.y + 8, list.h - 16, (float)visible / total, (float)first / std::max(1, total - visible));
        DrawHints(r, {{"DPAD", "Choose"}, {"LR", "Jump"}, {"A", "Select"}, {"B", "Cancel"}});
    } else {
        DrawHints(r, {{"DPAD", "Move"}, {"A", "Select"}, {"B", "Close"}});
    }
}
