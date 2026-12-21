// The Library (see include/LibraryScreen.h): the installed games by console and the PC stores'
// games, in tabs, on the UI kit.
// Everything that scrolls stays in the band between the header and ui::Layout().footerH (R17):
// drawing is clipped to it and touch targets only count for their part inside it.
#include "include/LibraryScreen.h"
#include "LibraryModel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <sys/stat.h>
#include <thread>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../scraper/Sites.h"
#include "../../stores/StoreLibrary.h"
#include "../../utils/include/HttpUtils.h"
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
// Touch ids: a game row is index * 10, its buttons index * 10 + 1 + i (ListRow's ids); a tab kTapTab + i.
constexpr int kTapBack = 100002, kTapConfirm = 100010, kTapKeep = 100011, kTapNotice = 100020, kTapView = 100030, kTapTab = 100100;

const char* viewName(LibraryScreen::View v) {
    return v == LibraryScreen::View::Grid ? "Grid" : v == LibraryScreen::View::Carousel ? "Carousel" : "List";
}
Uint32 viewIcon(LibraryScreen::View v) {
    return v == LibraryScreen::View::Grid ? Icon::ViewModule : v == LibraryScreen::View::Carousel ? Icon::ViewCarousel : Icon::ViewList;
}
// How long "Starting … in Steam" shows.
constexpr Uint32 kStatusMs = 4000;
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

// Two buttons would leave the title less than a third of the row.
bool narrowStoreRow(const SDL_Rect& row, bool icon, const std::vector<std::string>& buttons) {
    return ui::ListRowTextArea(row, icon, buttons).w * 3 < row.w;
}

const char* actionLabel(int a) {
    static const char* labels[] = {"Play", "Install", "Store page"};
    return labels[a];
}
}  // namespace

LibraryScreen::LibraryScreen(Actions actions) : actions_(std::move(actions)) {
    Stores::Refresh();   // the launchers' games, read again on a worker (the last list shows meanwhile)
    // The view chosen last time.
    if (FILE* f = std::fopen(Platform::AppPath("library-view.txt").c_str(), "rb")) {
        char buf[16] = {0};
        const size_t n = std::fread(buf, 1, sizeof buf - 1, f);
        std::fclose(f);
        const std::string v(buf, n);
        if (v.rfind("grid", 0) == 0) view_ = View::Grid;
        else if (v.rfind("carousel", 0) == 0) view_ = View::Carousel;
    }
}

void LibraryScreen::setView(View v) {
    view_ = v;
    reveal_ = true;
    carouselAt_ = 0;   // the carousel starts on the focus, not gliding from the start
    if (FILE* f = std::fopen(Platform::AppPath("library-view.txt").c_str(), "wb")) {
        const char* name = v == View::Grid ? "grid\n" : v == View::Carousel ? "carousel\n" : "list\n";
        std::fwrite(name, 1, std::strlen(name), f);
        std::fclose(f);
    }
}

void LibraryScreen::cycleView() {
    setView(view_ == View::List ? View::Grid : view_ == View::Grid ? View::Carousel : View::List);
}

void LibraryScreen::openItem(const Item& item) {
    if (item.dl) { open(*item.dl); return; }
    const Stores::StoreGame g = *item.st;   // opening may rebuild the list
    if (!actions_.openStoreGame) {
        const auto actions = storeActions(g);
        if (!actions.empty()) runStoreAction(g, actions.front());
        return;
    }
    std::string key;
    SDL_Texture* cover = renderer_ ? storeCover(renderer_, g, key) : nullptr;
    actions_.openStoreGame(g, cover);
}

std::vector<LibraryScreen::StoreAction> LibraryScreen::storeActions(const Stores::StoreGame& g) {
    std::vector<StoreAction> out;
    if (g.installed && !g.playUri.empty()) out.push_back(StoreAction::Play);
    if (!g.installed && !g.installUri.empty()) out.push_back(StoreAction::Install);
    if (!g.installed && !g.storeUri.empty()) out.push_back(StoreAction::StorePage);
    return out;
}

void LibraryScreen::runStoreAction(const Stores::StoreGame& g, StoreAction a) {
    const std::string& uri = a == StoreAction::Play ? g.playUri : a == StoreAction::Install ? g.installUri : g.storeUri;
    std::string error;
    if (!Stores::Launch(uri, error)) {
        noticeTitle_ = "Couldn't open " + g.title;
        notice_ = error;
        return;
    }
    const std::string launcher = g.via.empty() ? Stores::StoreName(g.store) : g.via;
    if (a == StoreAction::Play) status_ = "Starting " + g.title + " in " + launcher + kEllipsis;
    else if (a == StoreAction::Install) status_ = launcher + " is installing " + g.title;
    else status_ = "Opening the store page" + kEllipsis;
    statusAt_ = SDL_GetTicks();
}

