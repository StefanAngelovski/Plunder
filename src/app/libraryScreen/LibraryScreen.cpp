// The Library (see include/LibraryScreen.h): the installed games by console, on the UI kit.
// Everything that scrolls stays in the band between the header and ui::Layout().footerH (R17):
// drawing is clipped to it and touch targets only count for their part inside it.
#include "include/LibraryScreen.h"
#include "LibraryModel.h"

#include <algorithm>
#include <set>
#include <sys/stat.h>
#include <thread>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../scraper/Sites.h"
#include "../../utils/include/ImageLoader.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/LayoutMath.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"

using namespace UiUtils;

namespace {
// Touch ids: a game row is index * 10, its Remove button index * 10 + 1 (ListRow's ids).
constexpr int kTapBack = 100002, kTapConfirm = 100010, kTapKeep = 100011, kTapNotice = 100020;
// The list is built again this often (removals asked elsewhere); a game without a cover looks
// for one again this often.
constexpr Uint32 kRebuildMs = 500, kCoverRetryMs = 5000;
const std::string kDot = "  \xC2\xB7  ";
const std::string kEllipsis = "\xE2\x80\xA6";

// Sizes on disk, for the app's life: worked out once per game and file list, off the UI thread.
struct SizeCache {
    std::mutex m;
    std::map<std::string, long long> bytes;   // by sizeKey
    bool running = false;                     // a worker is on it
};
std::shared_ptr<SizeCache> sizeCache() {
    static std::shared_ptr<SizeCache> cache = std::make_shared<SizeCache>();
    return cache;
}
std::string sizeKey(const Downloads::InstalledGame& g) {
    std::string key = g.gameUrl;
    for (const auto& f : g.files) key += '\n' + f;
    return key;
}

std::string baseName(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
// The folder a game's files are in ("GBA" for /mnt/SDCARD/Roms/GBA/Game.gba).
std::string folderOf(const Downloads::InstalledGame& g) {
    if (g.files.empty()) return "";
    const std::string& f = g.files.front();
    const size_t slash = f.find_last_of('/');
    return slash == std::string::npos ? "" : baseName(f.substr(0, slash));
}
std::string gamesCount(size_t n) { return std::to_string(n) + (n == 1 ? " game" : " games"); }
}  // namespace

LibraryScreen::LibraryScreen(Actions actions) : actions_(std::move(actions)) {}

LibraryScreen::~LibraryScreen() {
    for (auto& c : covers_) if (c.second) SDL_DestroyTexture(c.second);
}

bool LibraryScreen::isRemoving(const std::string& gameUrl) const {
    return LibraryIsRemoving(gameUrl, removing_, Downloads::App());
}

void LibraryScreen::rebuild(bool force) {
    const Uint32 now = SDL_GetTicks();
    if (!force && built_ && now - builtAt_ < kRebuildMs) return;
    built_ = true;
    builtAt_ = now;
    Downloads::Queue* q = Downloads::App();
    std::vector<Downloads::InstalledGame> all = q ? q->installedGames() : std::vector<Downloads::InstalledGame>{};
    std::set<std::string> listed;
    for (const auto& g : all) listed.insert(g.gameUrl);
    for (const auto& kv : removing_) if (!listed.count(kv.first)) all.push_back(kv.second);   // the queue forgot it already
    all.erase(std::remove_if(all.begin(), all.end(), [](const Downloads::InstalledGame& g) { return Downloads::IsArtEntry(g.consoleId); }),
              all.end());
    groups_.clear();
    for (auto& grp : GroupLibrary(std::move(all))) groups_.emplace_back(grp.consoleName, std::move(grp.games));
    games_.clear();
    for (const auto& grp : groups_) for (const auto& g : grp.second) games_.push_back(&g);
    sizes_.assign(games_.size(), -1);   // looked up again (known ones at once) at the next render

    // The focused game left (removed): the one now in its place, i.e. the next, else the last.
    int idx = -1;
    for (size_t i = 0; i < games_.size(); ++i) if (games_[i]->gameUrl == focusUrl_) idx = (int)i;
    if (idx < 0 && !games_.empty()) {
        idx = std::max(0, std::min(lastFocus_, (int)games_.size() - 1));
        if (!focusUrl_.empty()) reveal_ = true;
        focusUrl_ = games_[idx]->gameUrl;
    }
    if (idx >= 0) lastFocus_ = idx;
}

int LibraryScreen::focusIndex() const {
    for (size_t i = 0; i < games_.size(); ++i) if (games_[i]->gameUrl == focusUrl_) return (int)i;
    return games_.empty() ? -1 : 0;
}
const Downloads::InstalledGame* LibraryScreen::focusedGame() const {
    const int i = focusIndex();
    return i >= 0 ? games_[i] : nullptr;
}

void LibraryScreen::moveFocus(int delta) {
    const int i = focusIndex();
    if (i < 0) return;
    const int to = std::max(0, std::min((int)games_.size() - 1, i + delta));
    focusUrl_ = games_[to]->gameUrl;
    lastFocus_ = to;
    reveal_ = true;
}

// L / R: the first game of the previous / next console.
void LibraryScreen::jumpGroup(int delta) {
    const int i = focusIndex();
    if (i < 0) return;
    std::vector<int> starts;   // games_ index of each group's first game
    int at = 0, cur = 0;
    for (size_t gi = 0; gi < groups_.size(); ++gi) {
        starts.push_back(at);
        if (i >= at && i < at + (int)groups_[gi].second.size()) cur = (int)gi;
        at += (int)groups_[gi].second.size();
    }
    const int to = std::max(0, std::min((int)starts.size() - 1, cur + delta));
    focusUrl_ = games_[starts[to]]->gameUrl;
    lastFocus_ = starts[to];
    reveal_ = true;
}

void LibraryScreen::askRemove(const Downloads::InstalledGame& g) {
    if (isRemoving(g.gameUrl)) return;
    confirmUrl_ = g.gameUrl;
}

void LibraryScreen::confirmRemove() {
    const std::string url = confirmUrl_;
    confirmUrl_.clear();
    Downloads::Queue* q = Downloads::App();
    if (!q || isRemoving(url)) return;
    const Downloads::InstalledGame* game = nullptr;
    for (const auto* g : games_) if (g->gameUrl == url) game = g;
    if (!game) return;
    removing_[url] = *game;   // listed as "Removing…" until the worker reports back
    rebuild(true);            // `game` points into the list: not used past here
    std::weak_ptr<Results> results = results_;
    q->uninstallAsync(url, [results, url](bool ok, std::string message) {   // on the queue's worker
        auto r = results.lock();
        if (!r) return;   // the screen is gone
        std::lock_guard<std::mutex> l(r->m);
        r->done.push_back({url, ok, std::move(message)});
    });
}

// The worker's results, on the UI thread: the row goes; a failure is said.
void LibraryScreen::tick() {
    std::vector<Done> done;
    {
        std::lock_guard<std::mutex> l(results_->m);
        done.swap(results_->done);
    }
    for (const auto& d : done) {
        removing_.erase(d.gameUrl);
        if (!d.ok) notice_ = d.message;
    }
    if (!done.empty()) rebuild(true);   // the removed rows go now
}

void LibraryScreen::open(const Downloads::InstalledGame& g) {
    if (isRemoving(g.gameUrl) || !actions_.openGame) return;
    std::string key;
    SDL_Texture* cover = renderer_ ? coverFor(renderer_, g, key) : nullptr;
    const std::string logo = Sites::LogoPath(g.site);
    if (!logo.empty() && key == logo) cover = nullptr;   // the site's logo is no cover
    const Downloads::InstalledGame copy = g;   // openGame may change the screen stack
    actions_.openGame(copy, cover);
}

long long LibraryScreen::sizeOf(const Downloads::InstalledGame& g) {
    auto cache = sizeCache();
    const std::string key = sizeKey(g);
    std::lock_guard<std::mutex> l(cache->m);
    auto it = cache->bytes.find(key);
    if (it != cache->bytes.end()) return it->second;
    if (!cache->running) {   // one worker at a time works out everything not known yet
        std::vector<std::pair<std::string, Downloads::InstalledGame>> jobs;
        for (const auto* other : games_) {
            const std::string k = sizeKey(*other);
            if (!cache->bytes.count(k)) jobs.emplace_back(k, *other);
        }
        if (jobs.empty()) jobs.emplace_back(key, g);
        cache->running = true;
        auto sizer = actions_.sizeOf;
        std::thread([cache, jobs, sizer]() {
            for (const auto& j : jobs) {
                const long long n = sizer ? sizer(j.second) : SizeOnDisk(j.second.files);
                std::lock_guard<std::mutex> lock(cache->m);
                cache->bytes[j.first] = std::max(0LL, n);
            }
            std::lock_guard<std::mutex> lock(cache->m);
            cache->running = false;
        }).detach();
    }
    return -1;
}

SDL_Texture* LibraryScreen::coverFor(SDL_Renderer* renderer, const Downloads::InstalledGame& g, std::string& key) {
    // The cover the game list already cached (a pack cover is a local file), else the site's logo.
    // Resolved once per game (a stat per row per frame is slow on an SD card).
    const Uint32 now = SDL_GetTicks();
    auto known = coverPaths_.find(g.gameUrl);
    if (known == coverPaths_.end() || (!known->second.cover && now - known->second.at >= kCoverRetryMs)) {
        CoverPath resolved;
        resolved.at = now;
        struct stat st{};
        if (!g.coverUrl.empty()) {
            const std::string cached = Platform::IsLocalPath(g.coverUrl) ? g.coverUrl : ImageLoader::CachePath(g.coverUrl);
            if (stat(cached.c_str(), &st) == 0 && st.st_size > 0) { resolved.path = cached; resolved.cover = true; }
        }
        if (resolved.path.empty()) resolved.path = Sites::LogoPath(g.site);
        known = coverPaths_.insert_or_assign(g.gameUrl, resolved).first;
    }
    const std::string path = known->second.path;
    key = path;
    if (path.empty()) return nullptr;
    auto it = covers_.find(path);
    if (it != covers_.end()) return it->second;
    SDL_Texture* tex = nullptr;
    if (SDL_Surface* s = ImageLoader::Load(path)) {
        tex = SDL_CreateTextureFromSurface(renderer, s);
        SDL_FreeSurface(s);
        if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    covers_[path] = tex;
    return tex;
}

void LibraryScreen::showForScreenshot(const std::string& what) {
    rebuild(true);
    if (games_.empty()) return;
    if (what == "remove") askRemove(*games_.front());
    // "removing": the first game's row as while its files go (no worker: it stays so).
    if (what == "removing") { removing_[games_.front()->gameUrl] = *games_.front(); rebuild(true); }
}

bool LibraryScreen::scrollBy(int dyPixels) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, scroll_ - dyPixels));
    return true;
}

