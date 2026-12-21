#include "include/DownloadsScreen.h"
#include "include/AddTorrentScreen.h"
#include "../../downloads/GameParts.h"

#include <algorithm>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <thread>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../downloads/Downloads.h"
#include "../../net/FuckingFast.h"
#include "../../platform/Platform.h"
#include "../../scraper/Sites.h"
#include "../../scraper/FitGirl/include/FitGirlScraper.h"
#include "../../utils/include/ImageLoader.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/LayoutMath.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"

using namespace UiUtils;
using Downloads::State;

namespace {
constexpr int kTapBulk = 100000, kTapClear = 100001, kTapBack = 100002, kTapAddTorrent = 100003;   // above any row's id (row * 10 + 0..2)
constexpr Uint32 kProbeEveryMs = 5000;   // how often the free space is read again

// A clip that is the intersection of `want` and the band the content may use.
const char* label(DownloadsScreen::Action a) {
    switch (a) {
        case DownloadsScreen::Action::Pause: return "Pause";
        case DownloadsScreen::Action::Resume: return "Resume";
        case DownloadsScreen::Action::Cancel: return "Cancel";
        case DownloadsScreen::Action::Retry: return "Retry";
        case DownloadsScreen::Action::Top: return "Top";
        case DownloadsScreen::Action::Remove: return "Remove";
    }
    return "";
}
bool isFinal(State s) { return s == State::Done || s == State::Failed || s == State::Canceled; }

std::vector<Downloads::Entry> entries() {
    Downloads::Queue* q = Downloads::App();
    return q ? q->snapshot() : std::vector<Downloads::Entry>{};
}
int indexOf(const std::vector<Downloads::Entry>& list, int id) {
    for (size_t i = 0; i < list.size(); ++i) if (list[i].id == id) return (int)i;
    return list.empty() ? -1 : 0;
}
}  // namespace

std::vector<DownloadsScreen::Action> DownloadsScreen::ActionsFor(State state) {
    switch (state) {
        case State::Downloading: case State::Finishing: return {Action::Pause, Action::Cancel};
        case State::Queued: return {Action::Top, Action::Remove};
        case State::Paused: return {Action::Resume, Action::Cancel};
        case State::Failed: case State::NeedsCheck: return {Action::Retry, Action::Remove};
        case State::Done: case State::Canceled: return {};
    }
    return {};
}

DownloadsScreen::~DownloadsScreen() {
    if (hostCheckFor_ >= 0) {   // left with the check open: keep a passed result
        std::string cookies, userAgent;
        bool passed = false;
        if (Platform::TakeHostCheckResult(cookies, userAgent, passed) && passed) FuckingFast::SetSession(cookies, userAgent);
    }
    for (auto& c : covers_) if (c.second) SDL_DestroyTexture(c.second);
}

