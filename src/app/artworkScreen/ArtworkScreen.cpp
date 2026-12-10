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

using namespace UiUtils;

namespace {
constexpr int kRowH = 84, kRowGap = 10;
constexpr int kAllH = 52;
constexpr int kTapAll = 1000, kTapConfirmRemove = 1001, kTapConfirmKeep = 1002, kTapEverything = 1003;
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
    if (id == kTapAll) { act(Row{}, Action::DownloadAll, menuSystem); return; }
    if (id == kTapEverything) { act(Row{}, Action::DownloadEverything, menuSystem); return; }
    auto list = shownRows(rows());
    int row = id / 10, action = id % 10;
    if (row < 0 || row >= (int)list.size() || action >= (int)list[row].actions.size()) return;
    focus_ = row;
    act(list[row], list[row].actions[action], menuSystem);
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
    DrawBackground(r);
    DrawHeader(r, "Artwork", "Cover packs");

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

    int y = HEADER_H + 2 + SearchBar::kHeight;
    TTF_Font* small = GetFont(15);
    // Status line: loading / error / newer app needed.
    std::string note;
    if (!done) note = "Loading the pack list\xE2\x80\xA6";
    else if (!m.ok) note = m.error.empty() ? "Couldn't load the pack list." : m.error;
    else if (m.keyVersion != Art::kKeyVersion) note = "These packs need a newer Plunder. Update it from Settings.";
    if (!note.empty()) {
        if (!done) DrawSpinner(r, MARGIN_X + 10, y + 12, 9, t.accentPrimary);
        DrawText(r, small, note, MARGIN_X + (done ? 0 : 28), y + 2, done ? SDL_Color{239, 93, 93, 255} : t.textSecondary);
        y += 34;
    }
    if (hasAll) {
        if (focus_ == -1 && focusAction_ >= (int)top.size()) focusAction_ = 0;
        const int gap = 12, n = (int)top.size();
        const int bw = (SCREEN_W - 2 * MARGIN_X - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) {
            const bool mineBtn = top[i] == Action::DownloadAll;
            const auto packs = mineBtn ? myConsolesToGet(all) : everythingToGet(all);
            long long bytes = 0;
            for (const Row* row : packs) bytes += row->pack.bytes;
            const std::string count = std::to_string(packs.size()) + " \xC2\xB7 " + Downloads::HumanSize(bytes);
            const std::string text = (mineBtn ? "Download for my consoles (" : "Download all (") + count + ")";
            SDL_Rect btn{MARGIN_X + i * (bw + gap), y, bw, kAllH};
            const bool on = focus_ == -1 && focusAction_ == i && !TouchMode() && !search_.focused();
            FillRoundedRect(r, btn, 14, on ? t.accentPrimary : WithAlpha(t.accentPrimary, 36));
            if (on) DrawFocusRing(r, btn, 14, t.accentPrimary, 2, 2);
            TTF_Font* bf = GetFont(n > 1 ? 16 : 17, true);
            RenderTextCenteredInBox(r, bf, Ellipsize(bf, text, bw - 24), btn, Color(on ? t.backgroundDark : t.textPrimary));
            Touch::AddItem(btn, mineBtn ? kTapAll : kTapEverything);
        }
        y += kAllH + 12;
    }
    if (list.empty() && done) {
        const char* empty = search_.hasText() && !all.empty() ? "No consoles match"
                          : m.ok ? "No cover packs yet" : "No cover packs installed";
        RenderTextCentered(r, GetFont(18, true), empty, SCREEN_W / 2, search_.typing() ? y + 60 : SCREEN_H / 2, Color(t.textSecondary));
    }

