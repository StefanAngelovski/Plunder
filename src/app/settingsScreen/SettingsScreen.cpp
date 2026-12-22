// Settings (see include/SettingsScreen.h): the grouped list on the UI kit. Every change applies
// at once and is saved: config.json (ui::Prefs, the theme's accent), card_size.txt /
// cover_shape.txt (Art::SetCurrent*). Everything that scrolls stays above ui::Layout().footerH
// (R17; SettingsList clips to the band and keeps touch inside it).
#include "include/SettingsScreen.h"

#include <atomic>
#include <iostream>
#include <json-c/json.h>
#include <sys/stat.h>
#include <thread>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../themesScreen/include/ThemesScreen.h"
#include "../../Version.h"
#include "../../art/ArtPacks.h"
#include "../../art/CoverShape.h"
#include "../../platform/Platform.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"
#include "../../retro/RetroAccount.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../ui/Components.h"
#include "../../ui/Effects.h"
#include "../../ui/Layout.h"
#include "../../ui/Prefs.h"
#include "../../ui/Tokens.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/UpdateChecker.h"

using namespace UiUtils;
using SettingsModel::RowId;
using SettingsModel::UpdateState;

namespace {
constexpr int kTapBack = 100, kTapConfirm = 110;   // the dialog's buttons: kTapConfirm + i

std::string configPath() { return Platform::AppPath("config.json"); }
void savePrefs() {
    if (!ui::Prefs::Instance().Save(configPath())) std::cerr << "[Settings] couldn't save config.json" << std::endl;
}

std::string coverShapeLine(Art::CoverShape s) {
    switch (s) {
        case Art::CoverShape::Square: return "Square fits most consoles";
        case Art::CoverShape::Portrait: return "Tall, like DVD and Switch boxes";
        default: return "Wide, like screenshots and title screens";
    }
}

// The accent presets offered beside the theme's own (indices into Theme::accentPresets()): one that
// looks like the theme's own accent (Mint on the default teal) is left out, unless it is the
// chosen one, so no two swatches look the same.
std::vector<int> shownAccents() {
    const Theme& th = Theme::getInstance();
    const SDL_Color own = Theme::preset(th.getCurrentThemeId()).accentPrimary;
    std::vector<int> out;
    const auto& presets = Theme::accentPresets();
    for (size_t i = 0; i < presets.size(); ++i) {
        const SDL_Color c = presets[i].color;
        const int dr = c.r - own.r, dg = c.g - own.g, db = c.b - own.b;
        const bool close = dr * dr + dg * dg + db * db < 64 * 64;
        if (!close || th.accentId() == presets[i].id) out.push_back((int)i);
    }
    return out;
}

// Custom ROM folders: config.json's "rom_folders" with a folder set (one read, not one per console).
size_t countCustomFolders(const std::string& path) {
    size_t n = 0;
    if (json_object* cfg = json_object_from_file(path.c_str())) {
        json_object* folders = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folders", &folders) && json_object_is_type(folders, json_type_object)) {
            json_object_object_foreach(folders, key, val) {
                (void)key;
                const char* v = json_object_get_string(val);
                n += v && *v;
            }
        }
        json_object_put(cfg);
    }
    return n;
}
}  // namespace

// ===================== The update flow ===================== //
struct SettingsScreen::UpdateFlow {
    std::mutex m;
    UpdateState state = UpdateState::Idle;
    bool checked = false;
    bool seeded = false;      // took the start-up check's result (UpdateChecker::checkForUpdatesAsync)
    UpdateInfo info;
    std::string staged;       // the downloaded release asset, ready to install
    std::atomic<long> progress{0}, total{0};

    static std::shared_ptr<UpdateFlow> Get() {
        static std::shared_ptr<UpdateFlow> flow = std::make_shared<UpdateFlow>();
        return flow;
    }
};

SettingsModel::UpdateView SettingsScreen::updateView() const {
    auto f = UpdateFlow::Get();
    SettingsModel::UpdateView v;
    v.installed = PLUNDER_VERSION;
    std::lock_guard<std::mutex> l(f->m);
    v.state = f->state;
    v.checked = f->checked;
    v.latest = f->info.latestVersion;
    v.selfUpdates = Platform::SelfUpdates();
    const long total = f->total.load();
    if (f->state == UpdateState::Downloading && total > 0) v.percent = (int)(f->progress.load() * 100 / total);
    return v;
}