SDL_Texture* DownloadsScreen::coverFor(SDL_Renderer* renderer, const Downloads::Entry& e, bool& isLogo, std::string& key) {
    // The cover the game list already cached, else the site's logo.
    std::string path;
    isLogo = false;
    struct stat st{};
    if (!e.coverUrl.empty()) {
        // A pack cover is a local file; a site cover is in the image cache.
        std::string cached = Platform::IsLocalPath(e.coverUrl) ? e.coverUrl : ImageLoader::CachePath(e.coverUrl);
        if (stat(cached.c_str(), &st) == 0 && st.st_size > 0) path = cached;
    }
    if (path.empty() && Downloads::IsArtEntry(e.consoleId)) { path = "images/settingsmenu/artwork.png"; isLogo = true; }
    if (path.empty()) { path = Sites::LogoPath(e.site); isLogo = true; }
    if (path.empty()) return nullptr;
    key = path;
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

bool DownloadsScreen::needsHostCheck(const Downloads::Entry& e, Action a) const {
    if (e.site != FitGirlScraper::kId || e.parts.empty()) return false;
    if (a == Action::Retry && e.state == State::NeedsCheck) return true;
    return (a == Action::Retry || a == Action::Resume) && !FuckingFast::HasSession();   // after a restart
}

void DownloadsScreen::pollHostCheck() {
    if (hostCheckFor_ < 0) return;
    std::string cookies, userAgent;
    bool passed = false;
    if (!Platform::TakeHostCheckResult(cookies, userAgent, passed)) return;
    const int id = hostCheckFor_;
    hostCheckFor_ = -1;
    Downloads::Queue* q = Downloads::App();
    if (!passed || !q) return;   // not finished: the entry stays as it was
    FuckingFast::SetSession(cookies, userAgent);
    for (const auto& e : q->snapshot()) {
        if (e.id != id) continue;
        if (e.state == State::Paused) q->resume(id);
        else q->retry(id);
    }
}

void DownloadsScreen::act(const Downloads::Entry& e, Action a) {
    Downloads::Queue* q = Downloads::App();
    if (!q) return;
    if (needsHostCheck(e, a)) {
        if (hostCheckFor_ < 0 && Platform::CanVerifyInBrowser()) {
            hostCheckFor_ = e.id;
            Platform::PassHostCheck(e.parts[std::min<size_t>(e.currentPart, e.parts.size() - 1)].url);
        }
        focusAction_ = 0;
        return;
    }
    switch (a) {
        case Action::Pause: q->pause(e.id); break;
        case Action::Resume: q->resume(e.id); break;
        case Action::Cancel: q->cancel(e.id); break;
        // Remove is only offered on queued / failed rows (dropped at once), but one a worker has just started
        // is stopped first (Queue::remove marks it, the worker drops it later): that row says Removing…
        case Action::Remove: removing_.insert(e.id); q->remove(e.id); break;   // also deletes a failed download's partial files
        case Action::Retry: q->retry(e.id); break;
        case Action::Top: q->moveToTop(e.id); break;
    }
    focusAction_ = 0;
}

std::vector<DownloadsScreen::Action> DownloadsScreen::actionsOf(const Downloads::Entry& e) const {
    return transitionOf(e).empty() ? ActionsFor(e.state) : std::vector<Action>{};   // nothing to press while it happens
}

std::string DownloadsScreen::transitionOf(const Downloads::Entry& e) const {
    return Downloads::TransitionLabel(e, hostCheckFor_ == e.id, removing_.count(e.id) > 0);
}

void DownloadsScreen::bulk(const std::vector<Downloads::Entry>& list) {
    Downloads::Queue* q = Downloads::App();
    if (!q) return;
    switch (Downloads::BulkFor(list)) {
        case Downloads::BulkAction::PauseAll: q->pauseAll(); break;
        case Downloads::BulkAction::ResumeAll: q->resumeAll(); break;
        case Downloads::BulkAction::None: q->clearFinished(); break;
    }
}

// Where the downloads go: the ROM folder of what is in the queue, else the app's own folder.
long long DownloadsScreen::freeBytes(const std::vector<Downloads::Entry>& list) {
    const Uint32 now = SDL_GetTicks();
    if (!probe_->busy.load() && (probeAt_ == 0 || now - probeAt_ >= kProbeEveryMs)) {
        probeAt_ = now;
        std::string dir;
        for (const auto& e : list) {
            if (isFinal(e.state) || Downloads::IsArtEntry(e.consoleId)) continue;
            dir = Platform::RomDir(e.consoleId);
            if (!dir.empty()) break;
        }
        if (dir.empty()) dir = Platform::AppPath("downloads");
        probe_->busy = true;
        std::thread([probe = probe_, dir]() {   // statvfs can take a while on a slow card
            struct statvfs st{};
            probe->bytes = statvfs(dir.c_str(), &st) == 0 ? (long long)st.f_bavail * (long long)st.f_frsize : -1;
            probe->busy = false;
        }).detach();
    }
    return probe_->bytes.load();
}

bool DownloadsScreen::scrollBy(int dyPixels) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, scroll_ - dyPixels));
    return true;
}

bool DownloadsScreen::scrollToFraction(float fraction) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, fraction * maxScroll_));
    return true;
}

