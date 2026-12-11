#include "include/DownloadsScreen.h"
#include "../../downloads/GameParts.h"

#include <algorithm>
#include <sys/stat.h>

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

using namespace UiUtils;
using Downloads::State;

namespace {
constexpr int kRowH = 104, kRowGap = 10;
constexpr int kListTop = HEADER_H + 6;
int visibleRows() { return std::max(1, (SCREEN_H - FOOTER_H - 8 - kListTop + kRowGap) / (kRowH + kRowGap)); }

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

SDL_Texture* DownloadsScreen::coverFor(SDL_Renderer* renderer, const Downloads::Entry& e, bool& isLogo) {
    // The cover the game list already cached, else the site's logo.
    std::string path;
    isLogo = false;
    struct stat st{};
    if (!e.coverUrl.empty()) {
        // A pack cover is a local file; a site cover is in the image cache.
        std::string cached = e.coverUrl[0] == '/' ? e.coverUrl : ImageLoader::CachePath(e.coverUrl);
        if (stat(cached.c_str(), &st) == 0 && st.st_size > 0) path = cached;
    }
    if (path.empty() && Downloads::IsArtEntry(e.consoleId)) { path = "images/settingsmenu/artwork.png"; isLogo = true; }
    if (path.empty()) { path = Sites::LogoPath(e.site); isLogo = true; }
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
        case Action::Remove: q->remove(e.id); break;   // also deletes a failed download's partial files
        case Action::Retry: q->retry(e.id); break;
        case Action::Top: q->moveToTop(e.id); break;
    }
    focusAction_ = 0;
}

void DownloadsScreen::keepFocusVisible(int count) {
    auto list = entries();
    int idx = indexOf(list, focusId_);
    if (idx < scroll_) scroll_ = std::max(0, idx);
    if (idx >= scroll_ + visibleRows()) scroll_ = idx - visibleRows() + 1;
    scroll_ = std::max(0, std::min(scroll_, std::max(0, count - visibleRows())));
}

void DownloadsScreen::handleTap(int id, MenuSystem&) {
    auto list = entries();
    int row = id / 10, action = id % 10;
    if (row < 0 || row >= (int)list.size()) return;
    focusId_ = list[row].id;
    auto actions = ActionsFor(list[row].state);
    if (action < (int)actions.size()) act(list[row], actions[action]);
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
            if (idx >= 0) focusAction_ = std::min((int)ActionsFor(list[idx].state).size() - 1, focusAction_ + 1);
            focusAction_ = std::max(0, focusAction_);
            break;
        case BUTTON_A:
            if (idx >= 0) {
                auto actions = ActionsFor(list[idx].state);
                if (focusAction_ < (int)actions.size()) act(list[idx], actions[focusAction_]);
            }
            break;
        case BUTTON_X: {
            if (!q) break;
            bool anyPaused = std::any_of(list.begin(), list.end(), [](const Downloads::Entry& d) { return d.state == State::Paused; });
            if (anyPaused) q->resumeAll();
            else q->clearFinished();
            break;
        }
        default: return;
    }
    keepFocusVisible((int)entries().size());
}