void SettingsScreen::pressUpdate() {
    if (actions_.offline) return;   // fixtures: no network
    auto f = UpdateFlow::Get();
    std::unique_lock<std::mutex> l(f->m);
    switch (f->state) {
        case UpdateState::Idle:
        case UpdateState::Error:
            f->state = UpdateState::Checking;
            l.unlock();
            std::thread([f]() {
                UpdateInfo info = UpdateChecker::checkForUpdates();
                std::lock_guard<std::mutex> lock(f->m);
                f->info = info;
                if (!info.errorMessage.empty()) {
                    f->state = UpdateState::Error;
                    std::cerr << "[Settings] Update check error: " << info.errorMessage << std::endl;
                } else {
                    f->state = info.updateAvailable ? UpdateState::UpdateAvailable : UpdateState::Idle;
                    f->checked = true;
                }
            }).detach();
            return;
        case UpdateState::UpdateAvailable: {
            if (!Platform::SelfUpdates()) return;   // updated by the package manager / Flatpak
            const UpdateInfo info = f->info;
            if (info.downloadUrl.empty()) { f->state = UpdateState::Error; return; }
            f->state = UpdateState::Downloading;
            f->progress = 0;
            f->total = info.assetSize;
            l.unlock();
            std::thread([f, info]() {
                const std::string out = UpdateChecker::getUpdateStagingDir() + "/" + info.assetName;
                const bool ok = UpdateChecker::downloadUpdate(info.downloadUrl, out, [f](long now, long total) {
                    f->progress = now;
                    if (total > 0) f->total = total;
                });
                const bool marked = ok && UpdateChecker::writeUpdateMarker(out, info.latestVersion);
                std::lock_guard<std::mutex> lock(f->m);
                if (marked) {
                    f->staged = out;
                    f->state = UpdateState::ReadyToInstall;
                    std::cerr << "[Settings] Update downloaded and ready to install" << std::endl;
                } else {
                    f->state = UpdateState::Error;
                    std::cerr << "[Settings] " << (ok ? "Failed to write update marker" : "Update download failed") << std::endl;
                }
            }).detach();
            return;
        }
        case UpdateState::ReadyToInstall: {
            const std::string path = f->staged;
            l.unlock();
            Platform::InstallUpdate(path);   // Linux: exits, launch.sh applies it; Android: the install dialog
            return;
        }
        default: return;   // busy
    }
}

// ===================== Account and folder lines ===================== //
// What these rows show is read from files (SD card): on a worker, when Settings opens and when it
// is back on top after a screen it opened (which may have changed it). Never on the UI thread.
void SettingsScreen::refreshFacts() {
    std::weak_ptr<Facts> weak = facts_;
    const std::string config = configPath();
    std::thread([weak, config]() {
        Facts f;
        f.archive = ArchiveAccount::IsLoggedIn();
        f.archiveName = f.archive ? ArchiveAccount::ScreenName() : "";
        f.vimm = VimmAccount::HasSession();
        {
            const Retro::Account acc = Retro::CurrentAccount();
            f.retro = !acc.token.empty();
            f.retroName = acc.user;
            f.retroPoints = acc.score;
        }
        f.customFolders = countCustomFolders(config);
        f.packs = Art::Packs().Installed().size();
        f.known = true;
        if (auto out = weak.lock()) {
            std::lock_guard<std::mutex> l(out->m);
            out->archive = f.archive;
            out->archiveName = f.archiveName;
            out->vimm = f.vimm;
            out->retro = f.retro;
            out->retroName = f.retroName;
            out->retroPoints = f.retroPoints;
            out->customFolders = f.customFolders;
            out->packs = f.packs;
            out->known = true;
        }
    }).detach();
}

// ===================== The cache ===================== //
std::string SettingsScreen::CacheDir() { return Platform::AppPath("cache"); }