void DownloadsScreen::handleTap(int id, MenuSystem& menuSystem) {
    auto list = entries();
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id == kTapAddTorrent) { if (Downloads::TorrentsAvailable()) menuSystem.pushScreen(std::make_shared<AddTorrentScreen>()); return; }
    if (id == kTapBulk || id == kTapClear) {
        if (id == kTapClear) { if (Downloads::Queue* q = Downloads::App()) q->clearFinished(); }
        else if (Downloads::BulkFor(list) != Downloads::BulkAction::None) bulk(list);
        return;
    }
    const int row = id / 10, button = id % 10 - 1;   // a row's id, then its buttons' (ListRow's touch ids)
    if (row < 0 || row >= (int)list.size()) return;
    focusId_ = list[row].id;
    reveal_ = true;   // a row cut by the footer or header scrolls fully into view, its buttons tappable
    auto actions = actionsOf(list[row]);
    if (button >= 0 && button < (int)actions.size()) act(list[row], actions[button]);
}

void DownloadsScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    auto list = entries();
    Downloads::Queue* q = Downloads::App();
    int idx = indexOf(list, focusId_);
    switch (e.cbutton.button) {
        case BUTTON_B: menuSystem.popScreen(); return;
        case BUTTON_DPAD_DOWN:
            if (idx >= 0 && idx + 1 < (int)list.size()) { focusId_ = list[idx + 1].id; focusAction_ = 0; }
            break;
        case BUTTON_DPAD_UP:
            if (idx > 0) { focusId_ = list[idx - 1].id; focusAction_ = 0; }
            break;
        case BUTTON_DPAD_LEFT: focusAction_ = std::max(0, focusAction_ - 1); break;
        case BUTTON_DPAD_RIGHT:
            if (idx >= 0) focusAction_ = std::min((int)actionsOf(list[idx]).size() - 1, focusAction_ + 1);
            focusAction_ = std::max(0, focusAction_);
            break;
        case BUTTON_A:
            if (idx >= 0) {
                auto actions = actionsOf(list[idx]);
                if (focusAction_ < (int)actions.size()) act(list[idx], actions[focusAction_]);
            }
            break;
        case BUTTON_X:   // Pause all / Resume all (nothing when there is none)
            if (Downloads::BulkFor(list) != Downloads::BulkAction::None) bulk(list);
            break;
        case BUTTON_Y:
            if (q) q->clearFinished();
            break;
        case BUTTON_LEFTSHOULDER:   // Add torrent (builds with torrents)
            if (Downloads::TorrentsAvailable()) menuSystem.pushScreen(std::make_shared<AddTorrentScreen>());
            return;
        default: return;
    }
    reveal_ = true;
}

