#include "include/ArtworkScreen.h"
#include "../../utils/include/NameMatch.h"

#include <algorithm>
#include <map>
#include <set>
#include <cstdlib>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../art/ArtPacks.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../net/Http.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"

using namespace UiUtils;

namespace {
// Touch ids: a row is index * 10, its buttons index * 10 + 1 + i (ListRow's); the rest above any row.
constexpr int kTapAll = 1000000, kTapEverything = 1000001, kTapBack = 1000002;
constexpr int kTapConfirmRemove = 1000010, kTapConfirmKeep = 1000011;   // the dialog's buttons, in order
const char* kManifestUrl = "https://github.com/StefanAngelovski/plunder-art/releases/latest/download/manifest.json";

std::string manifestUrl() {
    const char* env = std::getenv("PLUNDER_ART_MANIFEST_URL");   // local testing
    return env && *env ? env : kManifestUrl;
}


std::string withCommas(long long n) {
    std::string s = std::to_string(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

// The console's ROM folder (the user's own, or this OS's usual one) already has a game.
bool consoleHasGames(const std::string& packKey) {
    for (const std::string& dir : {Platform::CustomRomDir(packKey), Platform::DefaultRomDir(packKey)})
        if (!dir.empty() && Art::FolderHasGames(dir)) return true;
    return false;
}
}  // namespace

ArtworkScreen::ArtworkScreen(const std::string& fixtureManifest) : loaded_(std::make_shared<Loaded>()) {
    loaded_->manifest = Art::ParseManifest(fixtureManifest);
    loaded_->done = true;
}

ArtworkScreen::ArtworkScreen() : loaded_(std::make_shared<Loaded>()) {
    std::shared_ptr<Loaded> out = loaded_;
    loader_ = std::thread([out] {
        Http::Request r;
        r.url = manifestUrl();
        r.timeoutSeconds = 20;
        Http::Response res = Http::Fetch(r);
        Art::Manifest m;
        if (res.ok) m = Art::ParseManifest(res.body);
        else m.error = "Couldn't load the pack list (no connection?).";
        std::lock_guard<std::mutex> l(out->m);
        out->manifest = m;
        out->done = true;
    });
}

ArtworkScreen::~ArtworkScreen() {
    if (loader_.joinable()) loader_.detach();   // it only writes to the shared state it owns a reference to
}

const char* ArtworkScreen::label(Action a) {
    switch (a) {
        case Action::DownloadAll: return "Download for my consoles";
        case Action::DownloadEverything: return "Download all";
        case Action::Download: return "Download";
        case Action::Update: return "Update";
        case Action::Remove: return "Remove";
        case Action::View: return "View";
    }
    return "";
}

std::vector<ArtworkScreen::Row> ArtworkScreen::rows() const {
    Art::Manifest m;
    {
        std::lock_guard<std::mutex> l(loaded_->m);
        if (loaded_->done) m = loaded_->manifest;
    }
    const auto installed = Art::Packs().Installed();
    std::map<std::string, Downloads::Entry> queued;
    if (Downloads::Queue* q = Downloads::App())
        for (const auto& e : q->snapshot())
            if (Downloads::IsArtEntry(e.consoleId)) queued[Downloads::PackKeyOf(e.consoleId)] = e;

    std::vector<Row> out;
    std::set<std::string> seen;
    for (const auto& p : m.packs) {
        Row row;
        row.pack = p;
        auto q = queued.find(p.key);
        std::optional<Downloads::State> qs;
        if (q != queued.end()) qs = q->second.state;
        row.state = Art::StateFor(p, installed, m.keyVersion, qs);
        if (q != queued.end() && q->second.bytesTotal > 0)
            row.progress = std::min(1.0f, (float)q->second.bytesDone / (float)q->second.bytesTotal);
        auto fixture = fixtureDownloading_.find(p.key);
        if (fixture != fixtureDownloading_.end()) { row.state = Art::RowState::Downloading; row.progress = fixture->second; }
        switch (row.state) {
            case Art::RowState::Download: row.actions = {Action::Download}; break;
            case Art::RowState::Queued: case Art::RowState::Downloading: row.actions = {Action::View}; break;
            case Art::RowState::Installed: row.actions = {Action::Remove}; break;
            case Art::RowState::Update: row.actions = {Action::Update, Action::Remove}; break;
            case Art::RowState::NeedsNewerApp: row.actions = installed.count(p.key) ? std::vector<Action>{Action::Remove} : std::vector<Action>{}; break;
        }
        seen.insert(p.key);
        out.push_back(row);
    }
    // Installed packs the manifest doesn't list (offline, or retired): still removable.
    for (const auto& kv : installed) {
        if (seen.count(kv.first)) continue;
        Row row;
        row.pack.key = kv.first;
        row.pack.name = kv.first;
        row.state = Art::RowState::Installed;
        row.listed = false;
        row.actions = {Action::Remove};
        out.push_back(row);
    }
    return out;
}

std::vector<ArtworkScreen::Row> ArtworkScreen::shownRows(const std::vector<Row>& all) const {
    if (!search_.hasText()) return all;
    std::vector<Row> out;
    for (const auto& row : all)
        if (NameMatch::Matches(search_.text(), {row.pack.name, row.pack.key})) out.push_back(row);
    return out;
}

std::vector<const ArtworkScreen::Row*> ArtworkScreen::myConsolesToGet(const std::vector<Row>& list) {
    std::vector<Art::PackInfo> manifestPacks;
    {
        std::lock_guard<std::mutex> l(loaded_->m);
        if (!loaded_->done || !loaded_->manifest.ok) return {};
        manifestPacks = loaded_->manifest.packs;
    }
    // The ROM folders are looked at once, not every frame (SD cards are slow).
    if (!hasGamesChecked_) {
        hasGames_.clear();
        auto mine = Art::MyConsoles(manifestPacks, consoleHasGames);
        for (const auto& k : mine) hasGames_[k] = true;
        hasGamesChecked_ = true;
    }
    std::vector<const Row*> out;
    for (const auto& row : list)
        if (row.listed && hasGames_.count(row.pack.key) &&
            (row.state == Art::RowState::Download || row.state == Art::RowState::Update))
            out.push_back(&row);
    return out;
}

std::vector<const ArtworkScreen::Row*> ArtworkScreen::everythingToGet(const std::vector<Row>& list) {
    std::vector<const Row*> out;
    for (const auto& row : list)
        if (row.listed && (row.state == Art::RowState::Download || row.state == Art::RowState::Update)) out.push_back(&row);
    return out;
}

std::vector<ArtworkScreen::Action> ArtworkScreen::topActions(const std::vector<Row>& list) {
    std::vector<Action> out;
    if (!myConsolesToGet(list).empty()) out.push_back(Action::DownloadAll);
    if (!everythingToGet(list).empty()) out.push_back(Action::DownloadEverything);
    return out;
}

void ArtworkScreen::queuePack(const Art::PackInfo& pack) {
    Downloads::Queue* q = Downloads::App();
    if (!q || pack.url.empty()) return;
    q->add(Downloads::EntryForPack(pack));
}

void ArtworkScreen::act(const Row& row, Action a, MenuSystem& menuSystem) {
    switch (a) {
        case Action::DownloadAll: {
            auto list = rows();
            for (const Row* r : myConsolesToGet(list)) queuePack(r->pack);
            break;
        }
        case Action::DownloadEverything: {
            auto list = rows();
            for (const Row* r : everythingToGet(list)) queuePack(r->pack);
            break;
        }
        case Action::Download: case Action::Update: queuePack(row.pack); break;
        case Action::Remove: confirmRemove_ = row.pack.key; confirmName_ = row.pack.name; break;
        case Action::View: menuSystem.openDownloads(); break;
    }
    focusAction_ = 0;
}

bool ArtworkScreen::scrollToFraction(float fraction) {
    if (!confirmRemove_.empty() || maxScrollPx_ <= 0) return false;
    moved_ = true;
    scrollPx_ = std::max(0.0f, std::min(1.0f, fraction)) * maxScrollPx_;
    return true;
}

bool ArtworkScreen::scrollBy(int dyPixels) {
    if (!confirmRemove_.empty()) return false;
    moved_ = true;
    scrollPx_ = std::max(0.0f, std::min(scrollPx_ - (float)dyPixels, (float)maxScrollPx_));
    return true;
}

void ArtworkScreen::handleTap(int id, MenuSystem& menuSystem) {
    moved_ = true;
    if (!confirmRemove_.empty()) {
        if (id == kTapConfirmRemove) { Art::Packs().Remove(confirmRemove_); confirmRemove_.clear(); }
        else if (id == kTapConfirmKeep) confirmRemove_.clear();
        return;
    }
    search_.finishTyping();
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id == kTapAll) { act(Row{}, Action::DownloadAll, menuSystem); return; }
    if (id == kTapEverything) { act(Row{}, Action::DownloadEverything, menuSystem); return; }
    auto list = shownRows(rows());
    const int row = id / 10, action = id % 10 - 1;   // -1: the row itself
    if (row < 0 || row >= (int)list.size() || action >= (int)list[row].actions.size()) return;
    focus_ = row;
    if (action >= 0) act(list[row], list[row].actions[action], menuSystem);
}

void ArtworkScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (confirmRemove_.empty() && search_.handleInput(e)) {
        if (search_.changed()) { focus_ = 0; focusAction_ = 0; scrollPx_ = 0.0f; moved_ = true; }
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    if (!confirmRemove_.empty()) {
        if (e.cbutton.button == BUTTON_A) { Art::Packs().Remove(confirmRemove_); confirmRemove_.clear(); }
        else if (e.cbutton.button == BUTTON_B) confirmRemove_.clear();
        return;
    }
    const auto all = rows();
    const auto top = search_.hasText() ? std::vector<Action>{} : topActions(all);
    const auto list = shownRows(all);
    const int first = top.empty() ? 0 : -1;
    focus_ = std::max(first, std::min(focus_, (int)list.size() - 1));
    moved_ = true;
    switch (e.cbutton.button) {
        case BUTTON_B: menuSystem.popScreen(); return;
        case BUTTON_DPAD_DOWN: if (focus_ + 1 < (int)list.size()) { ++focus_; focusAction_ = 0; } break;
        case BUTTON_DPAD_UP:
            if (focus_ > first) { --focus_; focusAction_ = 0; }
            else { search_.focus(); return; }   // top: onto the search field
            break;
        case BUTTON_DPAD_LEFT: focusAction_ = std::max(0, focusAction_ - 1); break;
        case BUTTON_DPAD_RIGHT:
            if (focus_ == -1) focusAction_ = std::min((int)top.size() - 1, focusAction_ + 1);
            else if (focus_ >= 0 && focus_ < (int)list.size())
                focusAction_ = std::max(0, std::min((int)list[focus_].actions.size() - 1, focusAction_ + 1));
            break;
        case BUTTON_A:
            if (focus_ == -1) { if (focusAction_ < (int)top.size()) act(Row{}, top[focusAction_], menuSystem); }
            else if (focus_ >= 0 && focus_ < (int)list.size() && focusAction_ < (int)list[focus_].actions.size())
                act(list[focus_], list[focus_].actions[focusAction_], menuSystem);
            break;
        default: return;
    }
}

void ArtworkScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    ui::Backdrop(r, nullptr);