void LibraryScreen::selectTab(const std::string& tab) {
    if (tab == tab_) return;
    tab_ = tab;
    scroll_ = 0;
    lastFocus_ = 0;
    focusUrl_.clear();
    reveal_ = true;
    rebuild(true);
}

void LibraryScreen::switchTab(int delta) {
    if (tabs_.size() < 2) return;
    int at = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i] == tab_) at = (int)i;
    const int to = (at + delta + (int)tabs_.size()) % (int)tabs_.size();
    selectTab(tabs_[to]);
}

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
    downloads_.clear();
    for (auto& grp : GroupLibrary(std::move(all))) {
        Group g;
        g.name = grp.consoleName;
        if (!grp.games.empty()) g.consoleId = grp.games.front().consoleId;
        g.dl = std::move(grp.games);
        downloads_.push_back(std::move(g));
    }
    // The store games: grouped by store (Stores::Games() is in store order, A-Z), again only
    // when the launchers were read again.
    const unsigned version = Stores::Version();
    if (!storesBuilt_ || version != storesVersion_) {
        storesBuilt_ = true;
        storesVersion_ = version;
        stores_.clear();
        for (auto& sg : Stores::Games()) {
            const std::string name = Stores::StoreName(sg.store);
            if (stores_.empty() || stores_.back().name != name) {
                Group g;
                g.name = name;
                g.store = true;
                stores_.push_back(std::move(g));
            }
            stores_.back().st.push_back(std::move(sg));
        }
    }

    // Tabs, and the chosen tab's groups.
    std::vector<LibraryTabGroup> tabGroups;
    std::vector<const Group*> every;
    for (const auto& g : downloads_) every.push_back(&g);
    for (const auto& g : stores_) every.push_back(&g);
    for (const Group* g : every) tabGroups.push_back({g->name, g->consoleId, g->store});
    tabs_ = LibraryTabs(tabGroups);
    if (std::find(tabs_.begin(), tabs_.end(), tab_) == tabs_.end()) tab_ = kLibraryTabAll;
    groups_.clear();
    games_.clear();
    for (size_t i = 0; i < every.size(); ++i) {
        if (!LibraryGroupInTab(tabGroups[i], tab_)) continue;
        groups_.push_back(every[i]);
        for (const auto& g : every[i]->dl) { Item it; it.dl = &g; games_.push_back(it); }
        for (const auto& g : every[i]->st) { Item it; it.st = &g; games_.push_back(it); }
    }
    sizes_.assign(games_.size(), -1);   // looked up again (known ones at once) at the next render

    // The focused game left (removed): the one now in its place, i.e. the next, else the last.
    int idx = -1;
    for (size_t i = 0; i < games_.size(); ++i) if (games_[i].key() == focusUrl_) idx = (int)i;
    if (idx < 0 && !games_.empty()) {
        idx = std::max(0, std::min(lastFocus_, (int)games_.size() - 1));
        if (!focusUrl_.empty()) reveal_ = true;
        focusUrl_ = games_[idx].key();
    }
    if (idx >= 0) lastFocus_ = idx;
}

int LibraryScreen::focusIndex() const {
    for (size_t i = 0; i < games_.size(); ++i) if (games_[i].key() == focusUrl_) return (int)i;
    return games_.empty() ? -1 : 0;
}
const LibraryScreen::Item* LibraryScreen::focusedItem() const {
    const int i = focusIndex();
    return i >= 0 ? &games_[i] : nullptr;
}