    const int listTop = y, listBottom = search_.typing() ? search_.keyboardTop() - 30 : SCREEN_H - FOOTER_H - 8;
    const int viewH = listBottom - listTop;
    const int step = kRowH + kRowGap;
    const int contentH = list.empty() ? 0 : (int)list.size() * step - kRowGap;
    maxScrollPx_ = std::max(0, contentH - viewH);
    // Controller moves: bring the focused row into view (touch scrolling leaves it alone).
    if (focus_ >= 0 && focus_ != scrolledToFocus_ && !TouchMode()) {
        const int rowTop = focus_ * step, rowBottom = rowTop + kRowH;
        if (rowTop < scrollPx_) scrollPx_ = (float)rowTop;
        if (rowBottom > scrollPx_ + viewH) scrollPx_ = (float)(rowBottom - viewH);
    }
    scrolledToFocus_ = focus_;
    scrollPx_ = std::max(0.0f, std::min(scrollPx_, (float)maxScrollPx_));
    const SDL_Rect view{0, listTop, SCREEN_W, viewH};
    auto visiblePart = [&](const SDL_Rect& rc) {
        SDL_Rect out;
        return SDL_IntersectRect(&rc, &view, &out) ? out : SDL_Rect{0, 0, 0, 0};
    };
    SDL_RenderSetClipRect(r, &view);