void DownloadsScreen::render(SDL_Renderer* r, TTF_Font*) {
    pollHostCheck();
    const ThemeColors& t = Theme::getInstance().colors();
    auto list = entries();
    int active = 0;
    bool anyPaused = false, anyFinal = false;
    for (const auto& d : list) {
        active += d.state == State::Queued || d.state == State::Downloading || d.state == State::Finishing;
        anyPaused |= d.state == State::Paused;
        anyFinal |= isFinal(d.state);
    }
    DrawBackground(r);
    (void)active;
    DrawHeader(r, "Downloads");   // the downloads pill above says how many are active

    if (list.empty()) {
        RenderTextCentered(r, GetFont(20, true), "Nothing downloading", SCREEN_W / 2, SCREEN_H / 2 - 20, Color(t.textPrimary));
        RenderTextCentered(r, GetFont(17), "Games you download show up here.", SCREEN_W / 2, SCREEN_H / 2 + 14, Color(t.textSecondary));
        DrawHints(r, {{"B", "Back"}});
        return;
    }
    int focusIdx = indexOf(list, focusId_);
    if (focusIdx >= 0) focusId_ = list[focusIdx].id;
    keepFocusVisible((int)list.size());

    TTF_Font* titleFont = GetFont(19, true);
    TTF_Font* infoFont = GetFont(14);
    TTF_Font* lineFont = GetFont(15);
    TTF_Font* btnFont = GetFont(15, true);
    const int x = MARGIN_X, w = SCREEN_W - 2 * MARGIN_X - (list.size() > (size_t)visibleRows() ? 16 : 0);
    for (int i = 0; i < visibleRows() && scroll_ + i < (int)list.size(); ++i) {
        const int idx = scroll_ + i;
        const Downloads::Entry& d = list[idx];
        const bool focused = idx == focusIdx;
        SDL_Rect row{x, kListTop + i * (kRowH + kRowGap), w, kRowH};
        FillRoundedRect(r, row, 16, focused ? Lighten(t.backgroundDark, 0.08f) : WithAlpha(t.backgroundDark, 150));
        if (focused && !TouchMode()) DrawFocusRing(r, row, 16, t.accentPrimary, 2, 2);

        // Cover (cropped to fill) or the site's logo (whole, faded).
        SDL_Rect cover{row.x + 12, row.y + 10, 72, kRowH - 20};
        FillRoundedRect(r, cover, 10, Lighten(t.cardBackground, 0.05f));
        bool isLogo = false;
        if (SDL_Texture* tex = coverFor(r, d, isLogo)) {
            int tw = 0, th = 0;
            SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th);
            if (tw > 0 && th > 0) {
                if (!isLogo) {
                    SDL_Rect src{0, 0, tw, th};
                    float box = (float)cover.w / cover.h, img = (float)tw / th;
                    if (img > box) { int cw = (int)(th * box); src.x = (tw - cw) / 2; src.w = cw; }
                    else { int ch = (int)(tw / box); src.y = (th - ch) / 2; src.h = ch; }
                    SDL_SetTextureAlphaMod(tex, 255);
                    SDL_RenderCopy(r, tex, &src, &cover);
                } else {
                    float s = std::min((float)(cover.w - 10) / tw, (float)(cover.h - 10) / th);
                    SDL_Rect dst{0, 0, (int)(tw * s), (int)(th * s)};
                    dst.x = cover.x + (cover.w - dst.w) / 2;
                    dst.y = cover.y + (cover.h - dst.h) / 2;
                    SDL_SetTextureAlphaMod(tex, 170);
                    SDL_RenderCopy(r, tex, nullptr, &dst);
                }
            }
        }

        // Buttons on the right (their width decides how much room the text gets).
        auto actions = ActionsFor(d.state);
        if (focused && focusAction_ >= (int)actions.size()) focusAction_ = 0;   // the state changed
        int bx = row.x + row.w - 14;
        std::vector<SDL_Rect> buttons(actions.size());
        for (int a = (int)actions.size() - 1; a >= 0; --a) {
            int bw = std::max(96, TextWidth(btnFont, label(actions[a])) + 32);
            bx -= bw;
            buttons[a] = SDL_Rect{bx, row.y + (kRowH - 40) / 2, bw, 40};
            bx -= 10;
        }
        for (size_t a = 0; a < actions.size(); ++a) {
            const bool on = focused && (int)a == focusAction_ && !TouchMode();
            const bool danger = actions[a] == Action::Cancel || actions[a] == Action::Remove;
            SDL_Color tone = danger ? SDL_Color{239, 93, 93, 255} : t.accentPrimary;
            FillRoundedRect(r, buttons[a], 12, on ? tone : WithAlpha(tone, 36));
            if (on) DrawFocusRing(r, buttons[a], 12, tone, 2, 2);
            RenderTextCenteredInBox(r, btnFont, label(actions[a]), buttons[a],
                                    Color(on ? (danger ? SDL_Color{255, 255, 255, 255} : t.backgroundDark) : (danger ? tone : t.textPrimary)));
            Touch::AddItem(buttons[a], idx * 10 + (int)a);
        }

        // Title, console · site, progress.
        const int tx = cover.x + cover.w + 18, tw = bx - tx - 8;
        DrawText(r, titleFont, Ellipsize(titleFont, d.title, tw), tx, row.y + 12, t.textPrimary);
        std::string where = d.consoleName.empty() ? d.site : d.consoleName + "  \xC2\xB7  " + d.site;
        DrawText(r, infoFont, Ellipsize(infoFont, where, tw), tx, row.y + 38, t.textSecondary);
        const int ly = row.y + 64;
        if (d.state == State::Downloading || d.state == State::Finishing || d.state == State::Paused) {
            float p = d.bytesTotal > 0 ? std::min(1.0f, (float)d.bytesDone / (float)d.bytesTotal) : -1.0f;
            if (d.state == State::Finishing) p = -1.0f;
            const int barW = std::min(260, tw / 2);
            DrawProgressBar(r, SDL_Rect{tx, ly + 6, barW, 8}, d.state == State::Paused && p < 0 ? 0.0f : p);
            std::string text = d.state == State::Finishing ? d.status
                             : d.state == State::Paused ? (d.bytesDone > 0 ? "Paused \xC2\xB7 " + Downloads::ProgressLine(d) : std::string("Paused"))
                             : (p >= 0 ? std::to_string((int)(p * 100)) + "%  \xC2\xB7  " : "") + Downloads::ProgressLine(d);
            DrawText(r, lineFont, Ellipsize(lineFont, text, tw - barW - 14), tx + barW + 14, ly, t.textSecondary);
        } else {
            SDL_Color c = d.state == State::Failed ? SDL_Color{239, 93, 93, 255} : d.state == State::Done ? t.accentPrimary : t.textSecondary;
            std::string text = d.state == State::Done ? "\xE2\x9C\x93 " + d.status
                             : d.state == State::NeedsCheck && d.site == FitGirlScraper::kId
                                 ? (hostCheckFor_ == d.id ? std::string("Checking\xE2\x80\xA6") : std::string("Needs FuckingFast's check \xE2\x80\x94 press Retry"))
                             : d.state == State::NeedsCheck ? "Needs Vimm's human check \xE2\x80\x94 open the game and press Pass check, or Retry after Settings > Vimm's Lair"
                             : d.status;
            DrawText(r, lineFont, Ellipsize(lineFont, text, tw), tx, ly, c);
        }
    }
    if (list.size() > (size_t)visibleRows()) {
        int viewH = visibleRows() * (kRowH + kRowGap) - kRowGap;
        DrawScrollbar(r, SCREEN_W - MARGIN_X - 8, kListTop, viewH, (float)visibleRows() / list.size(),
                      (float)scroll_ / std::max(1, (int)list.size() - visibleRows()));
    }

    std::vector<Hint> hints{{"DPAD", "Move"}};
    if (focusIdx >= 0) {
        auto actions = ActionsFor(list[focusIdx].state);
        if (focusAction_ < (int)actions.size()) hints.push_back({"A", label(actions[focusAction_])});
    }
    if (anyPaused) hints.push_back({"X", "Resume all"});
    else if (anyFinal) hints.push_back({"X", "Clear finished"});
    hints.push_back({"B", "Back"});
    DrawHints(r, hints);
}