bool LibraryScreen::scrollToFraction(float fraction) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, fraction * maxScroll_));
    return true;
}

void LibraryScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (!notice_.empty()) { if (id == kTapNotice) notice_.clear(); return; }
    if (!confirmUrl_.empty()) {
        if (id == kTapConfirm) confirmRemove();
        else if (id == kTapKeep) confirmUrl_.clear();
        return;
    }
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    const int row = id / 10, button = id % 10;
    if (row < 0 || row >= (int)games_.size()) return;
    const Downloads::InstalledGame& g = *games_[row];
    focusUrl_ = g.gameUrl;
    lastFocus_ = row;
    reveal_ = true;   // a row cut by the band's edge scrolls fully into view
    if (button == 1) askRemove(g);
    else if (button == 0) open(g);
}

void LibraryScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const auto b = e.cbutton.button;
    if (!notice_.empty()) {
        if (b == BUTTON_A || b == BUTTON_B) notice_.clear();
        return;
    }
    if (!confirmUrl_.empty()) {
        if (b == BUTTON_A) confirmRemove();
        else if (b == BUTTON_B) confirmUrl_.clear();
        return;
    }
    switch (b) {
        case BUTTON_B: menuSystem.popScreen(); return;
        case BUTTON_DPAD_DOWN: moveFocus(1); break;
        case BUTTON_DPAD_UP: moveFocus(-1); break;
        case BUTTON_LEFTSHOULDER: jumpGroup(-1); break;
        case BUTTON_RIGHTSHOULDER: jumpGroup(1); break;
        case BUTTON_A: if (const auto* g = focusedGame()) open(*g); return;
        case BUTTON_X: if (const auto* g = focusedGame()) askRemove(*g); break;
        default: break;
    }
}