void SettingsScreen::refreshCacheSize() {
    {
        std::lock_guard<std::mutex> l(cache_->m);
        cache_->bytes = -1;
    }
    std::weak_ptr<CacheState> weak = cache_;
    auto sizer = actions_.cacheBytes;
    std::thread([weak, sizer]() {
        const long long n = sizer ? sizer() : SettingsModel::DirBytes(CacheDir());
        if (auto c = weak.lock()) {
            std::lock_guard<std::mutex> l(c->m);
            c->bytes = n;
        }
    }).detach();
}

void SettingsScreen::clearCache() {
    {
        std::lock_guard<std::mutex> l(cache_->m);
        if (cache_->clearing) return;
        cache_->clearing = true;
        cache_->failed = false;
    }
    std::weak_ptr<CacheState> weak = cache_;
    const bool fake = (bool)actions_.cacheBytes;   // fixtures: nothing is deleted
    std::thread([weak, fake]() {
        bool ok = true;
        long long left = 0;   // < 0: keep the size shown (nothing was deleted)
        if (!fake) {
            const std::string dir = CacheDir();
            // Only ever the app's own cache folder (never "/cache" if the app folder were unknown).
            const bool safe = !Platform::AppDir().empty() && Platform::AppDir() != "/" && dir.size() > 6 &&
                              dir.compare(dir.size() - 6, 6, "/cache") == 0;
            if (safe) {
                ok = SettingsModel::ClearDirContents(dir);
                mkdir(dir.c_str(), 0755);
                mkdir((dir + "/images").c_str(), 0755);
                left = SettingsModel::DirBytes(dir);
                std::cerr << "[Settings] cache cleared" << (ok ? "" : " (some files couldn't be removed)") << std::endl;
            } else {
                ok = false;
                left = -1;
                std::cerr << "[Settings] cache not cleared: the app folder is unknown" << std::endl;
            }
        }
        if (auto c = weak.lock()) {
            std::lock_guard<std::mutex> l(c->m);
            c->clearing = false;
            c->failed = !ok;
            if (left >= 0) c->bytes = left;
        }
    }).detach();
}

// ===================== Screen ===================== //
SettingsScreen::SettingsScreen(Actions actions) : actions_(std::move(actions)) {
    android_ = std::string(Platform::Name()) == "Android";
    desktop_ = Platform::IsDesktopWindow();
    refreshCacheSize();
    refreshFacts();
    // The start-up check's result, once: an update it found can be downloaded from here.
    if (!actions_.offline && UpdateChecker::hasCheckedForUpdates()) {
        auto f = UpdateFlow::Get();
        std::lock_guard<std::mutex> l(f->m);
        if (!f->seeded && f->state == UpdateState::Idle && !f->checked) {
            const UpdateInfo info = UpdateChecker::getCachedInfo();
            if (info.errorMessage.empty()) {
                f->info = info;
                if (info.updateAvailable) f->state = UpdateState::UpdateAvailable;
                else f->checked = true;
            }
        }
        f->seeded = true;
    }
    list_.setGroups(buildRows());
}