    bool done;
    Art::Manifest m;
    {
        std::lock_guard<std::mutex> l(loaded_->m);
        done = loaded_->done;
        if (done) m = loaded_->manifest;
    }
    const auto all = rows();
    // No "Download all" while searching: it would look like it downloads only the matches.
    const auto top = search_.typing() || search_.hasText() ? std::vector<Action>{} : topActions(all);
    const auto list = shownRows(all);
    const bool hasAll = !top.empty();
    const int first = hasAll ? -1 : 0;
    if (hasAll && !moved_) focus_ = -1;   // the list arrives after the screen opens
    focus_ = std::max(first, std::min(focus_, std::max(first, (int)list.size() - 1)));

    // The header, and the search field: beside the title on landscape, under it on Portrait.
    std::string eyebrow = "Settings \xC2\xB7 Artwork";
    if (search_.hasText()) eyebrow += " \xC2\xB7 " + std::to_string(list.size()) + " of " + std::to_string(all.size());
    const int fieldH = kit.buttonH * 7 / 8;
    const int fieldW = portrait ? W - 2 * M : std::max(kit.buttonH * 5, (W - 2 * M) * 3 / 10);
    const SDL_Rect hr = ui::Header(r, eyebrow, "Cover packs", portrait ? 0 : fieldW + ui::space::s5, kTapBack);
    SDL_Rect field;
    if (portrait) field = SDL_Rect{M, hr.y + hr.h + L.gap / 2, fieldW, fieldH};
    else field = SDL_Rect{W - M - fieldW, std::max(hr.y + hr.h - fieldH, ui::kOverlayPillBottom + ui::space::s1), fieldW, fieldH};
    int y = std::max(hr.y + hr.h, field.y + field.h) + L.gap;