void LibraryScreen::moveFocus(int delta) {
    const int i = focusIndex();
    if (i < 0) return;
    const int to = std::max(0, std::min((int)games_.size() - 1, i + delta));
    focusUrl_ = games_[to].key();
    lastFocus_ = to;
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
    for (const auto& it : games_) if (it.dl && it.dl->gameUrl == url) game = it.dl;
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
    if (openStoreForShot_ && renderer_) {   // the first installed store game's page (screenshots)
        openStoreForShot_ = false;
        for (const auto& it : games_)
            if (it.st && it.st->installed) { const Item item = it; openItem(item); return; }
    }
    std::vector<Done> done;
    {
        std::lock_guard<std::mutex> l(results_->m);
        done.swap(results_->done);
    }
    for (const auto& d : done) {
        removing_.erase(d.gameUrl);
        if (!d.ok) { notice_ = d.message; noticeTitle_ = "Couldn't remove"; }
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
        for (const auto& other : games_) {
            if (!other.dl) continue;
            const std::string k = sizeKey(*other.dl);
            if (!cache->bytes.count(k)) jobs.emplace_back(k, *other.dl);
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
    return texture(renderer, path);
}

// A store game's cover: the launcher's own file, else a downloaded one (fetched once, on a
// worker; until it is there, none).
SDL_Texture* LibraryScreen::storeCover(SDL_Renderer* renderer, const Stores::StoreGame& g, std::string& key) {
    const Uint32 now = SDL_GetTicks();
    const std::string id = g.key();
    auto known = coverPaths_.find(id);
    if (known == coverPaths_.end() || (!known->second.cover && now - known->second.at >= kCoverRetryMs)) {
        CoverPath resolved;
        resolved.at = now;
        struct stat st{};
        if (!g.coverPath.empty() && stat(g.coverPath.c_str(), &st) == 0 && st.st_size > 0) {
            resolved.path = g.coverPath;
            resolved.cover = true;
        } else if (!g.coverUrl.empty()) {
            const std::string cached = ImageLoader::CachePath(g.coverUrl);
            if (stat(cached.c_str(), &st) == 0 && st.st_size > 0) {
                resolved.path = cached;
                resolved.cover = true;
            } else {
                auto dl = coverDownloads_;
                std::lock_guard<std::mutex> l(dl->m);
                if (!dl->running.count(g.coverUrl)) {   // once per URL for the screen's life
                    dl->running[g.coverUrl] = true;
                    const std::string url = g.coverUrl;
                    std::thread([url, cached]() { HttpUtils::downloadImage(url, cached); }).detach();
                }
            }
        }
        known = coverPaths_.insert_or_assign(id, resolved).first;
    }
    key = known->second.path;
    return texture(renderer, key);
}

SDL_Texture* LibraryScreen::coverFor(SDL_Renderer* renderer, const Item& item, std::string& key) {
    return item.dl ? coverFor(renderer, *item.dl, key) : storeCover(renderer, *item.st, key);
}

SDL_Texture* LibraryScreen::texture(SDL_Renderer* renderer, const std::string& path) {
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
    if (what == "pc") { selectTab(kLibraryTabPc); return; }
    if (what == "grid") { view_ = View::Grid; return; }   // not saved: a screenshot's choice
    if (what == "carousel") { view_ = View::Carousel; carouselAt_ = 0; return; }
    if (what == "store-game") { openStoreForShot_ = true; return; }   // once drawn (its cover loaded): tick()
    const Downloads::InstalledGame* first = nullptr;
    for (const auto& it : games_) if (it.dl && !first) first = it.dl;
    if (!first) return;
    if (what == "remove") askRemove(*first);
    // "removing": the first game's row as while its files go (no worker: it stays so).
    if (what == "removing") { removing_[first->gameUrl] = *first; rebuild(true); }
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
    if (id == kTapView) { cycleView(); return; }
    if (id >= kTapTab && id < kTapTab + (int)tabs_.size()) { selectTab(tabs_[id - kTapTab]); return; }
    const int row = id / 10, button = id % 10;
    if (row < 0 || row >= (int)games_.size()) return;
    const Item item = games_[row];
    if (view_ != View::List) {   // a cover: the first tap chooses it, a tap on the chosen one opens it
        const bool chosen = row == focusIndex();
        focusUrl_ = item.key();
        lastFocus_ = row;
        reveal_ = true;
        if (chosen) openItem(item);
        return;
    }
    focusUrl_ = item.key();
    lastFocus_ = row;
    reveal_ = true;   // a row cut by the band's edge scrolls fully into view
    if (item.st) {
        const Stores::StoreGame g = *item.st;   // an action may rebuild the list
        const auto actions = storeActions(g);
        if (button >= 1 && button - 1 < (int)actions.size()) runStoreAction(g, actions[button - 1]);
        else if (button == 0) openItem(item);   // the row itself: the game's page
        return;
    }
    if (button == 1) askRemove(*item.dl);
    else if (button == 0) open(*item.dl);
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
        case BUTTON_START: cycleView(); break;
        case BUTTON_DPAD_DOWN: moveFocus(view_ == View::Grid ? gridCols_ : view_ == View::Carousel ? 0 : 1); break;
        case BUTTON_DPAD_UP: moveFocus(view_ == View::Grid ? -gridCols_ : view_ == View::Carousel ? 0 : -1); break;
        case BUTTON_DPAD_RIGHT: if (view_ != View::List) moveFocus(1); break;
        case BUTTON_DPAD_LEFT: if (view_ != View::List) moveFocus(-1); break;
        case BUTTON_LEFTSHOULDER: switchTab(-1); break;
        case BUTTON_RIGHTSHOULDER: switchTab(1); break;
        case BUTTON_A:
            if (const Item* it = focusedItem()) { const Item item = *it; openItem(item); }
            return;
        case BUTTON_X:
            if (const Item* it = focusedItem()) if (it->dl) askRemove(*it->dl);
            break;
        case BUTTON_Y:
            if (const Item* it = focusedItem()) {
                if (it->st && !it->st->storeUri.empty()) { const Stores::StoreGame g = *it->st; runStoreAction(g, StoreAction::StorePage); }
            }
            break;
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
    const Item* focused = focusIdx >= 0 ? &games_[focusIdx] : nullptr;

    // Backdrop: the focused game's cover.
    SDL_Texture* art = nullptr;
    std::string artKey;
    if (focused) {
        art = coverFor(r, *focused, artKey);
        if (focused->dl && !artKey.empty() && artKey == Sites::LogoPath(focused->dl->site)) { art = nullptr; artKey.clear(); }
    }
    ui::Backdrop(r, art, artKey);

    // Sizes: asked for every download (the worker works them out once) until known; a store
    // game's comes from its launcher (-2: none). The total once all downloads' are known.
    sizes_.resize(games_.size(), -1);
    const std::vector<long long>& sizes = sizes_;
    long long total = 0;
    bool allKnown = true;
    for (size_t i = 0; i < games_.size(); ++i) {
        if (sizes_[i] == -1) {
            if (games_[i].dl) sizes_[i] = sizeOf(*games_[i].dl);
            else sizes_[i] = games_[i].st->installed && games_[i].st->sizeBytes >= 0 ? games_[i].st->sizeBytes : -2;
        }
        if (sizes[i] == -1) allKnown = false;
        else if (sizes[i] > 0) total += sizes[i];
    }
    std::string eyebrow = gamesCount(games_.size());
    if (!games_.empty() && total > 0) eyebrow += " \xC2\xB7 " + (allKnown ? Downloads::HumanSize(total) : kEllipsis);
    else if (!games_.empty() && !allKnown) eyebrow += " \xC2\xB7 " + kEllipsis;
    // The view button at the header's right: the view it's in, Select (or a tap) changes it.
    const ui::ButtonKind viewKind = L.cls == ui::SizeClass::Portrait ? ui::ButtonKind::Icon : ui::ButtonKind::Secondary;
    const int viewW = ui::ButtonWidth(viewKind, viewIcon(view_), viewName(view_));
    // Portrait: at the tabs' row's end (the header's right has the downloads pill).
    const bool viewInTabs = L.cls == ui::SizeClass::Portrait && !games_.empty();
    const SDL_Rect hr = ui::Header(r, eyebrow, "Library", games_.empty() || viewInTabs ? 0 : viewW + ui::space::s3, kTapBack);
    if (!games_.empty() && !viewInTabs)
        ui::Button(r, W - M - viewW, hr.y + (hr.h - kit.buttonH) / 2, viewKind, viewIcon(view_), viewName(view_), false, kTapView);
    int top = hr.y + hr.h + L.gap;
    const int tabsReserve = viewInTabs ? viewW + ui::space::s3 : 0;
    if (viewInTabs)
        ui::Button(r, W - M - viewW, top + (kit.chipH - kit.buttonH) / 2, viewKind, viewIcon(view_), viewName(view_), false, kTapView);

    // Tabs: All, PC, the consoles; chips in a row, scrolled so the chosen one shows.
    if (tabs_.size() > 1) {
        const int gap = ui::space::s2;
        std::vector<int> xs;
        int x = 0, chosenX = 0, chosenW = 0;
        for (const auto& tab : tabs_) {
            xs.push_back(x);
            const int w = ui::ChipWidth(tab);
            if (tab == tab_) { chosenX = x; chosenW = w; }
            x += w + gap;
        }
        const int avail = W - 2 * M - tabsReserve, totalW = x - gap;
        int shift = 0;
        if (totalW > avail) shift = std::max(0, std::min(totalW - avail, chosenX + chosenW / 2 - avail / 2));
        const SDL_Rect strip{M, top, avail, kit.chipH};
        ui::ClipTo(r, strip, strip);
        for (size_t i = 0; i < tabs_.size(); ++i) {
            const int cx = M + xs[i] - shift;
            if (cx + ui::ChipWidth(tabs_[i]) < M || cx > M + avail) continue;
            ui::Chip(r, cx, top, tabs_[i], tabs_[i] == tab_, false, -1);
            ui::TouchIn(SDL_Rect{cx, top, ui::ChipWidth(tabs_[i]), kit.chipH}, strip, kTapTab + (int)i);
        }
        SDL_RenderSetClipRect(r, nullptr);
        top += kit.chipH + L.gap;
    } else if (viewInTabs) {
        top += std::max(kit.chipH, kit.buttonH) + L.gap;
    }
    const SDL_Rect band{0, top, W, std::max(1, H - L.footerH - top)};

    if (games_.empty()) {
        TTF_Font* hf = ui::Font(ui::Style::Heading);
        TTF_Font* bf = ui::Font(ui::Style::Body);
        const int cy = band.y + band.h / 2;
        const bool looking = Stores::Supported() && Stores::Loading();
        RenderTextCentered(r, hf, looking ? "Looking for your games" + kEllipsis : "No games yet", W / 2, cy - TextHeight(hf) / 2,
                           Color(t.textPrimary));
        int ly = cy + TextHeight(bf);   // wrapped: Portrait is narrow
#if defined(_WIN32)
        const char* storesHelp = "Games you download with Plunder show up here, and so do your Steam, Epic, GOG, EA, Ubisoft and itch.io games.";
#else
        const char* storesHelp = "Games you download with Plunder show up here, and so do your Steam, Heroic and Lutris games.";
#endif
        const std::string help = Stores::Supported() ? storesHelp : "Games you download with Plunder show up here.";
        for (const auto& line : WrapText(bf, help, W - 2 * M)) {
            RenderTextCentered(r, bf, line, W / 2, ly, Color(t.textSecondary));
            ly += TextHeight(bf);
        }
        ui::HintBar(r, {{"B", "Back"}});
        return;
    }

    const bool dialogOpen = !confirmUrl_.empty() || !notice_.empty();
    if (view_ == View::Grid) renderGrid(r, band, focusIdx, dialogOpen);
    else if (view_ == View::Carousel) renderCarousel(r, band, focusIdx, dialogOpen);
    else {
    // Layout: per group (console or store) a heading, then its rows.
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
            for (size_t k = 0; k < groups_[g]->size(); ++k, ++gi) {
                rowTops[gi] = y;
                groupOf[gi] = (int)g;
                y += rowH + rowGap;
            }
        }
    }
    const int contentH = y - rowGap + inset;
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_ && focusIdx >= 0) {
        // The first game of a group brings its heading along.
        const bool first = focusIdx == 0 || groupOf[focusIdx - 1] != groupOf[focusIdx];
        const int from = first ? headTops[groupOf[focusIdx]] : rowTops[focusIdx];
        scroll_ = ui::RevealScroll((float)from, (float)(rowTops[focusIdx] + rowH - from), (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;
    const int rowW = W - 2 * M;
    const bool touch = TouchMode();

    // The size as a chip at a row's end when, even beside two buttons, the text keeps at least
    // half the row; else (Portrait) in the second line. Decided once, so every row looks the same.
    const int chipGap = ui::space::s3;
    const bool chips = ui::ListRowTextArea(SDL_Rect{M, 0, rowW, rowH}, true, {"Install", "Store page"},
                                           ui::ChipWidth("888 MB") + chipGap).w * 2 >= rowW;

    ui::ClipTo(r, band, band);
    for (size_t g = 0; g < groups_.size(); ++g) {
        const int hy = band.y + headTops[g] - off;
        if (hy + headH < band.y || hy > band.y + band.h) continue;
        std::string count = gamesCount(groups_[g]->size());
        if (groups_[g]->store) {
            size_t inst = 0;
            for (const auto& sg : groups_[g]->st) inst += sg.installed ? 1 : 0;
            count += kDot + std::to_string(inst) + " installed";
        }
        const int countW = TextWidth(cf, count);
        DrawText(r, hf, Ellipsize(hf, groups_[g]->name, rowW - countW - ui::space::s4), M, hy, t.textPrimary);
        DrawText(r, cf, count, M + rowW - countW, hy + (TextHeight(hf) - TextHeight(cf)) / 2, t.textSecondary);
    }
    for (size_t i = 0; i < games_.size(); ++i) {
        const Item& item = games_[i];
        const SDL_Rect row{M, band.y + rowTops[i] - off, rowW, rowH};
        if (row.y + row.h < band.y || row.y > band.y + band.h) continue;
        const bool isFocused = (int)i == focusIdx && !dialogOpen;
        const bool whole = row.y >= band.y && row.y + row.h <= band.y + band.h;
        std::string key;
        SDL_Texture* tex = coverFor(r, item, key);
        const int touchId = whole && !dialogOpen ? (int)i * 10 : -1;

        if (item.st) {
            // A store game: Play, or Install / Store page; "Not installed" in the second line.
            const Stores::StoreGame& g = *item.st;
            std::vector<std::string> buttons;
            if (touch || (int)i == focusIdx)
                for (StoreAction a : storeActions(g)) buttons.push_back(actionLabel((int)a));
            // Narrow rows (Portrait): the first action only, so the title stays readable (a tap
            // on the row opens the store page then, Y on a controller).
            if (buttons.size() > 1 && narrowStoreRow(row, tex != nullptr, buttons)) buttons.resize(1);
            const bool chip = chips && sizes[i] > 0;
            const std::string size = sizes[i] > 0 ? Downloads::HumanSize(sizes[i]) : "";
            std::string sub = g.installed ? "Installed" : "Not installed";
            if (!g.via.empty() && g.via != Stores::StoreName(g.store)) sub += kDot + g.via;
            if (!chip && !size.empty()) sub = size + kDot + sub;
            const int chipW = chip ? ui::ChipWidth(size) : 0;
            const SDL_Color subColor = g.installed ? SDL_Color{0, 0, 0, 0} : t.textSecondary;
            ui::ListRow(r, row, tex, g.title, sub, buttons, -1, isFocused, touchId, key, chip ? chipW + chipGap : 0, subColor);
            if (chip) {
                const SDL_Rect text = ui::ListRowTextArea(row, tex != nullptr, buttons, chipW + chipGap);
                ui::Chip(r, text.x + text.w + chipGap, row.y + (row.h - kit.chipH) / 2, size);
            }
            if (!whole && !dialogOpen) ui::TouchIn(row, band, (int)i * 10);
            continue;
        }

        const Downloads::InstalledGame& g = *item.dl;
        const bool gone = isRemoving(g.gameUrl);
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
        ui::ListRow(r, row, tex, g.title, sub, buttons, -1, isFocused, touchId, key, chip ? chipW + chipGap : 0);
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
    }   // List

    // "Starting … in Steam": a few seconds, above the hints.
    if (!status_.empty() && SDL_GetTicks() - statusAt_ < kStatusMs) {
        const std::string text = Ellipsize(ui::Font(ui::Style::Caption), status_, W - 4 * M);
        ui::Pill(r, (W - ui::PillWidth(text)) / 2, H - L.footerH - kit.pillH - ui::space::s3, text, t.accentPrimary);
    } else {
        status_.clear();
    }

    // Overlays: the confirmation, or what went wrong.
    if (!notice_.empty()) {
        ui::Dialog(r, noticeTitle_.empty() ? "Couldn't remove" : noticeTitle_, {notice_}, {"OK"}, 0, kTapNotice);
        ui::HintBar(r, {{"A", "OK"}});
        return;
    }
    if (!confirmUrl_.empty()) {
        const Downloads::InstalledGame* game = nullptr;
        size_t gi = 0;
        for (size_t i = 0; i < games_.size(); ++i) if (games_[i].dl && games_[i].dl->gameUrl == confirmUrl_) { game = games_[i].dl; gi = i; }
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
    if (tabs_.size() > 1) hints.push_back({"LR", "Tabs"});
    if (focused && focused->dl && !isRemoving(focused->dl->gameUrl)) {
        hints.push_back({"A", "Open"});
        hints.push_back({"X", "Remove"});
    } else if (focused && focused->st) {
        hints.push_back({"A", "Open"});
        if (!focused->st->storeUri.empty()) hints.push_back({"Y", "Store page"});
    }
    hints.push_back({"START", "View"});
    hints.push_back({"B", "Back"});
    ui::HintBar(r, hints);
}