std::vector<SettingsList::Group> SettingsScreen::buildRows() {
    using K = SettingsList::Kind;
    const ui::Prefs& prefs = ui::Prefs::Instance();
    Facts s;
    {
        std::lock_guard<std::mutex> l(facts_->m);
        s.archive = facts_->archive;
        s.archiveName = facts_->archiveName;
        s.vimm = facts_->vimm;
        s.retro = facts_->retro;
        s.retroName = facts_->retroName;
        s.retroPoints = facts_->retroPoints;
        s.customFolders = facts_->customFolders;
        s.packs = facts_->packs;
        s.known = facts_->known;
    }
    const SettingsModel::UpdateView uv = updateView();
    long long cacheBytes;
    bool clearing, failed;
    {
        std::lock_guard<std::mutex> l(cache_->m);
        cacheBytes = cache_->bytes;
        clearing = cache_->clearing;
        failed = cache_->failed;
    }
    // What Auto picks on this screen (the window's real pixels).
    int pxW = 1280, pxH = 720;
    if (SDL_Renderer* rr = renderer_) SDL_GetRendererOutputSize(rr, &pxW, &pxH);
    static const bool isTv = Platform::IsTv();
    const ui::SizeClass autoPick = ui::PickSizeClass(pxW, pxH, isTv, ui::SizeOverride::Auto, Platform::PrefersCompact());

    std::vector<SettingsList::Group> out;
    for (const auto& g : SettingsModel::Groups(android_, desktop_)) {
        SettingsList::Group group{g.name, {}};
        for (const auto& row : g.rows) {
            SettingsList::Item it;
            it.key = (int)row.id;
            it.title = row.title;
            it.options = SettingsModel::ChoiceLabels(row.id);
            switch (row.control) {
                case SettingsModel::Control::Choice: it.kind = K::Choice; break;
                case SettingsModel::Control::Toggle: it.kind = K::Toggle; break;
                case SettingsModel::Control::Swatches: it.kind = K::Swatches; break;
                case SettingsModel::Control::Open: it.kind = K::Open; break;
                case SettingsModel::Control::Action: it.kind = K::Button; break;
                case SettingsModel::Control::Slider: it.kind = K::Slider; break;
            }
            switch (row.id) {
                case RowId::InterfaceSize:
                    it.selected = (int)prefs.sizeOverride();
                    it.sub = SettingsModel::InterfaceSizeLine(autoPick);
                    break;
                case RowId::Zoom:
                    it.selected = ui::ZoomIndex(prefs.zoom());
                    it.sub = "Also Ctrl + and Ctrl \xE2\x88\x92, or Ctrl and the mouse wheel; Ctrl 0 resets";
                    break;
                case RowId::CardSize:
                    it.selected = (int)Art::CurrentCardSize();
                    it.sub = "How big covers are in game grids";
                    break;
                case RowId::CoverShape:
                    it.selected = (int)Art::CurrentCoverShape();
                    it.sub = coverShapeLine(Art::CurrentCoverShape());
                    break;
                case RowId::Theme:
                    it.value = ThemesScreen::ThemeName(Theme::getInstance().getCurrentThemeId());
                    it.sub = "Colours of the whole app";
                    break;
                case RowId::Accent: {
                    const Theme& th = Theme::getInstance();
                    const auto& presets = Theme::accentPresets();
                    it.swatches.push_back(Theme::preset(th.getCurrentThemeId()).accentPrimary);   // the theme's own
                    const std::vector<int> shown = shownAccents();
                    for (size_t k = 0; k < shown.size(); ++k) {
                        it.swatches.push_back(presets[shown[k]].color);
                        if (th.accentId() == presets[shown[k]].id) it.selected = (int)k + 1;
                    }
                    it.sub = it.selected == 0 ? "Glow, focus and buttons: the theme's own"
                                              : std::string("Glow, focus and buttons: ") + presets[shown[it.selected - 1]].name;
                    break;
                }
                case RowId::ReduceEffects:
                    it.selected = (int)prefs.reduceEffects();
                    it.sub = SettingsModel::ReduceEffectsLine(prefs.reduceEffects(), ui::EffectsFrameMonitor().slow());
                    break;
                case RowId::Rotation:
                    it.selected = (int)prefs.rotation();
                    it.sub = SettingsModel::RotationLine(prefs.rotation());
                    break;
                case RowId::IntroVideo:
                    it.on = !prefs.introDisabled();
                    it.sub = it.on ? "Plays when Plunder starts" : "Skipped when Plunder starts";
                    break;
                case RowId::InternetArchive:
                    it.sub = s.archive ? "Logged in" + (s.archiveName.empty() ? std::string() : " as " + s.archiveName)
                                       : "Log in for login-only games and ROM packs";
                    break;
                case RowId::Vimm:
                    it.sub = s.vimm ? "Session saved" : "Pass the human check for downloads";
                    break;
                case RowId::RetroAchievements:
                    it.sub = SettingsModel::RetroLine(s.retro, s.retroName, s.retroPoints);
                    break;
                case RowId::RomFolders:
                    it.sub = s.customFolders ? std::to_string(s.customFolders) + (s.customFolders == 1 ? " custom folder" : " custom folders")
                                             : "Where each console's games are saved";
                    break;
                case RowId::Artwork:
                    it.sub = s.packs ? std::to_string(s.packs) + (s.packs == 1 ? " cover pack installed" : " cover packs installed")
                                     : "Download box art per console";
                    break;
                case RowId::ClearCache:
                    it.sub = failed ? "Some files couldn't be removed" : SettingsModel::CacheLine(cacheBytes, clearing);
                    if (failed) it.subColor = ui::Danger();
                    it.button = clearing || cacheBytes == 0 ? "" : "Clear";
                    break;
                case RowId::CheckUpdates:
                    it.sub = SettingsModel::UpdateLine(uv);
                    it.button = actions_.offline && uv.state == UpdateState::Idle ? "Check" : SettingsModel::UpdateButton(uv);
                    if (uv.state == UpdateState::Error) it.subColor = ui::Danger();
                    else if (uv.state == UpdateState::UpdateAvailable || uv.state == UpdateState::ReadyToInstall)
                        it.subColor = Theme::getInstance().colors().accentPrimary;
                    break;
                case RowId::PatchNotes:
                    it.sub = "What's new in Plunder";
                    break;
            }
            // The account / folder lines until the worker has read them (a moment): "…", never a wrong state.
            const bool fact = row.id == RowId::InternetArchive || row.id == RowId::Vimm || row.id == RowId::RetroAchievements ||
                              row.id == RowId::RomFolders ||
                              row.id == RowId::Artwork;
            if (fact && !s.known) it.sub = "\xE2\x80\xA6";
            group.items.push_back(std::move(it));
        }
        out.push_back(std::move(group));
    }
    return out;
}