    // Status line: loading / error / newer app needed.
    TTF_Font* small = ui::Font(ui::Style::Caption);
    std::string note;
    if (!done) note = "Loading the pack list\xE2\x80\xA6";
    else if (!m.ok) note = m.error.empty() ? "Couldn't load the pack list." : m.error;
    else if (m.keyVersion != Art::kKeyVersion) note = "These packs need a newer Plunder. Update it from Settings.";
    if (!note.empty()) {
        const int d = TextHeight(small);
        if (!done) DrawSpinner(r, M + d / 2, y + d / 2, d / 2, t.accentPrimary);
        const int nx = M + (done ? 0 : d + ui::space::s2);
        DrawText(r, small, Ellipsize(small, note, W - M - nx), nx, y, done ? ui::Danger() : lo);
        y += d + L.gap;
    }
    // "Download for my consoles" (Primary) and "Download all": side by side, stacked on Portrait.
    if (hasAll) {
        if (focus_ == -1 && focusAction_ >= (int)top.size()) focusAction_ = 0;
        const int gap = ui::space::s3, n = (int)top.size();
        const int bw = portrait ? W - 2 * M : (W - 2 * M - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) {
            const bool mineBtn = top[i] == Action::DownloadAll;
            const auto packs = mineBtn ? myConsolesToGet(all) : everythingToGet(all);
            long long bytes = 0;
            for (const Row* row : packs) bytes += row->pack.bytes;
            const std::string count = std::to_string(packs.size()) + " \xC2\xB7 " + Downloads::HumanSize(bytes);
            const std::string text = (mineBtn ? "Download for my consoles (" : "Download all (") + count + ")";
            const bool on = focus_ == -1 && focusAction_ == i && !search_.focused() && !search_.typing();
            const int bx = portrait ? M : M + i * (bw + gap), by = portrait ? y + i * (kit.buttonH + gap) : y;
            ui::Button(r, bx, by, i == 0 ? ui::ButtonKind::Primary : ui::ButtonKind::Secondary, Icon::Download, text, on,
                       mineBtn ? kTapAll : kTapEverything, -1, bw);
        }
        y += (portrait ? n : 1) * (kit.buttonH + gap) - gap + L.gap;
    }