// ===================== Drawing ===================== //
void DownloadsScreen::render(SDL_Renderer* r, TTF_Font*) {
    pollHostCheck();
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const ThemeColors& t = Theme::getInstance().colors();
    auto list = entries();
    {   // Remove asked and the entry is gone: forget it
        std::set<int> still;
        for (const auto& d : list) if (removing_.count(d.id)) still.insert(d.id);
        removing_ = still;
    }
    bool anyFinal = false;
    const Downloads::Entry* shown = nullptr;   // the backdrop: the cover of what is downloading
    for (const auto& d : list) {
        anyFinal |= isFinal(d.state);
        if (!shown && d.state == State::Downloading) shown = &d;
    }
    const Downloads::BulkAction bulkAction = Downloads::BulkFor(list);

    // Backdrop
    SDL_Texture* art = nullptr;
    std::string artKey;
    if (shown) {
        bool logo = false;
        art = coverFor(r, *shown, logo, artKey);
        if (logo) art = nullptr;
    }
    ui::Backdrop(r, art, artKey);

    // Header: the summary above the title; Pause all / Resume all and Clear finished on the right
    // (under the downloads pill), on Portrait on a line of their own.
    const std::string bulkLabel = bulkAction == Downloads::BulkAction::PauseAll ? "Pause all" : "Resume all";
    const bool showBulk = bulkAction != Downloads::BulkAction::None, showClear = anyFinal;
    const bool showAdd = Downloads::TorrentsAvailable();
    const int bulkW = showBulk ? ui::ButtonWidth(ui::ButtonKind::Secondary, 0, bulkLabel) : 0;
    const int clearW = showClear ? ui::ButtonWidth(ui::ButtonKind::Secondary, 0, "Clear finished") : 0;
    const int addW = showAdd ? ui::ButtonWidth(ui::ButtonKind::Secondary, 0, "Add torrent") : 0;
    const int gap = ui::space::s3;
    const int buttonsW = addW + bulkW + clearW + gap * (std::max(0, (addW > 0) + (bulkW > 0) + (clearW > 0) - 1));
    const SDL_Rect hr = ui::Header(r, Downloads::SummaryLine(list, freeBytes(list)), "Downloads", portrait ? 0 : buttonsW + ui::space::s4, kTapBack);
    int top = hr.y + hr.h;
    if (buttonsW > 0) {
        int by = portrait ? top + gap : std::max(hr.y + hr.h - ui::Kit().buttonH, ui::kOverlayPillBottom + ui::space::s1);
        int bx = portrait ? M : W - M - buttonsW;
        if (showAdd) { ui::Button(r, bx, by, ui::ButtonKind::Secondary, 0, "Add torrent", false, kTapAddTorrent); bx += addW + gap; }
        if (showBulk) { ui::Button(r, bx, by, ui::ButtonKind::Secondary, 0, bulkLabel, false, kTapBulk); bx += bulkW + gap; }
        if (showClear) ui::Button(r, bx, by, ui::ButtonKind::Secondary, 0, "Clear finished", false, kTapClear);
        top = std::max(top, by + ui::Kit().buttonH);
    }
    top += L.gap;
    const SDL_Rect band{0, top, W, std::max(1, H - L.footerH - top)};

    if (list.empty()) {
        TTF_Font* hf = ui::Font(ui::Style::Heading);
        TTF_Font* bf = ui::Font(ui::Style::Body);
        const int cy = band.y + band.h / 2;
        RenderTextCentered(r, hf, "Nothing downloading", W / 2, cy - TextHeight(hf) / 2, Color(t.textPrimary));
        RenderTextCentered(r, bf, "Games you download show up here.", W / 2, cy + TextHeight(bf), Color(t.textSecondary));
        if (showAdd) ui::HintBar(r, {{"L", "Add torrent"}, {"B", "Back"}});
        else ui::HintBar(r, {{"B", "Back"}});
        return;
    }
    int focusIdx = indexOf(list, focusId_);
    if (focusIdx >= 0) focusId_ = list[focusIdx].id;

    // Rows: two lines, and the ones with a progress bar are a little taller.
    const int rowH = ui::Kit().rowH, barRowH = ui::ListRowBarHeight(rowH), rowGap = ui::space::s3, inset = ui::space::s2;
    auto hasBar = [](const Downloads::Entry& d) { return d.state == State::Downloading || d.state == State::Finishing || d.state == State::Paused; };
    // Portrait is too narrow for the buttons beside the text: they go in a line under the row.
    const int stripH = ui::Kit().buttonH + ui::space::s2;
    std::vector<int> tops(list.size()), heights(list.size()), strips(list.size());
    int y = inset;
    for (size_t i = 0; i < list.size(); ++i) {
        tops[i] = y;
        heights[i] = hasBar(list[i]) ? barRowH : rowH;
        strips[i] = portrait && !actionsOf(list[i]).empty() ? stripH : 0;
        y += heights[i] + strips[i] + rowGap;
    }
    const int contentH = y - rowGap + 2 * inset;
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_ && focusIdx >= 0) {
        scroll_ = ui::RevealScroll((float)tops[focusIdx], (float)(heights[focusIdx] + strips[focusIdx]), (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;
    const bool scrolls = maxScroll_ > 0;
    const int rowW = W - 2 * M;

    ui::ClipTo(r, band, band);
    for (size_t i = 0; i < list.size(); ++i) {
        const Downloads::Entry& d = list[i];
        const SDL_Rect row{M, band.y + tops[i] - off, rowW, heights[i]};
        if (row.y + row.h + strips[i] + inset < band.y || row.y - inset > band.y + band.h) continue;
        const bool focused = (int)i == focusIdx;
        const bool whole = row.y >= band.y && row.y + row.h + strips[i] <= band.y + band.h;

        bool isLogo = false;
        std::string key;
        SDL_Texture* tex = coverFor(r, d, isLogo, key);

        auto actions = actionsOf(d);
        if (focused && focusAction_ >= (int)actions.size()) focusAction_ = 0;   // the state changed
        std::vector<std::string> labels;
        for (Action a : actions) labels.push_back(label(a));

        const std::string where = d.consoleName.empty() ? d.site : d.consoleName + "  \xC2\xB7  " + d.site;
        const std::string trans = transitionOf(d);
        const std::string pct = d.bytesTotal > 0 ? std::to_string((int)(100 * std::min(d.bytesDone, d.bytesTotal) / d.bytesTotal)) + "%" : "";
        const std::string dot = "  \xC2\xB7  ";
        std::string sub;
        if (!trans.empty()) sub = trans;
        else switch (d.state) {
            case State::Downloading: sub = (pct.empty() ? "" : pct + dot) + Downloads::ProgressLine(d); break;
            case State::Finishing: sub = d.status.empty() ? "Installing\xE2\x80\xA6" : d.status; break;
            case State::Paused: sub = d.bytesDone > 0 ? "Paused" + dot + Downloads::ProgressLine(d) : "Paused"; break;
            case State::Queued: sub = "Waiting" + dot + where; break;
            case State::Done: sub = d.status; break;
            case State::NeedsCheck:
                sub = d.site == FitGirlScraper::kId ? "Needs FuckingFast's check \xE2\x80\x94 press Retry"
                                                    : "Needs Vimm's human check \xE2\x80\x94 open the game and press Pass check, or Retry after Settings > Vimm's Lair";
                break;
            default: sub = d.status; break;
        }
        SDL_Color tone{0, 0, 0, 0};
        Uint32 subIcon = 0;
        if (trans.empty()) switch (Downloads::ToneFor(d.state)) {
            case Downloads::Tone::Danger: tone = ui::Danger(); break;
            case Downloads::Tone::Warning: tone = ui::Warning(); break;
            case Downloads::Tone::Accent: tone = t.accentPrimary; subIcon = Icon::Check; break;
            case Downloads::Tone::Normal: break;
        }
        // Only a row wholly in the band takes its buttons' taps (R17); a cut one still takes a tap on its visible part.
        const std::vector<std::string> beside = strips[i] ? std::vector<std::string>{} : labels;
        ui::ListRow(r, row, tex, d.title, sub, beside, focused ? focusAction_ : -1, focused, whole ? (int)i * 10 : -1, key, 0, tone, subIcon);
        if (strips[i]) {   // the buttons, right-aligned under the row
            int bx = row.x + row.w;
            for (int b = (int)labels.size() - 1; b >= 0; --b) {
                bx -= ui::ButtonWidth(ui::ButtonKind::Secondary, 0, labels[b]);
                ui::Button(r, bx, row.y + row.h + ui::space::s2, ui::ButtonKind::Secondary, 0, labels[b],
                           focused && b == focusAction_, whole ? (int)i * 10 + 1 + b : -1);
                bx -= ui::space::s2;
            }
        }
        if (!whole) ui::TouchIn(row, band, (int)i * 10);
        if (hasBar(d)) {
            float p = d.bytesTotal > 0 ? std::min(1.0f, (float)d.bytesDone / (float)d.bytesTotal) : -1.0f;
            if (d.state == State::Finishing) p = -1.0f;
            if (d.state == State::Paused && p < 0) p = 0.0f;
            const SDL_Rect text = ui::ListRowTextArea(row, tex != nullptr, beside);
            const int barH = std::max(4, ui::Kit().chipH / 5);
            ui::Progress(r, SDL_Rect{text.x, row.y + row.h - ui::ListRowPad(row.h) - barH, text.w, barH}, p);
        }
    }
    SDL_RenderSetClipRect(r, nullptr);

    if (scrolls) {
        const int sx = W - M / 2 - 4;
        const SDL_Rect track{sx, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scroll_ / maxScroll_);
        Touch::AddScrollbar(track);
    }

    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (focusIdx >= 0) {
        auto actions = actionsOf(list[focusIdx]);
        if (focusAction_ < (int)actions.size()) hints.push_back({"A", label(actions[focusAction_])});
    }
    if (showBulk) hints.push_back({"X", bulkLabel});
    if (showClear) hints.push_back({"Y", "Clear finished"});
    if (showAdd) hints.push_back({"L", "Add torrent"});
    hints.push_back({"B", "Back"});
    ui::HintBar(r, hints);
}