void SettingsScreen::apply(const SettingsList::Change& c) {
    ui::Prefs& prefs = ui::Prefs::Instance();
    switch ((RowId)c.key) {
        case RowId::InterfaceSize:
            prefs.setSizeOverride((ui::SizeOverride)c.value);
            savePrefs();
            if (actions_.relayout) actions_.relayout();   // the size class changes now
            break;
        case RowId::Zoom: {
            const std::vector<int>& steps = ui::ZoomSteps();
            prefs.setZoom(steps[std::max(0, std::min((int)steps.size() - 1, c.value))]);
            savePrefs();
            if (actions_.relayout) actions_.relayout();
            break;
        }
        case RowId::CardSize: Art::SetCurrentCardSize((Art::CardSize)c.value); break;
        case RowId::CoverShape: Art::SetCurrentCoverShape((Art::CoverShape)c.value); break;
        case RowId::Theme: if (actions_.openThemes) actions_.openThemes(); break;
        case RowId::Accent: {
            const auto& presets = Theme::accentPresets();
            const std::vector<int> shown = shownAccents();   // swatch k > 0 is presets[shown[k - 1]]
            Theme::getInstance().setAccent(c.value <= 0 || c.value > (int)shown.size() ? "" : presets[shown[c.value - 1]].id);
            break;
        }
        case RowId::ReduceEffects:
            prefs.setReduceEffects((ui::Tristate)c.value);
            if (prefs.reduceEffects() == ui::Tristate::Auto) ui::EffectsFrameMonitor().reset();   // the monitor decides afresh
            savePrefs();
            break;
        case RowId::Rotation:
            prefs.setRotation((ui::Rotation)c.value);
            savePrefs();
            Platform::SetRotation(ui::RequestedRotation(prefs.rotation(), Platform::HasBuiltInGamepad()));
            break;
        case RowId::IntroVideo:
            prefs.setIntroDisabled(c.value == 0);
            savePrefs();
            break;
        case RowId::InternetArchive: if (actions_.openArchive) actions_.openArchive(); break;
        case RowId::RetroAchievements: if (actions_.openRetro) actions_.openRetro(); break;
        case RowId::Vimm: if (actions_.openVimm) actions_.openVimm(); break;
        case RowId::RomFolders: if (actions_.openRomFolders) actions_.openRomFolders(); break;
        case RowId::Artwork: if (actions_.openArtwork) actions_.openArtwork(); break;
        case RowId::ClearCache: confirmClear_ = true; dialogFocus_ = 0; break;
        case RowId::CheckUpdates: pressUpdate(); break;
        case RowId::PatchNotes: if (actions_.openPatchNotes) actions_.openPatchNotes(); break;
    }
    // A screen opened from here may change the account / folder lines: re-read them on return.
    switch ((RowId)c.key) {
        case RowId::InternetArchive: case RowId::Vimm: case RowId::RetroAchievements: case RowId::RomFolders: case RowId::Artwork: refreshOnReturn_ = true; break;
        default: break;
    }
}