// ===================== Drawing ===================== //
void LibraryScreen::render(SDL_Renderer* r, TTF_Font*) {
    renderer_ = r;
    rebuild();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const ThemeColors& t = Theme::getInstance().colors();
    const int focusIdx = focusIndex();
    const Downloads::InstalledGame* focused = focusIdx >= 0 ? games_[focusIdx] : nullptr;

    // Backdrop: the focused game's cover.
    SDL_Texture* art = nullptr;
    std::string artKey;
    if (focused) {
        art = coverFor(r, *focused, artKey);
        if (!artKey.empty() && artKey == Sites::LogoPath(focused->site)) { art = nullptr; artKey.clear(); }
    }
    ui::Backdrop(r, art, artKey);

    // Sizes: asked for every game (the worker works them out once) until known; the total once all are.
    sizes_.resize(games_.size(), -1);
    const std::vector<long long>& sizes = sizes_;
    long long total = 0;
    bool allKnown = true;
    for (size_t i = 0; i < games_.size(); ++i) {
        if (sizes_[i] < 0) sizes_[i] = sizeOf(*games_[i]);
        if (sizes[i] < 0) allKnown = false;
        else total += sizes[i];
    }
    std::string eyebrow = gamesCount(games_.size());
    if (!games_.empty()) eyebrow += " \xC2\xB7 " + (allKnown ? Downloads::HumanSize(total) : kEllipsis);
    const SDL_Rect hr = ui::Header(r, eyebrow, "Library", 0, kTapBack);
    const int top = hr.y + hr.h + L.gap;
    const SDL_Rect band{0, top, W, std::max(1, H - L.footerH - top)};

    if (games_.empty()) {
        TTF_Font* hf = ui::Font(ui::Style::Heading);
        TTF_Font* bf = ui::Font(ui::Style::Body);
        const int cy = band.y + band.h / 2;
        RenderTextCentered(r, hf, "No games yet", W / 2, cy - TextHeight(hf) / 2, Color(t.textPrimary));
        int ly = cy + TextHeight(bf);   // wrapped: Portrait is narrow
        for (const auto& line : WrapText(bf, "Games you download with Plunder show up here.", W - 2 * M)) {
            RenderTextCentered(r, bf, line, W / 2, ly, Color(t.textSecondary));
            ly += TextHeight(bf);
        }
        ui::HintBar(r, {{"B", "Back"}});
        return;
    }

    // Layout: per console a heading, then its rows.
    TTF_Font* hf = ui::Font(ui::Style::Heading);
    TTF_Font* cf = ui::Font(ui::Style::Caption);
    const int rowH = kit.rowH, rowGap = ui::space::s3, inset = ui::space::s2;
    const int headH = TextHeight(hf) + ui::space::s2, groupGap = ui::space::s5;
    std::vector<int> headTops(groups_.size()), rowTops(games_.size()), groupOf(games_.size());
    int y = inset;
    {
        size_t gi = 0;
        for (size_t g = 0; g < groups_.size(); ++g) {
            if (g > 0) y += groupGap - rowGap;
            headTops[g] = y;
            y += headH;
            for (size_t k = 0; k < groups_[g].second.size(); ++k, ++gi) {
                rowTops[gi] = y;
                groupOf[gi] = (int)g;
                y += rowH + rowGap;
            }
        }
    }
    const int contentH = y - rowGap + inset;
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_ && focusIdx >= 0) {
        // The first game of a console brings its heading along.
        const bool first = focusIdx == 0 || groupOf[focusIdx - 1] != groupOf[focusIdx];
        const int from = first ? headTops[groupOf[focusIdx]] : rowTops[focusIdx];
        scroll_ = ui::RevealScroll((float)from, (float)(rowTops[focusIdx] + rowH - from), (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;
    const int rowW = W - 2 * M;
    const bool touch = TouchMode();
    const bool dialogOpen = !confirmUrl_.empty() || !notice_.empty();

    // The size as a chip at a row's end when, even beside a Remove button, the text keeps at least
    // half the row; else (Portrait) in the second line. Decided once, so every row looks the same.
    const int chipGap = ui::space::s3;
    const bool chips = ui::ListRowTextArea(SDL_Rect{M, 0, rowW, rowH}, true, {"Remove"},
                                           ui::ChipWidth("888 MB") + chipGap).w * 2 >= rowW;

    ui::ClipTo(r, band, band);
    for (size_t g = 0; g < groups_.size(); ++g) {
        const int hy = band.y + headTops[g] - off;
        if (hy + headH < band.y || hy > band.y + band.h) continue;
        const std::string count = gamesCount(groups_[g].second.size());
        const int countW = TextWidth(cf, count);
        DrawText(r, hf, Ellipsize(hf, groups_[g].first, rowW - countW - ui::space::s4), M, hy, t.textPrimary);
        DrawText(r, cf, count, M + rowW - countW, hy + (TextHeight(hf) - TextHeight(cf)) / 2, t.textSecondary);
    }
    for (size_t i = 0; i < games_.size(); ++i) {
        const Downloads::InstalledGame& g = *games_[i];
        const SDL_Rect row{M, band.y + rowTops[i] - off, rowW, rowH};
        if (row.y + row.h < band.y || row.y > band.y + band.h) continue;
        const bool isFocused = (int)i == focusIdx && !dialogOpen;
        const bool whole = row.y >= band.y && row.y + row.h <= band.y + band.h;
        const bool gone = isRemoving(g.gameUrl);
        std::string key;
        SDL_Texture* tex = coverFor(r, g, key);

        // Remove: a button on the focused row, and on every row in touch mode (no focus to show).
        std::vector<std::string> buttons;
        if (!gone && (touch || (int)i == focusIdx)) buttons.push_back("Remove");
        const std::string size = sizes[i] >= 0 ? Downloads::HumanSize(sizes[i]) : kEllipsis;
        const std::string folder = folderOf(g);
        const int chipW = ui::ChipWidth(size);
        const bool chip = chips && !gone;
        std::string sub;
        if (gone) sub = "Removing" + kEllipsis;
        else if (chip) sub = folder.empty() ? g.site : folder;
        else sub = folder.empty() ? size : size + kDot + folder;
        ui::ListRow(r, row, tex, g.title, sub, buttons, -1, isFocused, whole && !dialogOpen ? (int)i * 10 : -1, key,
                    chip ? chipW + chipGap : 0);
        if (chip) {
            const SDL_Rect text = ui::ListRowTextArea(row, tex != nullptr, buttons, chipW + chipGap);
            ui::Chip(r, text.x + text.w + chipGap, row.y + (row.h - kit.chipH) / 2, size);
        }
        if (!whole && !dialogOpen) ui::TouchIn(row, band, (int)i * 10);   // a cut row still takes a tap on its visible part
    }
    SDL_RenderSetClipRect(r, nullptr);

    if (maxScroll_ > 0) {
        const SDL_Rect track{W - M / 2 - 4, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scroll_ / maxScroll_);
        Touch::AddScrollbar(track);
    }

    // Overlays: the confirmation, or what went wrong.
    if (!notice_.empty()) {
        ui::Dialog(r, "Couldn't remove", {notice_}, {"OK"}, 0, kTapNotice);
        ui::HintBar(r, {{"A", "OK"}});
        return;
    }
    if (!confirmUrl_.empty()) {
        const Downloads::InstalledGame* game = nullptr;
        size_t gi = 0;
        for (size_t i = 0; i < games_.size(); ++i) if (games_[i]->gameUrl == confirmUrl_) { game = games_[i]; gi = i; }
        if (!game || isRemoving(confirmUrl_)) { confirmUrl_.clear(); }
        else {
            const std::string folder = folderOf(*game);
            std::vector<std::string> lines;
            lines.push_back(folder.empty() ? "These files will be deleted:" : "These files will be deleted from " + folder + ":");
            for (const auto& f : game->files) {
                if (lines.size() == 5) { lines.push_back("and " + std::to_string(game->files.size() - 4) + " more"); break; }
                lines.push_back(baseName(f));
            }
            if (sizes[gi] > 0) lines.push_back("That frees " + Downloads::HumanSize(sizes[gi]) + ".");
            ui::Dialog(r, "Remove " + game->title + "?", lines, {"Remove", "Keep"}, 0, kTapConfirm, ui::ButtonKind::Danger);
            ui::HintBar(r, {{"A", "Remove"}, {"B", "Keep"}});
            return;
        }
    }
    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (focused && !isRemoving(focused->gameUrl)) {
        hints.push_back({"A", "Open"});
        hints.push_back({"X", "Remove"});
    }
    hints.push_back({"B", "Back"});
    ui::HintBar(r, hints);
}