    // The list, in its band: under the buttons, above the footer (or the keyboard).
    const int bottom = search_.typing() ? search_.keyboardTop() - L.gap : H - L.footerH;
    const SDL_Rect band{0, y, W, std::max(1, bottom - y)};
    // Rows: two lines; one downloading is a little taller, for its progress bar (as on Downloads).
    const int rowH = kit.rowH, gap = ui::space::s3;
    std::vector<int> tops(list.size()), heights(list.size());
    int contentH = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        heights[i] = list[i].state == Art::RowState::Downloading ? ui::ListRowBarHeight(rowH) : rowH;
        tops[i] = contentH;
        contentH += heights[i] + gap;
    }
    if (!list.empty()) contentH -= gap;
    maxScrollPx_ = std::max(0, contentH - band.h);
    // Controller moves: bring the focused row into view (touch scrolling leaves it alone).
    if (focus_ >= 0 && focus_ < (int)list.size() && focus_ != scrolledToFocus_ && !TouchMode())
        scrollPx_ = ui::RevealScroll((float)tops[focus_], (float)heights[focus_], (float)band.h, 0.0f, scrollPx_, (float)maxScrollPx_);
    scrolledToFocus_ = focus_;
    scrollPx_ = std::max(0.0f, std::min(scrollPx_, (float)maxScrollPx_));

    if (list.empty() && done) {
        const char* empty = search_.hasText() && !all.empty() ? "No consoles match"
                          : m.ok ? "No cover packs yet" : "No cover packs installed";
        TTF_Font* hf = ui::Font(ui::Style::Heading);
        DrawText(r, hf, empty, (W - TextWidth(hf, empty)) / 2, band.y + (band.h - TextHeight(hf)) / 2, lo);
    }
    const int rowW = W - 2 * M - (maxScrollPx_ > 0 ? ui::space::s4 : 0);
    const bool listFocus = !search_.focused() && !search_.typing() && confirmRemove_.empty();
    ui::ClipTo(r, band, band);
    for (int idx = 0; idx < (int)list.size(); ++idx) {
        const SDL_Rect box{M, band.y + tops[idx] - (int)scrollPx_, rowW, heights[idx]};
        if (box.y + box.h <= band.y) continue;
        if (box.y >= band.y + band.h) break;
        const Row& row = list[idx];
        const bool focused = idx == focus_ && listFocus;
        const bool whole = box.y >= band.y && box.y + box.h <= band.y + band.h;
        if (focused && focusAction_ >= (int)row.actions.size()) focusAction_ = 0;
        std::vector<std::string> buttons;
        for (Action a : row.actions) buttons.push_back(label(a));
        std::string info;
        if (row.listed) info = withCommas(row.pack.covers) + " covers  \xC2\xB7  " + Downloads::HumanSize(row.pack.bytes);
        SDL_Color infoColor{0, 0, 0, 0};
        switch (row.state) {
            case Art::RowState::Installed: info = "Installed" + (info.empty() ? "" : "  \xC2\xB7  " + info); infoColor = t.accentPrimary; break;
            case Art::RowState::Update: info = "Update available  \xC2\xB7  " + info; infoColor = t.accentPrimary; break;
            case Art::RowState::Queued: info = "Queued  \xC2\xB7  " + info; break;
            case Art::RowState::NeedsNewerApp: info = "Needs a newer Plunder"; break;
            case Art::RowState::Downloading:
                info = row.progress >= 0 ? std::to_string((int)(row.progress * 100)) + "%" : "Unpacking\xE2\x80\xA6";
                break;
            default: break;
        }
        const int base = whole ? idx * 10 : -1;
        ui::ListRow(r, box, nullptr, row.pack.name, info, buttons, row.actions.empty() ? -1 : focusAction_, focused, base, "", 0,
                    infoColor, row.state == Art::RowState::Installed ? Icon::CheckCircle : 0);
        if (!whole) ui::TouchIn(box, band, idx * 10);   // half in view: its visible part focuses it
        if (row.state == Art::RowState::Downloading) {   // the bar under the two lines, as on Downloads
            const SDL_Rect text = ui::ListRowTextArea(box, false, buttons);
            const int barH = std::max(4, kit.chipH / 5);
            ui::Progress(r, SDL_Rect{text.x, box.y + box.h - ui::ListRowPad(box.h) - barH, text.w, barH}, row.progress);
        }
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (maxScrollPx_ > 0) {
        const SDL_Rect track{W - M - ui::space::s2, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scrollPx_ / maxScrollPx_);
        Touch::AddScrollbar(track);
    }

    search_.renderField(r, field, search_.focused());
    if (search_.typing()) {
        search_.renderKeyboard(r);
        return;
    }
    if (!confirmRemove_.empty()) {
        ui::Dialog(r, "Remove " + confirmName_ + " covers?",
                   {"Games go back to the sites' own covers. You can download it again later."}, {"Remove", "Keep"}, 0,
                   kTapConfirmRemove, ui::ButtonKind::Danger);
        ui::HintBar(r, {{"A", "Remove"}, {"B", "Keep"}});
        return;
    }
    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (focus_ == -1) hints.push_back({"A", "Download"});
    else if (focus_ >= 0 && focus_ < (int)list.size() && focusAction_ < (int)list[focus_].actions.size())
        hints.push_back({"A", label(list[focus_].actions[focusAction_])});
    if (!TouchMode()) hints.push_back({"Y", "Search"});   // touch: tap the field
    hints.push_back({"B", "Back"});
    ui::HintBar(r, hints);
}