void SettingsScreen::showForScreenshot(const std::string& what) {
    list_.setGroups(buildRows());
    if (what == "scrolled") list_.revealKey((int)RowId::PatchNotes);
    if (what == "effects") list_.revealKey((int)RowId::ReduceEffects);
    if (what == "clear") {
        list_.revealKey((int)RowId::ClearCache);
        confirmClear_ = true;
        dialogFocus_ = 0;
    }
}

void SettingsScreen::tick() {}

bool SettingsScreen::scrollBy(int dyPixels) { return list_.scrollBy(dyPixels); }
bool SettingsScreen::scrollToFraction(float fraction) { return list_.scrollToFraction(fraction); }

void SettingsScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (confirmClear_) {
        if (id == kTapConfirm) { confirmClear_ = false; clearCache(); }
        else if (id == kTapConfirm + 1) confirmClear_ = false;
        return;
    }
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    SettingsList::Change c;
    bool changed = false;
    if (list_.tap(id, c, changed) && changed) apply(c);
}

void SettingsScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const auto b = e.cbutton.button;
    if (confirmClear_) {
        if (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) dialogFocus_ = 1 - dialogFocus_;
        else if (b == BUTTON_B) confirmClear_ = false;
        else if (b == BUTTON_A) {
            confirmClear_ = false;
            if (dialogFocus_ == 0) clearCache();
        }
        return;
    }
    if (b == BUTTON_B) { menuSystem.popScreen(); return; }
    SettingsList::Change c;
    bool changed = false;
    if (list_.handle(e, c, changed) && changed) apply(c);
}

// ===================== Drawing ===================== //
void SettingsScreen::render(SDL_Renderer* r, TTF_Font*) {
    renderer_ = r;
    // Only the top screen renders: the first frame after a screen opened from here closed.
    if (refreshOnReturn_) { refreshOnReturn_ = false; refreshFacts(); }
    list_.setGroups(buildRows());
    const ui::LayoutInfo& L = ui::Layout();
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, SettingsModel::UpdateEyebrow(updateView()), "Settings", 0, kTapBack);
    const int top = hr.y + hr.h + L.gap;
    const SDL_Rect band{0, top, SCREEN_W, std::max(1, SCREEN_H - L.footerH - top)};
    list_.render(r, band, !confirmClear_);

    if (confirmClear_) {
        long long bytes;
        {
            std::lock_guard<std::mutex> l(cache_->m);
            bytes = cache_->bytes;
        }
        std::string line = "Covers and media Plunder saved to show them faster";
        line += bytes > 0 ? " (" + SettingsModel::FormatBytes(bytes) + ")." : ".";
        ui::Dialog(r, "Clear the cache?", {line, "They download again when needed. Your games stay."}, {"Clear", "Keep"},
                   dialogFocus_, kTapConfirm, ui::ButtonKind::Danger);
        ui::HintBar(r, {{"A", dialogFocus_ == 0 ? "Clear" : "Keep"}, {"B", "Keep"}});
        return;
    }
    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (const SettingsList::Item* it = list_.focusedItem()) {
        switch (it->kind) {
            case SettingsList::Kind::Choice:
            case SettingsList::Kind::Slider:
            case SettingsList::Kind::Swatches: hints.push_back({"LR", "Change"}); break;
            case SettingsList::Kind::Toggle: hints.push_back({"A", it->on ? "Turn off" : "Turn on"}); break;
            case SettingsList::Kind::Open: hints.push_back({"A", "Open"}); break;
            case SettingsList::Kind::Button: if (!it->button.empty()) hints.push_back({"A", it->button}); break;
        }
    }
    hints.push_back({"B", "Back"});
    ui::HintBar(r, hints);
}