    TTF_Font* titleFont = GetFont(19, true);
    TTF_Font* btnFont = GetFont(15, true);
    const int w = SCREEN_W - 2 * MARGIN_X - (maxScrollPx_ > 0 ? 16 : 0);
    const int firstRow = std::max(0, (int)scrollPx_ / step);
    for (int idx = firstRow; idx < (int)list.size(); ++idx) {
        const int rowY = listTop + idx * step - (int)scrollPx_;
        if (rowY >= listBottom) break;
        const Row& row = list[idx];
        const bool focused = idx == focus_ && !search_.focused();
        SDL_Rect box{MARGIN_X, rowY, w, kRowH};
        FillRoundedRect(r, box, 16, focused ? Lighten(t.backgroundDark, 0.08f) : WithAlpha(t.backgroundDark, 150));
        if (focused && !TouchMode()) DrawFocusRing(r, box, 16, t.accentPrimary, 2, 2);

        if (focused && focusAction_ >= (int)row.actions.size()) focusAction_ = 0;
        int bx = box.x + box.w - 14;
        std::vector<SDL_Rect> buttons(row.actions.size());
        for (int a = (int)row.actions.size() - 1; a >= 0; --a) {
            int bw = std::max(110, TextWidth(btnFont, label(row.actions[a])) + 32);
            bx -= bw;
            buttons[a] = SDL_Rect{bx, box.y + (kRowH - 40) / 2, bw, 40};
            bx -= 10;
        }
        for (size_t a = 0; a < row.actions.size(); ++a) {
            const bool on = focused && (int)a == focusAction_ && !TouchMode();
            const bool danger = row.actions[a] == Action::Remove;
            SDL_Color tone = danger ? SDL_Color{239, 93, 93, 255} : t.accentPrimary;
            FillRoundedRect(r, buttons[a], 12, on ? tone : WithAlpha(tone, 36));
            if (on) DrawFocusRing(r, buttons[a], 12, tone, 2, 2);
            RenderTextCenteredInBox(r, btnFont, label(row.actions[a]), buttons[a],
                                    Color(on ? (danger ? SDL_Color{255, 255, 255, 255} : t.backgroundDark) : (danger ? tone : t.textPrimary)));
            const SDL_Rect hit = visiblePart(buttons[a]);
            if (hit.w > 0 && hit.h > 0) Touch::AddItem(hit, idx * 10 + (int)a);
        }

        const int tx = box.x + 20, tw = bx - tx - 12;
        DrawText(r, titleFont, Ellipsize(titleFont, row.pack.name, tw), tx, box.y + 14, t.textPrimary);
        std::string info;
        if (row.listed) info = withCommas(row.pack.covers) + " covers  \xC2\xB7  " + Downloads::HumanSize(row.pack.bytes);
        SDL_Color infoColor = t.textSecondary;
        switch (row.state) {
            case Art::RowState::Installed: info = "\xE2\x9C\x93 Installed" + (info.empty() ? "" : "  \xC2\xB7  " + info); infoColor = t.accentPrimary; break;
            case Art::RowState::Update: info = "Update available  \xC2\xB7  " + info; infoColor = t.accentPrimary; break;
            case Art::RowState::Queued: info = "Queued  \xC2\xB7  " + info; break;
            case Art::RowState::NeedsNewerApp: info = "Needs a newer Plunder"; break;
            default: break;
        }
        if (row.state == Art::RowState::Downloading) {
            const int barW = std::min(260, tw / 2);
            DrawProgressBar(r, SDL_Rect{tx, box.y + 54, barW, 8}, row.progress);
            std::string pct = row.progress >= 0 ? std::to_string((int)(row.progress * 100)) + "%" : "Unpacking\xE2\x80\xA6";
            DrawText(r, small, pct, tx + barW + 12, box.y + 46, t.textSecondary);
        } else {
            DrawText(r, small, Ellipsize(small, info, tw), tx, box.y + 46, infoColor);
        }
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (scrollPx_ > 0.5f) DrawEdgeFade(r, listTop - 4, 18, false);
    if (scrollPx_ < maxScrollPx_ - 0.5f) DrawEdgeFade(r, listBottom - 26, 30, true);
    if (maxScrollPx_ > 0)
    {
        DrawScrollbar(r, SCREEN_W - MARGIN_X - 8, listTop, viewH, (float)viewH / contentH, scrollPx_ / maxScrollPx_);
        Touch::AddScrollbar(SDL_Rect{SCREEN_W - MARGIN_X - 9, listTop, 8, viewH});
    }

    search_.renderBar(r, HEADER_H + 2, search_.hasText() ? std::to_string(list.size()) + " of " + std::to_string(all.size()) : "");
    if (search_.typing()) {
        search_.renderKeyboard(r);
        return;
    }

    if (!confirmRemove_.empty()) {
        DrawScrim(r);
        Touch::Block();
        const int pw = PanelWidth(620), px = (SCREEN_W - pw) / 2, ph = 190, py = (SCREEN_H - ph) / 2;
        DrawPanel(r, SDL_Rect{px, py, pw, ph}, 24);
        TTF_Font* tf = GetFont(23, true);
        DrawText(r, tf, Ellipsize(tf, "Remove " + confirmName_ + " covers?", pw - 64), px + 32, py + 28, t.textPrimary);
        DrawText(r, small, "Games go back to the sites' own covers. You can download it again later.", px + 32, py + 70, t.textSecondary);
        const SDL_Color red{239, 93, 93, 255};
        SDL_Rect keep{px + pw - 32 - 150, py + ph - 72, 150, 48}, remove{keep.x - 16 - 170, keep.y, 170, 48};
        FillRoundedRect(r, remove, 12, red);
        RenderTextCenteredInBox(r, GetFont(18, true), "Remove", remove, Color(SDL_Color{255, 255, 255, 255}));
        FillRoundedRect(r, keep, 12, WithAlpha(t.textSecondary, 50));
        RenderTextCenteredInBox(r, GetFont(18, true), "Keep", keep, Color(t.textPrimary));
        Touch::AddItem(remove, kTapConfirmRemove);
        Touch::AddItem(keep, kTapConfirmKeep);
        DrawHints(r, {{"A", "Remove"}, {"B", "Keep"}});
        return;
    }
    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (focus_ == -1) hints.push_back({"A", "Download"});
    else if (focus_ >= 0 && focus_ < (int)list.size() && focusAction_ < (int)list[focus_].actions.size())
        hints.push_back({"A", label(list[focus_].actions[focusAction_])});
    if (!TouchMode()) hints.push_back({"Y", "Search"});   // touch: tap the field
    hints.push_back({"B", "Back"});
    DrawHints(r, hints);
}
