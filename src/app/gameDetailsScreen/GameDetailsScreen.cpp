#include <cmath>
#include "../../art/CoverShape.h"
#include "../../utils/include/Touch.h"
#include "include/GameDetailsScreen.h"
#include "../../utils/include/ImageLoader.h"
#include "../../scraper/engine/Url.h"
#include <algorithm>
#include "../../utils/include/Theme.h"
#include "../../platform/Platform.h"
#include "../../net/FuckingFast.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../scraper/Vimm/include/VimmScraper.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../downloads/SiteStats.h"
#include "../../catalog/include/Catalog.h"
#include "../../scraper/Sites.h"
#include "../../art/ArtPacks.h"
#include "../../art/SteamMedia.h"
#include "../../net/Http.h"
#include <json-c/json.h>
#include "../../ui/Effects.h"
#include <set>

GameDetailsScreen::GameDetailsScreen(const GameDetails& details, SDL_Texture* iconTexture)
    : details(details), iconTexture(iconTexture), triedSession_(VimmAccount::Generation()) {
    tapped_ = details;
    // Initialize SDL_mixer for cancel sound
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) == 0) {
        mixerInitialized = true;
        Mix_AllocateChannels(16);
        cancelSound = Mix_LoadWAV("sounds/cancel.wav");
        if (cancelSound) Mix_VolumeChunk(cancelSound, MIX_MAX_VOLUME);
        if (!cancelSound) {
            printf("[Sound] Failed to load cancel sound: %s\n", Mix_GetError());
        }
    } else {
        printf("[Sound] SDL_mixer init failed: %s\n", Mix_GetError());
    }
}

GameDetailsScreen::~GameDetailsScreen() {
    if (hostCheckOpen_) {   // left the page with the check open: keep a passed result, drop the rest
        std::string cookies, userAgent;
        bool passed = false;
        if (Platform::TakeHostCheckResult(cookies, userAgent, passed) && passed) FuckingFast::SetSession(cookies, userAgent);
    }
    if (placeholder_) SDL_DestroyTexture(placeholder_);
    for (auto* t : shots_) if (t) SDL_DestroyTexture(t);
    for (SDL_Texture* t : {heroTex_, logoTex_, trailerThumb_, blurTex_, coverCard_}) if (t) SDL_DestroyTexture(t);
    for (auto* t : tileTex_) if (t) SDL_DestroyTexture(t);
    if (cancelSound) {
        Mix_FreeChunk(cancelSound);
        cancelSound = nullptr;
    }
    if (mixerInitialized) {
        Mix_CloseAudio();
        mixerInitialized = false;
    }
}

// Helper for restoring music volume after cancel sound
static void RestoreMusicVolume() {
    Mix_VolumeMusic(MIX_MAX_VOLUME);
}

// Helper: modal showing a download result or error message.
static void RenderDownloadPopup(SDL_Renderer* renderer, const std::string& message, const std::string& title) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    DrawScrim(renderer);
    const int w = PanelWidth(760);
    const int x = (SCREEN_W - w) / 2;
    // Message dialog
    std::string lower = message;
    for (auto& ch : lower) ch = (char)std::tolower((unsigned char)ch);
    bool isError = lower.find("fail") != std::string::npos || lower.find("error") != std::string::npos ||
                   lower.find("no download") != std::string::npos || lower.find("cancel") != std::string::npos ||
                   lower.find("couldn't") != std::string::npos;
    TTF_Font* bodyFont = GetFont(18);
    std::vector<std::string> lines = WrapText(bodyFont, message, w - 64);
    if (lines.size() > 6) lines.resize(6);
    int h = 150 + (int)lines.size() * 26;
    int y = (SCREEN_H - h) / 2 - 10;
    DrawPanel(renderer, SDL_Rect{x, y, w, h}, 24);
    SDL_Color tone = isError ? SDL_Color{239, 93, 93, 255} : t.accentPrimary;
    FillCircle(renderer, x + 50, y + 50, 18, WithAlpha(tone, 50));
    FillCircle(renderer, x + 50, y + 50, 7, tone);
    DrawText(renderer, GetFont(24, true), !title.empty() ? title : isError ? "Something went wrong" : "Download", x + 82, y + 34, t.textPrimary);
    int ty = y + 92;
    for (const auto& l : lines) { DrawText(renderer, bodyFont, l, x + 32, ty, t.textSecondary); ty += 26; }
    DrawHints(renderer, {{"A", "OK"}});
}

namespace {
// Is the colour light (dark text reads better on it)?
bool isLight(SDL_Color c) { return (c.r * 299 + c.g * 587 + c.b * 114) / 1000 > 160; }

std::string upperAscii(std::string s) {
    for (auto& ch : s) ch = (char)std::toupper((unsigned char)ch);
    return s;
}

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The first sentence or two of a description, for under the title.
std::string leadOf(const std::string& about) {
    std::string flat;
    for (char c : about) flat += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    flat = trimmed(flat);
    size_t end = 0;
    for (int sentences = 0; sentences < 2; ++sentences) {
        const size_t dot = flat.find(". ", end);
        if (dot == std::string::npos) { end = flat.size(); break; }
        end = dot + 1;
        if (end > 120) break;
    }
    return trimmed(flat.substr(0, end));
}

// tex cropped to fill box (centre), drawn with alpha.
void drawFill(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect& box, Uint8 alpha) {
    int tw = 0, th = 0;
    if (!tex || SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th) != 0 || tw <= 0 || th <= 0 || box.w <= 0 || box.h <= 0) return;
    SDL_Rect crop{0, 0, tw, th};
    const float want = (float)box.w / box.h, have = (float)tw / th;
    if (have > want) { crop.w = std::max(1, (int)(th * want)); crop.x = (tw - crop.w) / 2; }
    else { crop.h = std::max(1, (int)(tw / want)); crop.y = (th - crop.h) / 2; }
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopy(r, tex, &crop, &box);
    SDL_SetTextureAlphaMod(tex, 255);
}
}  // namespace

SDL_Texture* GameDetailsScreen::backdropSource() const {
    if (heroTex_) return heroTex_;
    // Retro games: the gameplay picture, else any screenshot, else the cover.
    for (int i = 0; i < kMaxShots; ++i) if (shots_[i] && shotCaptions_[i] == "Gameplay") return shots_[i];
    for (int i = 0; i < kMaxShots; ++i) if (shots_[i]) return shots_[i];
    return iconTexture;
}

// The page's backdrop: the art blurred and darkened behind everything; Steam's wide
// art sharp across the top, drifting up slower than the page and fading as it scrolls.
void GameDetailsScreen::renderBackdrop(SDL_Renderer* renderer, float scroll) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    const int W = SCREEN_W, H = SCREEN_H;
    const SDL_Color dark = t.backgroundDark;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 255);
    SDL_RenderClear(renderer);
    SDL_Texture* src = backdropSource();
    const bool fx = ui::EffectsOn();
    if (src != blurOf_ || (!fx && blurTex_)) {
        if (blurTex_) SDL_DestroyTexture(blurTex_);
        blurTex_ = (src && fx) ? MakeBlurredTexture(renderer, src) : nullptr;
        blurOf_ = fx ? src : nullptr;   // effects back on: blur again
    }
    if (blurTex_) drawFill(renderer, blurTex_, SDL_Rect{-40, -40, W + 80, H + 80}, 255);
    else if (src && fx) drawFill(renderer, src, SDL_Rect{0, 0, W, H}, 90);
    // Effects off: just the dark fill (the overlay below tints it).
    SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 150);
    SDL_Rect all{0, 0, W, H};
    SDL_RenderFillRect(renderer, &all);
    if (heroTex_) {
        // Full screen, its lower part fading into the blurred backdrop.
        const float fade = std::max(0.0f, 1.0f - scroll / 420.0f);
        if (fade > 0.0f) {
            SDL_Rect box{0, -(int)(scroll * 0.45f), W, H};
            drawFill(renderer, heroTex_, box, (Uint8)(255 * fade));
            FillVerticalGradient(renderer, SDL_Rect{0, box.y + H * 45 / 100, W, H * 55 / 100 + 2},
                                 WithAlpha(dark, 0), WithAlpha(dark, (Uint8)(150 * fade)));
        }
    }
    // Darker on the left, where the text is, and toward the bottom.
    FillHorizontalGradient(renderer, SDL_Rect{0, 0, W * 70 / 100, H}, WithAlpha(dark, 200), WithAlpha(dark, 0));
    FillVerticalGradient(renderer, SDL_Rect{0, H / 2, W, H / 2}, WithAlpha(dark, 0), WithAlpha(dark, 150));
}

void GameDetailsScreen::render(SDL_Renderer* renderer, TTF_Font* font) {
    (void)font;
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    pollMedia(renderer);
    const int W = SCREEN_W, H = SCREEN_H;
    const int M = std::max(MARGIN_X, W * 6 / 100);

    // Smooth scrolling toward the target (D-pad), or straight with the finger.
    {
        const Uint32 now = SDL_GetTicks();
        const float dt = pageTick_ ? std::min(0.1f, (now - pageTick_) / 1000.0f) : 0.0f;
        pageTick_ = now;
        pageScrollTarget_ = std::max(0.0f, std::min(pageScrollTarget_, pageMaxScroll_));
        pageScroll_ += (pageScrollTarget_ - pageScroll_) * (1.0f - std::exp(-dt * 14.0f));
        if (std::fabs(pageScrollTarget_ - pageScroll_) < 0.5f) pageScroll_ = pageScrollTarget_;
    }
    const int off = -(int)std::lround(pageScroll_);   // page y + off = screen y
    renderBackdrop(renderer, pageScroll_);

    using Downloads::State;
    const std::optional<Downloads::Entry> queued = queueEntry();
    const State qs = queued ? queued->state : State::Canceled;
    const bool downloading = qs == State::Downloading || qs == State::Finishing;
    const bool installed = qs == State::Done && queued && !queued->installedFiles.empty();
    const bool sourcesRow = showSourcesRow() && Sources::SwitchAllowed(queued ? std::optional<State>(qs) : std::nullopt, false, false);
    const std::string consoleLabel = StripTrailingCount(details.consoleName);
    const SDL_Color hi = t.textPrimary;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    const SDL_Color red{239, 93, 93, 255};

    // ---- The cover, on the right of the hero, when there's no wide art -------------------
    const bool art = heroTex_ != nullptr;
    int cardW = 0, cardH = 0;
    if (!art && iconTexture) {
        Art::FitCover(Art::CurrentCoverShape(), std::min(340, W * 28 / 100), 420, cardW, cardH);
        if (!coverCard_ || coverCardW_ != cardW || coverCardH_ != cardH) {
            if (coverCard_) SDL_DestroyTexture(coverCard_);
            coverCard_ = MakeRoundedTexture(renderer, iconTexture, cardW, cardH, 18);
            coverCardW_ = cardW;
            coverCardH_ = cardH;
        }
        SDL_Rect card{W - M - cardW, 80 + (470 - cardH) / 2 + off, cardW, cardH};
        DrawShadow(renderer, card, 18, 34, 170, 16);
        if (coverCard_) SDL_RenderCopy(renderer, coverCard_, nullptr, &card);
        else drawFill(renderer, iconTexture, card, 255);
        StrokeRoundedRect(renderer, card, 18, 1, WithAlpha(hi, 40));
    }
    const int textW = cardW > 0 ? W - 2 * M - cardW - 56 : std::min(W - 2 * M, std::max(560, W * 60 / 100));

    // ---- Hero text, from the bottom up: chips, summary, logo or title, console ------------
    const int btnH = 56, btnY = 458, statsY = 574;
    int y = btnY - 24;
    {
        std::vector<std::string> chips;
        std::string genres = mediaInfo_ && !mediaInfo_->genres.empty() ? mediaInfo_->genres : details.genre;
        std::stringstream in(genres);
        for (std::string g; std::getline(in, g, ',') && chips.size() < 3;) if (!trimmed(g).empty()) chips.push_back(trimmed(g));
        if (!chips.empty()) {
            TTF_Font* cf = GetFont(15, Weight::Medium);
            const int ch = 32;
            y -= ch;
            int cx = M;
            for (const auto& c : chips) {
                const int cw = TextWidth(cf, c) + 30;
                if (cx + cw > M + textW) break;
                FillRoundedRect(renderer, SDL_Rect{cx, y + off, cw, ch}, ch / 2, WithAlpha(hi, 28));
                StrokeRoundedRect(renderer, SDL_Rect{cx, y + off, cw, ch}, ch / 2, 1, WithAlpha(hi, 30));
                DrawText(renderer, cf, c, cx + 15, y + off + (ch - TextHeight(cf)) / 2, hi);
                cx += cw + 10;
            }
            y -= 18;
        }
        const std::string summary = mediaInfo_ && !mediaInfo_->summary.empty() ? mediaInfo_->summary : leadOf(details.about);
        if (!summary.empty()) {
            TTF_Font* sf = GetFont(17);
            const int lh = 25;
            std::vector<std::string> lines = WrapText(sf, ClampTextToLines(summary, sf, textW, 2), textW);
            if (lines.size() > 2) lines.resize(2);
            y -= (int)lines.size() * lh;
            for (size_t i = 0; i < lines.size(); ++i) DrawText(renderer, sf, lines[i], M, y + off + (int)i * lh, lo);
            y -= 16;
        }
        int lw = 0, lh = 0;
        if (logoTex_) SDL_QueryTexture(logoTex_, nullptr, nullptr, &lw, &lh);
        if (lw > 0 && lh > 0) {
            const float s = std::min((float)std::min(textW, 460) / lw, 140.0f / lh);
            SDL_Rect logo{M, 0, (int)(lw * s), (int)(lh * s)};
            y -= logo.h;
            logo.y = y + off;
            SDL_RenderCopy(renderer, logoTex_, nullptr, &logo);
            y -= 18;
        } else {
            TTF_Font* tf = GetFont(W >= 1100 ? 44 : 36, Weight::Bold);
            const std::string title = displayTitle();
            std::vector<std::string> lines = WrapText(tf, ClampTextToLines(title, tf, textW, 2), textW);
            if (lines.size() > 2) lines.resize(2);
            const int tlh = TextHeight(tf) - 4;
            y -= (int)lines.size() * tlh;
            for (size_t i = 0; i < lines.size(); ++i) DrawText(renderer, tf, lines[i], M, y + off + (int)i * tlh, hi);
            y -= 12;
        }
        if (!consoleLabel.empty()) {
            TTF_Font* ef = GetFont(14, Weight::Bold);
            DrawText(renderer, ef, upperAscii(consoleLabel), M, y - 20 + off, t.accentPrimary);
        }
    }

    // ---- Actions: the big Download button, then round icon buttons ----------------------
    actionIds_.clear();
    int bx = M;
    std::string primaryLabel;
    {
        const bool idle = !queued || qs == State::Canceled;
        const bool needsCheck = (idle && details.downloadUrl.empty() && !details.verifyUrl.empty()) || qs == State::NeedsCheck;
        const bool available = !idle || !details.downloadUrl.empty() || needsCheck;
        bool checking;
        {
            std::lock_guard<std::mutex> lock(refetch_->mutex);
            checking = refetch_->busy;
        }
        float progress = -1.0f;
        Uint32 icon = Icon::Download;
        if (downloading) {
            const auto& q = *queued;
            if (qs == State::Downloading && q.bytesTotal > 0) progress = std::min(1.0f, float(q.bytesDone) / float(q.bytesTotal));
            primaryLabel = qs == State::Finishing ? "Finishing\xE2\x80\xA6" :
                           progress >= 0.0f ? "Downloading " + std::to_string((int)(progress * 100)) + "%" : "Downloading\xE2\x80\xA6";
            icon = Icon::Downloading;
        } else if (!available) { primaryLabel = "Unavailable"; icon = Icon::Close; }
        else if (checking) { primaryLabel = "Loading\xE2\x80\xA6"; icon = Icon::Schedule; }
        else if (browserOpen_ || hostCheckOpen_) { primaryLabel = "Checking\xE2\x80\xA6"; icon = Icon::Schedule; }
        else if (needsCheck) { primaryLabel = "Pass check & download"; icon = Icon::Public; }
        else if (qs == State::Queued) { primaryLabel = "Queued"; icon = Icon::Schedule; }
        else if (qs == State::Paused) { primaryLabel = "Resume"; icon = Icon::Play; }
        else if (qs == State::Failed) { primaryLabel = "Retry"; icon = Icon::Refresh; }
        else if (qs == State::Done) { primaryLabel = "Installed"; icon = Icon::CheckCircle; }
        else primaryLabel = "Download";

        TTF_Font* bf = GetFont(19, Weight::SemiBold);
        const int bw = std::max(250, TextWidth(bf, primaryLabel) + 30 + 10 + 56);
        SDL_Rect b{bx, btnY + off, bw, btnH};
        const SDL_Color tone = qs == State::Failed ? red : t.accentPrimary;
        const bool focused = focusRow_ == 0 && actionIdx_ == 0 && !TouchMode();
        if (available) {
            DrawGlow(renderer, b, 18, 26, WithAlpha(tone, focused ? 150 : 80));
            if (downloading) {
                FillRoundedRect(renderer, b, 18, WithAlpha(tone, 80));
                if (progress > 0.0f) {
                    SDL_Rect done{b.x, b.y, (int)(b.w * progress), b.h};
                    SDL_RenderSetClipRect(renderer, &done);
                    FillRoundedRect(renderer, b, 18, tone);
                    SDL_RenderSetClipRect(renderer, nullptr);
                }
            } else {
                FillRoundedRect(renderer, b, 18, tone);
            }
            StrokeRoundedRect(renderer, b, 18, 1, WithAlpha(SDL_Color{255, 255, 255, 255}, 60));
        } else {
            FillRoundedRect(renderer, b, 18, WithAlpha(hi, 30));
        }
        if (focused) DrawFocusRing(renderer, b, 18, hi, 3, 4);
        const SDL_Color fg = !available ? t.textSecondary : isLight(tone) ? SDL_Color{14, 18, 22, 255} : SDL_Color{255, 255, 255, 255};
        const int inner = 28 + 10 + TextWidth(bf, primaryLabel);
        const int sx = b.x + (b.w - inner) / 2;
        DrawIcon(renderer, icon, sx + 14, b.y + b.h / 2, 28, fg);
        DrawText(renderer, bf, primaryLabel, sx + 38, b.y + (b.h - TextHeight(bf)) / 2, fg);
        Touch::AddItem(b, 0);
        actionIds_.push_back(0);
        bx += bw + 14;
    }
    auto iconButton = [&](int id, Uint32 icon, SDL_Color tint) {
        const int idx = (int)actionIds_.size();
        SDL_Rect r{bx, btnY + off, btnH, btnH};
        const bool focused = focusRow_ == 0 && actionIdx_ == idx && !TouchMode();
        FillRoundedRect(renderer, r, 18, WithAlpha(hi, focused ? 70 : 30));
        StrokeRoundedRect(renderer, r, 18, 1, WithAlpha(hi, 40));
        if (focused) DrawFocusRing(renderer, r, 18, hi, 3, 4);
        DrawIcon(renderer, icon, r.x + r.w / 2, r.y + r.h / 2, 28, tint);
        Touch::AddItem(r, id);
        actionIds_.push_back(id);
        bx += btnH + 12;
    };
    // While it downloads: Pause / Resume and Cancel, as on Downloads. The pause button stays
    // (as Resume) once paused, so Cancel never slides under a second press.
    if (downloading) iconButton(9, Icon::Pause, hi);
    else if (qs == State::Paused) iconButton(9, Icon::Play, hi);
    if (downloading || qs == State::Queued || qs == State::Paused) iconButton(10, Icon::Close, red);
    if (sourcesRow) iconButton(6, Icon::Layers, hi);
    if (canPlayTrailer()) iconButton(29, Icon::Movie, hi);
    if (installed) iconButton(3, Icon::Delete, red);
    actionIdx_ = std::max(0, std::min(actionIdx_, (int)actionIds_.size() - 1));

    // One line under the buttons: progress, why it failed / where it went, or the source.
    {
        std::string line;
        SDL_Color color = lo;
        if (downloading) {
            line = qs == State::Finishing ? queued->status : Downloads::ProgressLine(*queued);
        } else if ((qs == State::Failed || qs == State::Done || qs == State::NeedsCheck) && !queued->status.empty()) {
            line = queued->status;
            if (qs == State::Failed) color = red;
        } else if ((!queued || qs == State::Canceled) && details.downloadUrl.empty() && details.verifyUrl.empty() &&
                   !details.downloadNote.empty()) {
            // Unavailable: say why ("This item has no game file to download.").
            line = details.downloadNote;
            if (ranked_.size() > 1) line += " Another source may have it.";
        } else if (sourcesRow) {
            bool picking;
            {
                std::lock_guard<std::mutex> lock(best_->mutex);
                picking = best_->pickBusy;
            }
            line = picking ? "Loading\xE2\x80\xA6" : "From " + ranked_[activeSource_].source.site +
                   (fromReason_.empty() ? "" : " \xC2\xB7 " + fromReason_) + " \xC2\xB7 " + std::to_string(ranked_.size()) + " sources";
        }
        if (!line.empty()) {
            TTF_Font* lf = GetFont(15);
            DrawText(renderer, lf, Ellipsize(lf, line, W - 2 * M), M, btnY + btnH + 12 + off, color);
        }
    }

    // ---- Stats strip: icon, value, label, split by thin lines ----------------------------
    struct Stat { Uint32 icon; std::string value, label; };
    std::vector<Stat> stats, more;
    auto stat = [&](Uint32 icon, const std::string& v, const char* label) {
        std::string low = v;
        for (char& c : low) c = (char)std::tolower((unsigned char)c);
        if (v.empty() || low == "unknown" || low == "n/a" || low == "-") return;   // sites' placeholders
        (stats.size() < 4 ? stats : more).push_back({icon, v, label});
    };
    stat(Icon::Gamepad, consoleLabel, "Console");
    stat(Icon::SdCard, details.fileSize, "Size");
    stat(Icon::Calendar, details.releaseDate, "Released");
    stat(Icon::Public, details.language, "Region");
    if (ranked_.size() > 1) {
        std::set<std::string> sites;
        for (const auto& r : ranked_) sites.insert(r.source.site);
        stat(Icon::Hub, std::to_string(ranked_.size()) + (sites.size() > 1 ? " sites" : " uploads"), "Sources");
    }
    stat(Icon::Download, details.downloads, "Downloads");
    if (!stats.empty()) {
        const int n = (int)stats.size(), sw = (W - 2 * M) / n;
        TTF_Font* vf = GetFont(19, Weight::SemiBold);
        TTF_Font* lf = GetFont(14);
        for (int i = 0; i < n; ++i) {
            const int x0 = M + i * sw, pad = i ? 28 : 0, sy = statsY + off;
            if (i) {
                SDL_SetRenderDrawColor(renderer, hi.r, hi.g, hi.b, 45);
                SDL_Rect sep{x0, sy + 8, 1, 42};
                SDL_RenderFillRect(renderer, &sep);
            }
            DrawIcon(renderer, stats[i].icon, x0 + pad + 16, sy + 29, 30, WithAlpha(hi, 210));
            DrawText(renderer, vf, Ellipsize(vf, stats[i].value, sw - pad - 60), x0 + pad + 44, sy + 5, hi);
            DrawText(renderer, lf, stats[i].label, x0 + pad + 44, sy + 33, lo);
        }
    }

    // ---- Below the fold ----------------------------------------------------------------
    int py = statsY + 58 + 56;
    // Details card: who made it, and the rest of the facts.
    {
        std::vector<std::pair<std::string, std::string>> info;
        if (mediaInfo_ && !mediaInfo_->developer.empty()) info.push_back({"Developer", mediaInfo_->developer});
        if (!details.publisher.empty()) info.push_back({"Publisher", details.publisher});
        if (!details.genre.empty() && !(mediaInfo_ && !mediaInfo_->genres.empty())) info.push_back({"Genre", details.genre});
        for (const auto& s : more) info.push_back({s.label, s.value});
        if (info.size() > 4) info.resize(4);
        if (!info.empty()) {
            SDL_Rect card{M, py + off, std::min(W - 2 * M, (int)info.size() * 330), 88};
            FillRoundedRect(renderer, card, 20, WithAlpha(t.backgroundDark, 130));
            StrokeRoundedRect(renderer, card, 20, 1, WithAlpha(hi, 30));
            const int n = (int)info.size(), cw = card.w / n;
            TTF_Font* lf = GetFont(14);
            TTF_Font* vf = GetFont(18, Weight::SemiBold);
            for (int i = 0; i < n; ++i) {
                const int x0 = card.x + i * cw;
                if (i) {
                    SDL_SetRenderDrawColor(renderer, hi.r, hi.g, hi.b, 40);
                    SDL_Rect sep{x0, card.y + 22, 1, card.h - 44};
                    SDL_RenderFillRect(renderer, &sep);
                }
                DrawText(renderer, lf, info[i].first, x0 + 28, card.y + 20, lo);
                DrawText(renderer, vf, Ellipsize(vf, info[i].second, cw - 48), x0 + 28, card.y + 44, hi);
            }
            py += card.h + 44;
        }
    }
    // Media: the trailer and screenshots, big 16:9 tiles.
    stripTiles_.clear();
    if (canPlayTrailer()) stripTiles_.push_back(-1);
    for (int i : shotIndexes()) stripTiles_.push_back(i);
    galleryIdx_ = std::max(0, std::min(galleryIdx_, (int)stripTiles_.size() - 1));
    if (stripTiles_.empty() && focusRow_ == 1) focusRow_ = 0;
    galleryTop_ = py;
    if (!stripTiles_.empty()) {
        DrawText(renderer, GetFont(22, Weight::Bold), "Media", M, py + off, hi);
        py += 46;
        galleryTop_ = py;
        const int th = 168, tw = th * 16 / 9, gap = 20;
        const int n = (int)stripTiles_.size(), rowW = W - 2 * M, total = n * (tw + gap) - gap;
        {
            float want = galleryScroll_;
            const float fx = (float)galleryIdx_ * (tw + gap);
            if (fx - want > rowW - tw) want = fx - (rowW - tw);
            if (fx < want) want = fx;
            want = std::max(0.0f, std::min(want, (float)std::max(0, total - rowW)));
            galleryScroll_ += (want - galleryScroll_) * 0.3f;
            if (std::fabs(want - galleryScroll_) < 0.5f) galleryScroll_ = want;
        }
        for (int k = 0; k < n; ++k) {
            const int tile = stripTiles_[k];
            const int slot = tile < 0 ? kMaxShots : tile;
            SDL_Texture* source = tile >= 0 ? shots_[tile] : trailerThumb_ ? trailerThumb_ : heroTex_ ? heroTex_ : backdropSource();
            SDL_Rect r{M + k * (tw + gap) - (int)galleryScroll_, py + off, tw, th};
            if (r.x > W || r.x + r.w < 0 || r.y > H || r.y + r.h < 0) { Touch::AddItem(r, tile < 0 ? 29 : 20 + tile); continue; }
            if (tileOf_[slot] != source) {
                if (tileTex_[slot]) SDL_DestroyTexture(tileTex_[slot]);
                tileTex_[slot] = source ? MakeRoundedTexture(renderer, source, tw, th, 16) : nullptr;
                tileOf_[slot] = source;
            }
            const bool focused = focusRow_ == 1 && galleryIdx_ == k && !TouchMode();
            const SDL_Rect d = focused ? SDL_Rect{r.x - 5, r.y - 5, r.w + 10, r.h + 10} : r;
            DrawShadow(renderer, d, 16, 20, 130, 8);
            if (tileTex_[slot]) SDL_RenderCopy(renderer, tileTex_[slot], nullptr, &d);
            else FillRoundedRect(renderer, d, 16, WithAlpha(t.backgroundDark, 220));
            if (tile < 0) {
                FillRoundedRect(renderer, d, 16, SDL_Color{0, 0, 0, 110});
                FillCircle(renderer, d.x + d.w / 2, d.y + d.h / 2 - 8, 32, WithAlpha(SDL_Color{255, 255, 255, 255}, 235));
                DrawIcon(renderer, Icon::Play, d.x + d.w / 2 + 2, d.y + d.h / 2 - 8, 40, SDL_Color{16, 20, 24, 255});
                TTF_Font* lf = GetFont(16, Weight::SemiBold);
                DrawText(renderer, lf, "Trailer", d.x + 16, d.y + d.h - 34, SDL_Color{255, 255, 255, 255});
            }
            StrokeRoundedRect(renderer, d, 16, 1, WithAlpha(hi, 35));
            if (focused) StrokeRoundedRect(renderer, d, 16, 4, SDL_Color{255, 255, 255, 255});
            Touch::AddItem(r, tile < 0 ? 29 : 20 + tile);
        }
        py += th + 52;
    }
    // About: the whole description, plain text on the page.
    aboutTop_ = py;
    const bool aboutHasText = std::any_of(details.about.begin(), details.about.end(), [](unsigned char c) { return !std::isspace(c); });
    if (aboutHasText) {
        DrawText(renderer, GetFont(22, Weight::Bold), "About", M, py + off, hi);
        py += 46;
        TTF_Font* bodyFont = GetFont(18);
        const int lineH = 29, textWidth = std::min(W - 2 * M, 1000);
        if (aboutWrapWidth != textWidth) {
            aboutWrapped = WrapText(bodyFont, details.about, textWidth);
            while (!aboutWrapped.empty() && aboutWrapped.back().empty()) aboutWrapped.pop_back();
            while (!aboutWrapped.empty() && aboutWrapped.front().empty()) aboutWrapped.erase(aboutWrapped.begin());
            aboutWrapWidth = textWidth;
        }
        for (size_t i = 0; i < aboutWrapped.size(); ++i) {
            const int ly = py + (int)i * lineH + off;
            if (ly > -lineH && ly < H) DrawText(renderer, bodyFont, aboutWrapped[i], M, ly, lo);
        }
        py += (int)aboutWrapped.size() * lineH + 36;
    }
    // Where it all comes from.
    {
        std::string credit = "Game info from " + (ranked_.empty() || activeSource_ < 0 ? site_ : ranked_[activeSource_].source.site);
        if (mediaInfo_) credit += heroTex_ || Art::UsesSteam(mediaKey()) ? " \xC2\xB7 Pictures from Steam" : " \xC2\xB7 Pictures from libretro-thumbnails";
        TTF_Font* cf = GetFont(13);
        DrawText(renderer, cf, credit, (W - TextWidth(cf, credit)) / 2, py + off, WithAlpha(lo, 150));
        py += 40;
    }
    pageMaxScroll_ = (float)std::max(0, py + 80 - H);

    // Scrolled: a fade at the top keeps the back button clear of the page.
    if (pageScroll_ > 1.0f)
        FillVerticalGradient(renderer, SDL_Rect{0, 0, W, 130}, WithAlpha(t.backgroundDark, (Uint8)std::min(230.0f, pageScroll_ * 2.0f)), WithAlpha(t.backgroundDark, 0));

    // ---- Footer ---------------------------------------------------------------------------
    if (!TouchMode()) FillVerticalGradient(renderer, SDL_Rect{0, H - 120, W, 120}, WithAlpha(t.backgroundDark, 0), WithAlpha(t.backgroundDark, 235));
    if (showDownloadPopup || (confirmRemove_ && installed) || pickerOpen_ || viewerOpen_) {
        // the popup / confirmation / Sources list / screenshot viewer draws its own hints
    } else if (focusRow_ == 1 && !stripTiles_.empty()) {
        DrawHints(renderer, {{"DPAD", "Move"}, {"A", stripTiles_[galleryIdx_] < 0 ? "Play trailer" : "View"}, {"B", "Back"}});
    } else if (focusRow_ == 2) {
        DrawHints(renderer, {{"DPAD", "Scroll"}, {"B", "Back"}});
    } else {
        const int id = actionIds_.empty() ? 0 : actionIds_[actionIdx_];
        const std::string action = id == 6 ? "Sources" : id == 29 ? "Trailer" : id == 3 ? "Remove game" :
                                   id == 9 ? (qs == State::Paused ? "Resume" : "Pause") : id == 10 ? "Cancel download" :
                                   downloading || qs == State::Queued ? "View downloads" : qs == State::Done ? "Details" : primaryLabel;
        std::vector<Hint> hints{{"DPAD", "Move"}, {"A", action}};
        if (!TouchMode() && !shotIndexes().empty()) hints.push_back({"X", "Screenshots"});
        hints.push_back({"B", "Back"});
        DrawHints(renderer, hints);
    }

    if (pickerOpen_ && !showDownloadPopup) renderPicker(renderer);
    if (viewerOpen_ && !showDownloadPopup) renderViewer(renderer);
    if (showDownloadPopup) {
        RenderDownloadPopup(renderer, downloadPopupMessage, downloadPopupTitle);
        Touch::Block();
        Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 2);   // tap anywhere closes it
    } else if (confirmRemove_ && installed) {
        renderRemoveConfirm(renderer, *queued);
    } else {
        confirmRemove_ = false;
    }
}

// "Remove <game>?" with the files that would be deleted; Remove / Keep.
void GameDetailsScreen::renderRemoveConfirm(SDL_Renderer* renderer, const Downloads::Entry& entry) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    DrawScrim(renderer);
    Touch::Block();
    const int w = PanelWidth(760), x = (SCREEN_W - w) / 2;
    TTF_Font* body = GetFont(17);
    std::vector<std::string> lines;
    for (const auto& f : entry.installedFiles) {
        if (lines.size() == 4) { lines.push_back("and " + std::to_string(entry.installedFiles.size() - 4) + " more"); break; }
        const size_t slash = f.find_last_of('/');
        lines.push_back(Ellipsize(body, slash == std::string::npos ? f : f.substr(slash + 1), w - 64));
    }
    const int h = 200 + (int)lines.size() * 25;
    const int y = (SCREEN_H - h) / 2;
    DrawPanel(renderer, SDL_Rect{x, y, w, h}, 24);
    TTF_Font* titleFont = GetFont(23, true);
    DrawText(renderer, titleFont, Ellipsize(titleFont, "Remove " + entry.title + "?", w - 64), x + 32, y + 28, t.textPrimary);
    std::string folder = entry.installedFiles.empty() ? "" : entry.installedFiles.front();
    folder = folder.substr(0, folder.find_last_of('/') == std::string::npos ? 0 : folder.find_last_of('/'));
    if (const size_t cut = folder.find_last_of('/'); cut != std::string::npos) folder = folder.substr(cut + 1);
    DrawText(renderer, body, Ellipsize(body, folder.empty() ? "These files will be deleted:" : "These files will be deleted from " + folder + ":", w - 64),
             x + 32, y + 70, t.textSecondary);
    int ty = y + 100;
    for (const auto& l : lines) { DrawText(renderer, body, l, x + 32, ty, t.textPrimary); ty += 25; }
    const SDL_Color red{239, 93, 93, 255};
    SDL_Rect keep{x + w - 32 - 150, y + h - 72, 150, 48}, remove{keep.x - 16 - 170, keep.y, 170, 48};
    FillRoundedRect(renderer, remove, 12, red);
    RenderTextCenteredInBox(renderer, GetFont(18, true), "Remove", remove, Color(SDL_Color{255, 255, 255, 255}));
    FillRoundedRect(renderer, keep, 12, WithAlpha(t.textSecondary, 50));
    RenderTextCenteredInBox(renderer, GetFont(18, true), "Keep", keep, Color(t.textPrimary));
    Touch::AddItem(remove, 4);
    Touch::AddItem(keep, 5);
    DrawHints(renderer, {{"A", "Remove"}, {"B", "Keep"}});
}

void GameDetailsScreen::removeInstalledGame() {
    confirmRemove_ = false;
    actionIdx_ = 0;
    std::optional<Downloads::Entry> queued = queueEntry();
    Downloads::Queue* q = Downloads::App();
    if (!q || !queued) return;
    std::string message;
    const bool removed = q->uninstall(queued->gameUrl, message);
    showDownloadPopup = true;
    downloadPopupMessage = message;
    downloadPopupTitle = removed ? "Removed" : "Couldn't remove";
}

void GameDetailsScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == 2) { showDownloadPopup = false; downloadPopupTitle.clear(); return; }
    if (id == 4) { removeInstalledGame(); return; }
    if (id == 5) { confirmRemove_ = false; return; }
    if (id == 7) { pickerOpen_ = false; return; }
    if (id == 8) return;   // the picker panel (not a row)
    if (id >= 20 && id < 20 + kMaxShots) { openViewer(id - 20); return; }
    if (id == 30 || id == 31) { stepViewer(id == 31 ? 1 : -1); return; }   // viewer arrows
    if (id == 32) { viewerOpen_ = false; return; }
    if (id >= 100 && id < 100 + (int)ranked_.size()) { pickerOpen_ = false; pickSource(id - 100); return; }
    activate(id, menuSystem);   // 0 Download, 3 Remove, 6 Sources, 9 Pause, 10 Cancel, 29 Trailer
}

// An action button: 0 the Download / status button, 3 Remove game, 6 Sources, 9 Pause,
// 10 Cancel the download, 29 Trailer.
void GameDetailsScreen::activate(int id, MenuSystem& menuSystem) {
    switch (id) {
        case 3: confirmRemove_ = true; break;
        case 9: case 10: {
            const std::optional<Downloads::Entry> queued = queueEntry();
            if (Downloads::Queue* q = Downloads::App(); q && queued) {
                if (id == 9 && queued->state == Downloads::State::Paused) q->resume(queued->id);
                else if (id == 9) q->pause(queued->id);
                else q->cancel(queued->id);
            }
            if (id == 10) actionIdx_ = 0;   // the button goes away
            break;
        }
        case 6: pickerOpen_ = true; pickerFocus_ = std::max(0, activeSource_); pickerFollowFocus_ = true; break;
        case 29: {
            // While it downloads, the trailer comes with the download's progress.
            const auto st = queuedState();
            const bool active = st && (*st == Downloads::State::Downloading || *st == Downloads::State::Finishing || *st == Downloads::State::Queued);
            if (active && canShowStage()) openStage(); else playTrailer();
            break;
        }
        default: pressAction(menuSystem); break;
    }
}

// Moves the controller to a row of the page and scrolls it into view.
void GameDetailsScreen::focusRow(int row) {
    focusRow_ = row;
    if (row == 0) pageScrollTarget_ = 0.0f;
    else if (row == 1) pageScrollTarget_ = (float)std::max(0, galleryTop_ + 168 + 70 - (UiUtils::SCREEN_H - 60));
    else pageScrollTarget_ = std::max(pageScrollTarget_, (float)std::max(0, aboutTop_ - 120));
}

void GameDetailsScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    // Result/error message: confirm or back closes it.
    if (showDownloadPopup) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN &&
            (e.cbutton.button == BUTTON_A || e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_X)) {
            showDownloadPopup = false;
            downloadPopupTitle.clear();
        }
        return;
    }
    if (viewerOpen_) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            const auto b = e.cbutton.button;
            if (b == BUTTON_B || b == BUTTON_A || b == BUTTON_X) viewerOpen_ = false;
            else if (b == BUTTON_DPAD_LEFT || b == BUTTON_LEFTSHOULDER) handleTap(30, menuSystem);
            else if (b == BUTTON_DPAD_RIGHT || b == BUTTON_RIGHTSHOULDER) handleTap(31, menuSystem);
        }
        return;
    }
    if (pickerOpen_) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            const int n = (int)ranked_.size();
            if (e.cbutton.button == BUTTON_B) pickerOpen_ = false;
            else if (e.cbutton.button == BUTTON_DPAD_DOWN && n > 0) { pickerFocus_ = (pickerFocus_ + 1) % n; pickerFollowFocus_ = true; }
            else if (e.cbutton.button == BUTTON_DPAD_UP && n > 0) { pickerFocus_ = (pickerFocus_ + n - 1) % n; pickerFollowFocus_ = true; }
            else if (e.cbutton.button == BUTTON_A) { pickerOpen_ = false; pickSource(pickerFocus_); }
        }
        return;
    }
    if (confirmRemove_) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (e.cbutton.button == BUTTON_A) removeInstalledGame();
            else if (e.cbutton.button == BUTTON_B) confirmRemove_ = false;
        }
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const auto b = e.cbutton.button;
    if (b == BUTTON_B) { menuSystem.popScreen(); return; }
    if (b == BUTTON_X) { const auto s = shotIndexes(); if (!s.empty()) openViewer(s.front()); return; }
    if (b == BUTTON_Y) { playTrailer(); return; }
    const int nActions = (int)actionIds_.size(), nTiles = (int)stripTiles_.size();
    if (focusRow_ == 0) {
        if (b == BUTTON_DPAD_LEFT) actionIdx_ = std::max(0, actionIdx_ - 1);
        else if (b == BUTTON_DPAD_RIGHT) actionIdx_ = std::min(std::max(0, nActions - 1), actionIdx_ + 1);
        else if (b == BUTTON_A) activate(nActions ? actionIds_[std::min(actionIdx_, nActions - 1)] : 0, menuSystem);
        else if (b == BUTTON_DPAD_DOWN) focusRow(nTiles ? 1 : 2);
    } else if (focusRow_ == 1) {
        if (b == BUTTON_DPAD_LEFT) galleryIdx_ = std::max(0, galleryIdx_ - 1);
        else if (b == BUTTON_DPAD_RIGHT) galleryIdx_ = std::min(std::max(0, nTiles - 1), galleryIdx_ + 1);
        else if (b == BUTTON_A && nTiles) {
            const int tile = stripTiles_[std::min(galleryIdx_, nTiles - 1)];
            if (tile < 0) playTrailer(); else openViewer(tile);
        }
        else if (b == BUTTON_DPAD_UP) focusRow(0);
        else if (b == BUTTON_DPAD_DOWN) focusRow(2);
    } else {
        // Reading: Down / Up scroll the page; back at the top, Up returns to the gallery or the buttons.
        const float anchor = nTiles ? (float)std::max(0, galleryTop_ + 168 + 70 - (UiUtils::SCREEN_H - 60)) : 0.0f;
        if (b == BUTTON_DPAD_DOWN) pageScrollTarget_ = std::min(pageMaxScroll_, pageScrollTarget_ + 220.0f);
        else if (b == BUTTON_DPAD_UP) {
            if (pageScrollTarget_ - 220.0f <= anchor) focusRow(nTiles ? 1 : 0);
            else pageScrollTarget_ -= 220.0f;
        }
    }
}

// A finger drag scrolls the page with the finger.
bool GameDetailsScreen::scrollBy(int dyPixels) {
    if (viewerOpen_) return true;   // nothing scrolls up / down under the viewer
    if (pickerOpen_) {   // the Sources list (renderPicker clamps it)
        pickerScrollPx_ = std::max(0.0f, pickerScrollPx_ - (float)dyPixels);
        return true;
    }
    pageScroll_ = std::max(0.0f, std::min(pageScroll_ - (float)dyPixels, pageMaxScroll_));
    pageScrollTarget_ = pageScroll_;
    return true;
}

std::optional<Downloads::Entry> GameDetailsScreen::queueEntry() const {
    Downloads::Queue* q = Downloads::App();
    if (!q || gameUrl_.empty()) return std::nullopt;
    if (auto e = q->forGame(gameUrl_)) return e;
    for (const auto& r : ranked_)   // the same game queued or installed from another site (not a failed try)
        if (r.source.url != gameUrl_)
            if (auto e = q->forGame(r.source.url); e && Sources::QueueStateCounts(e->state)) return e;
    return std::nullopt;
}

std::optional<Downloads::State> GameDetailsScreen::queuedState() const {
    auto e = queueEntry();
    return e ? std::optional<Downloads::State>(e->state) : std::nullopt;
}

bool GameDetailsScreen::checkRunning() const {
    std::lock_guard<std::mutex> lock(refetch_->mutex);
    return refetch_->busy || browserOpen_ || hostCheckOpen_;
}

// The Download button: what it does depends on where the game is in the queue.
void GameDetailsScreen::pressAction(MenuSystem& menuSystem) {
    using Downloads::State;
    userChose_ = true;   // from here on the page keeps this source
    std::optional<Downloads::Entry> queued = queueEntry();
    Downloads::Queue* q = Downloads::App();
    if (queued && q) {
        switch (queued->state) {
            case State::Queued: case State::Downloading: case State::Finishing:
                menuSystem.openDownloads();
                return;
            case State::Paused: case State::Failed:
                // FitGirl after a restart: no FuckingFast session yet, so its check comes first
                // (passed -> startDownloadNow resumes/retries this entry).
                if (!details.hostCheckUrl.empty() && !FuckingFast::HasSession()) { passHostCheck(); return; }
                if (queued->state == State::Paused) q->resume(queued->id);
                else q->retry(queued->id);
                return;
            case State::Done:
                showDownloadPopup = true;
                downloadPopupMessage = queued->status;
                return;
            case State::NeedsCheck:
                if (!details.hostCheckUrl.empty()) { passHostCheck(); return; }   // FitGirl: FuckingFast's check
                if (details.verifyUrl.empty()) details.verifyUrl = gameUrl_;   // Vimm's check is on the game page
                downloadNeedsCheck();
                return;
            case State::Canceled: break;   // download again
        }
    }
    if (details.downloadUrl.empty() && !details.verifyUrl.empty()) { downloadNeedsCheck(); return; }
    if (details.downloadUrl.empty()) {
        showDownloadPopup = true;
        downloadPopupMessage = details.downloadNote.empty() ? "No download link available." : details.downloadNote;
        return;
    }
    if (!details.hostCheckUrl.empty() && !FuckingFast::HasSession()) { passHostCheck(); return; }
    startDownloadNow();
}

// Queues details.downloadUrl (and any further discs); the queue moves it into the ROM folder.
void GameDetailsScreen::startDownloadNow() {
    Downloads::Queue* q = Downloads::App();
    if (!q) return;
    std::optional<Downloads::Entry> queued = queueEntry();
    if (queued && queued->state == Downloads::State::NeedsCheck) {   // check passed: go on with fresh links
        q->retry(queued->id);
        return;
    }
    // FitGirl's check passed for a paused/failed entry (after a restart): go on with its parts.
    if (queued && !details.hostCheckUrl.empty() && queued->state == Downloads::State::Paused) { q->resume(queued->id); return; }
    if (queued && !details.hostCheckUrl.empty() && queued->state == Downloads::State::Failed) { q->retry(queued->id); return; }
    userChose_ = true;   // no switching under a running download
    if (gameUrl_.empty()) gameUrl_ = details.downloadUrl;   // opened without a game page: the file names the entry
    Downloads::Entry entry = Downloads::EntryFor(details, site_, gameUrl_);
    if (!listCoverUrl_.empty()) entry.coverUrl = listCoverUrl_;   // the list already cached this one
    if (q->add(entry) ==
        Downloads::Queue::AddResult::AlreadyThere) {
        showDownloadPopup = true;
        downloadPopupMessage = "Already in your downloads.";
        return;
    }
    if (canShowStage()) openStage();   // the trailer plays behind the download's progress
}

// ---- Human check (Vimm's Lair) ----------------------------------------------------------------

void GameDetailsScreen::downloadNeedsCheck() {
    {
        std::lock_guard<std::mutex> lock(refetch_->mutex);
        if (refetch_->busy) return;
    }
    if (browserOpen_) return;
    // A session saved since the page was loaded (Settings, or the browser): try the page again.
    if (VimmAccount::HasSession() && VimmAccount::Generation() != triedSession_) { startRefetch(); return; }
    openCheck();
}

// FitGirl: the files sit on FuckingFast behind a check the user passes in the web view.
void GameDetailsScreen::passHostCheck() {
    if (hostCheckOpen_) return;
    if (!Platform::CanVerifyInBrowser()) {
        showDownloadPopup = true;
        downloadPopupMessage = "This download needs a check that only works in the Android app.";
        return;
    }
    hostCheckOpen_ = true;
    Platform::PassHostCheck(details.hostCheckUrl);
}

void GameDetailsScreen::openCheck() {
    if (Platform::CanVerifyInBrowser()) {
        browserOpen_ = true;
        Platform::VerifyInBrowser(details.verifyUrl);
        return;
    }
    showDownloadPopup = true;
    downloadPopupMessage = details.downloadNote + " That takes a real browser: on your phone or PC open " + details.verifyUrl +
                           ", pass the check, then enter the session code under Settings > Vimm's Lair and press Download again.";
}

void GameDetailsScreen::startRefetch() {
    triedSession_ = VimmAccount::Generation();
    std::shared_ptr<Refetch> state = refetch_;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->busy = true;
        state->done = false;
    }
    std::string url = details.verifyUrl;
    std::thread([state, url]() {
        GameDetails fresh = VimmScraper().fetchGameDetails(url);
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = fresh;
        state->busy = false;
        state->done = true;
    }).detach();
}

void GameDetailsScreen::pollCheck() {
    if (hostCheckOpen_) {
        std::string cookies, userAgent;
        bool passed = false;
        if (Platform::TakeHostCheckResult(cookies, userAgent, passed)) {
            hostCheckOpen_ = false;
            if (passed) {
                FuckingFast::SetSession(cookies, userAgent);
                startDownloadNow();
            } else {
                showDownloadPopup = true;
                downloadPopupMessage = "The check wasn't finished, so nothing was downloaded.";
            }
        }
    }
    std::string session;
    if (browserOpen_ && Platform::TakeVerifyResult(session)) {
        browserOpen_ = false;
        std::string error;
        if (session.empty()) {
            showDownloadPopup = true;
            downloadPopupMessage = "The check wasn't finished, so Vimm's Lair didn't show the download.";
        } else if (!VimmAccount::SetSession(session, error)) {
            showDownloadPopup = true;
            downloadPopupMessage = error;
        } else {
            startRefetch();
        }
    }
    GameDetails fresh;
    {
        std::lock_guard<std::mutex> lock(refetch_->mutex);
        if (!refetch_->done) return;
        refetch_->done = false;
        fresh = refetch_->result;
    }
    if (fresh.downloadUrl.empty()) {
        if (!fresh.verifyUrl.empty()) { openCheck(); return; }   // the session didn't do it: check again
        showDownloadPopup = true;
        downloadPopupMessage = fresh.downloadNote.empty() ? "Couldn't load the game page. Check your connection." : fresh.downloadNote;
        return;
    }
    // Keep what the list resolved (console, ROM folder, cover), take the rest from the page.
    fresh.consoleName = details.consoleName.empty() ? fresh.consoleName : details.consoleName;
    fresh.mappedFolder = details.mappedFolder.empty() ? getFolderForScrapedConsole(fresh.consoleName) : details.mappedFolder;
    if (fresh.title.empty()) fresh.title = details.title;
    details = fresh;
    aboutWrapWidth = -1;
    startDownloadNow();
}

// ---- The download screen ----------------------------------------------------------------

bool GameDetailsScreen::canShowStage() const {
    return Platform::CanPlayTrailers() && (canPlayTrailer() || (mediaInfo_ && !mediaInfo_->heroUrls.empty() && heroTex_));
}

void GameDetailsScreen::openStage() {
    const ThemeColors& t = Theme::getInstance().colors();
    char accent[8], ink[8];
    std::snprintf(accent, sizeof accent, "#%02x%02x%02x", t.accentPrimary.r, t.accentPrimary.g, t.accentPrimary.b);
    std::snprintf(ink, sizeof ink, "%s", isLight(t.accentPrimary) ? "#0e1216" : "#ffffff");
    json_object* c = json_object_new_object();
    auto put = [c](const char* k, const std::string& v) { json_object_object_add(c, k, json_object_new_string(v.c_str())); };
    put("title", displayTitle());
    put("logo", logoTex_ && mediaInfo_ ? mediaInfo_->logoUrl : "");
    const bool trailer = canPlayTrailer();
    put("youtubeId", trailer ? mediaInfo_->youtubeId : "");
    put("video", trailer && mediaInfo_->youtubeId.empty() ? mediaInfo_->trailer : "");
    // Behind the trailer until it plays: Steam's art, else a gameplay screenshot.
    std::string art;
    if (mediaInfo_ && !mediaInfo_->heroUrls.empty()) art = mediaInfo_->heroUrls.front();
    else if (mediaInfo_ && !mediaInfo_->snapUrl.empty()) art = mediaInfo_->snapUrl;
    else if (mediaInfo_ && !mediaInfo_->titleUrl.empty()) art = mediaInfo_->titleUrl;
    put("art", art);
    put("accent", accent);
    put("accentInk", ink);
    json_object_object_add(c, "touch", json_object_new_boolean(UiUtils::TouchMode()));
    const std::string config = json_object_to_json_string_ext(c, JSON_C_TO_STRING_PLAIN);
    json_object_put(c);
    if (!Platform::ShowDownloadStage(config)) return;
    stageOpen_ = true;
    stageSentAt_ = 0;
    updateStage();
}

// Sends the download's progress to the download screen (a few times a second).
void GameDetailsScreen::updateStage() {
    using Downloads::State;
    const auto q = queueEntry();
    if (!q) return;
    std::string state = "queued", line;
    float progress = -1.0f;
    switch (q->state) {
        case State::Downloading:
            state = "downloading";
            if (q->bytesTotal > 0) progress = std::min(1.0f, float(q->bytesDone) / float(q->bytesTotal));
            line = Downloads::ProgressLine(*q);
            break;
        case State::Finishing: state = "finishing"; line = q->status; break;
        case State::Paused: state = "paused"; line = q->status; break;
        case State::Done: state = "done"; progress = 1.0f; line = q->status; break;
        case State::Failed: case State::NeedsCheck: case State::Canceled: state = "failed"; line = q->status; break;
        case State::Queued: line = "Waiting for other downloads"; break;
    }
    Platform::UpdateDownloadStage(state, progress, line);
}

// Analog stick: smooth scrolling of the page.
void GameDetailsScreen::tick() {
    pollCheck();
    if (stageOpen_ && SDL_GetTicks() - stageSentAt_ >= 400) {
        stageSentAt_ = SDL_GetTicks();
        if (Platform::DownloadStageOpen()) updateStage();
        else stageOpen_ = false;
    }
    if (!bestStarted_) { bestStarted_ = true; startBest(); }
    // Once the console is known: the page's details can still be filling in from the sources.
    if (!mediaStarted_) mediaStarted_ = startMedia();
    pollBest();
    Uint32 now = SDL_GetTicks();
    float dt = stickTick_ ? std::min(0.1f, (now - stickTick_) / 1000.0f) : 0.0f;
    stickTick_ = now;
    float amount = StickScrollAmount(FirstController());
    if (amount == 0.0f || pageMaxScroll_ <= 0.0f) return;
    pageScroll_ = std::max(0.0f, std::min(pageScroll_ + amount * 900.0f * dt, pageMaxScroll_));   // up to 900 px/s
    pageScrollTarget_ = pageScroll_;
}
// ---- Best source ------------------------------------------------------------------------------

namespace {
GameDetails fetchSourcePage(const Catalog::Source& s) {
    auto scraper = Sites::Create(s.site);
    return scraper ? scraper->fetchGameDetails(s.url) : GameDetails{};
}

std::string speedText(double bytesPerSecond) {
    char buf[32];
    if (bytesPerSecond >= 1024.0 * 1024.0) std::snprintf(buf, sizeof buf, "%.1f MB/s", bytesPerSecond / (1024.0 * 1024.0));
    else std::snprintf(buf, sizeof buf, "%.0f KB/s", bytesPerSecond / 1024.0);
    return buf;
}
}  // namespace

void GameDetailsScreen::startBest() {
    if (tappedSite_.empty() || tappedUrl_.empty()) return;
    std::shared_ptr<BestJob> job = best_;
    const std::string site = tappedSite_, url = tappedUrl_, title = listTitle_.empty() ? tapped_.title : listTitle_;
    const bool canVerify = Platform::CanVerifyInBrowser();
    std::thread([job, site, url, title, canVerify] {
        const auto sources = Catalog::SourcesFor(site, url, title);
        auto ranked = Sources::Rank(sources, Downloads::AppSiteStats(), Sources::RegionOf(sources.front().title), canVerify);
        {
            std::lock_guard<std::mutex> lock(job->mutex);
            job->ranked = ranked;   // the picker can open while the best page loads
        }
        std::optional<Sources::Picked> picked;
        if (ranked.size() > 1) picked = Sources::PickUsable(ranked, url, fetchSourcePage, canVerify);
        std::lock_guard<std::mutex> lock(job->mutex);
        job->picked = picked;
        job->done = true;
    }).detach();
}

void GameDetailsScreen::pollBest() {
    std::optional<Sources::Picked> picked;
    bool done = false, pickDone = false;
    int pickIndex = -1;
    GameDetails pickDetails;
    {
        std::lock_guard<std::mutex> lock(best_->mutex);
        if (ranked_.empty() && !best_->ranked.empty()) {
            ranked_ = best_->ranked;
            for (size_t i = 0; i < ranked_.size(); ++i)
                if (ranked_[i].source.url == tappedUrl_) activeSource_ = (int)i;
            if (activeSource_ == 0) fromReason_ = ranked_[0].reason;
        }
        if (best_->done) { done = true; best_->done = false; picked = best_->picked; }
        if (best_->pickDone) { pickDone = true; best_->pickDone = false; pickIndex = best_->pickIndex; pickDetails = best_->pickDetails; }
    }
    // Switch only while the user hasn't acted, no check runs, and the game isn't queued.
    if (done && picked && Sources::SwitchAllowed(queuedState(), userChose_, checkRunning()))
        useSource((int)picked->index, picked->details,
                  picked->index == 0 && !ranked_[0].reason.empty() ? ranked_[0].reason : "best that works");
    // A pick that lands after a download or check started is dropped.
    if (pickDone && pickIndex >= 0 && pickIndex < (int)ranked_.size() && Sources::SwitchAllowed(queuedState(), false, checkRunning())) {
        const bool canVerify = Platform::CanVerifyInBrowser();
        if (!pickDetails.downloadUrl.empty() || (canVerify && !pickDetails.verifyUrl.empty())) {
            useSource(pickIndex, pickDetails, "your pick");
        } else {
            showDownloadPopup = true;
            downloadPopupMessage = ranked_[pickIndex].source.site + " has no download for this game right now." +
                                   (pickDetails.downloadNote.empty() ? "" : " " + pickDetails.downloadNote);
        }
    }
}

void GameDetailsScreen::useSource(int index, const GameDetails& page, const std::string& reason) {
    const Catalog::Source& s = ranked_[index].source;
    details = s.url == tappedUrl_ ? tapped_ : Sources::MergeDetails(tapped_, page);
    site_ = s.site;
    gameUrl_ = s.url;
    activeSource_ = index;
    fromReason_ = reason;
    triedSession_ = VimmAccount::Generation();
    std::printf("[Sources] %s: using %s (%s)\n", tapped_.title.c_str(), s.site.c_str(), reason.c_str());
}

void GameDetailsScreen::pickSource(int index) {
    if (index < 0 || index >= (int)ranked_.size()) return;
    userChose_ = true;
    if (index == activeSource_) return;
    if (ranked_[index].source.url == tappedUrl_) { useSource(index, tapped_, "your pick"); return; }
    std::shared_ptr<BestJob> job = best_;
    {
        std::lock_guard<std::mutex> lock(job->mutex);
        if (job->pickBusy) return;
        job->pickBusy = true;
    }
    const Catalog::Source source = ranked_[index].source;
    std::thread([job, source, index] {
        GameDetails page = fetchSourcePage(source);
        std::lock_guard<std::mutex> lock(job->mutex);
        job->pickBusy = false;
        job->pickDone = true;
        job->pickIndex = index;
        job->pickDetails = page;
    }).detach();
}

// Sources: every site with this game, best first; pick one to download from.
void GameDetailsScreen::renderPicker(SDL_Renderer* renderer) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    DrawScrim(renderer);
    Touch::Block();
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 7);   // outside closes
    const int n = (int)ranked_.size();
    const int rowH = 64, shown = std::min(n, std::max(2, (SCREEN_H - 260) / rowH));
    const int w = PanelWidth(720), x = (SCREEN_W - w) / 2;
    const int h = 96 + shown * rowH + 20;
    const int y = (SCREEN_H - h) / 2 - 10;
    DrawPanel(renderer, SDL_Rect{x, y, w, h}, 24);
    Touch::AddItem(SDL_Rect{x, y, w, h}, 8);   // the panel itself: nothing
    DrawText(renderer, GetFont(23, true), "Sources", x + 32, y + 26, t.textPrimary);
    DrawText(renderer, GetFont(15), "Best first: your region, sites that work, then your download speed", x + 32, y + 60, t.textSecondary);
    // The list scrolls by pixels: a finger drags it (scrollBy), the D-pad keeps its row in view.
    const int maxScroll = std::max(0, (n - shown) * rowH);
    if (pickerFollowFocus_) {
        pickerFollowFocus_ = false;
        const float top = (float)pickerFocus_ * rowH, bottom = top + rowH;
        if (top < pickerScrollPx_) pickerScrollPx_ = top;
        if (bottom > pickerScrollPx_ + shown * rowH) pickerScrollPx_ = bottom - shown * rowH;
    }
    pickerScrollPx_ = std::max(0.0f, std::min(pickerScrollPx_, (float)maxScroll));
    const SDL_Rect listArea{x, y + 96, w, shown * rowH - 8};
    const SDL_Rect clip{listArea.x, listArea.y - 4, listArea.w, listArea.h + 8};   // room for the focus ring
    SDL_RenderSetClipRect(renderer, &clip);
    const int first = (int)pickerScrollPx_ / rowH;
    const Downloads::SiteStats& stats = Downloads::AppSiteStats();
    for (int i = first; i < n && i <= first + shown; ++i) {
        const Sources::Ranked& r = ranked_[i];
        SDL_Rect row{x + 20, y + 96 + i * rowH - (int)pickerScrollPx_, w - 40, rowH - 8};
        const bool focus = i == pickerFocus_ && !TouchMode();
        FillRoundedRect(renderer, row, 12, focus ? WithAlpha(t.accentPrimary, 70) : WithAlpha(t.textPrimary, 8));
        if (focus) DrawFocusRing(renderer, row, 12, t.accentPrimary, 2, 2);
        TTF_Font* nf = GetFont(18, true);
        DrawText(renderer, nf, r.source.site, row.x + 16, row.y + 8, t.textPrimary);
        int tagX = row.x + 16 + TextWidth(nf, r.source.site) + 12;
        auto tag = [&](const std::string& text, SDL_Color c) {
            TTF_Font* tf = GetFont(12, true);
            SDL_Rect b{tagX, row.y + 10, TextWidth(tf, text) + 16, 20};
            FillRoundedRect(renderer, b, 10, WithAlpha(c, 60));
            RenderTextCenteredInBox(renderer, tf, text, b, Color(t.textPrimary));
            tagX += b.w + 8;
        };
        if (i == 0) tag("BEST", t.accentPrimary);
        if (i == activeSource_) tag("IN USE", SDL_Color{120, 200, 140, 255});
        std::string sub = r.source.title;
        if (!r.region.empty()) sub += " \xC2\xB7 " + r.region;
        sub += " \xC2\xB7 " + (stats.Known(r.source.site) ? speedText(stats.Speed(r.source.site)) + " for you" : std::string("not used yet"));
        if (stats.Failures(r.source.site) > 0) sub += " \xC2\xB7 " + std::to_string(stats.Failures(r.source.site)) + " failed";
        TTF_Font* sf = GetFont(14);
        DrawText(renderer, sf, Ellipsize(sf, sub, row.w - 32), row.x + 16, row.y + 33, t.textSecondary);
        SDL_Rect hit;
        if (SDL_IntersectRect(&row, &listArea, &hit)) Touch::AddItem(hit, 100 + i);   // only the visible part
    }
    SDL_RenderSetClipRect(renderer, nullptr);
    if (n > shown) DrawScrollbar(renderer, x + w - 14, y + 96, shown * rowH - 8, (float)shown / n, pickerScrollPx_ / std::max(1, maxScroll));
    DrawHints(renderer, {{"DPAD", "Choose"}, {"A", "Use this source"}, {"B", "Close"}});
}

// ---- Screenshots and trailer ---------------------------------------------------------------------

std::string GameDetailsScreen::mediaKey() const {
    std::string folder = details.mappedFolder;
    if (folder.empty() && !details.consoleName.empty()) folder = getFolderForScrapedConsole(details.consoleName);
    return Art::PackKeyFor(folder);
}

// The name at the top of the page. PC and modern-console uploads are often file names
// ("Grand Theft Auto Vice City. 7z", "... v1.0.30"): the name Steam was searched with.
std::string GameDetailsScreen::displayTitle() const {
    const std::string title = details.title.empty() ? (listTitle_.empty() ? "Game" : listTitle_) : details.title;
    if (Art::UsesSteam(mediaKey())) {
        const std::string clean = Art::SteamSearchTerm(title);
        if (!clean.empty()) return clean;
    }
    return title;
}

bool GameDetailsScreen::startMedia() {
    const std::string key = mediaKey();
    const std::string title = listTitle_.empty() ? tapped_.title : listTitle_;
    if (key.empty() || title.empty()) return false;
    SDL_Log("media: looking up \"%s\" for %s", title.c_str(), key.c_str());
    std::shared_ptr<MediaJob> job = media_;
    std::thread([job, key, title] {
        std::optional<Art::Media> m;
        if (Art::UsesSteam(key)) {
            m = Art::AppSteamMedia().Find(title);   // PC and modern consoles: the Steam store
        } else {
            bool pending = false;
            for (int i = 0; i < 60; ++i) {   // the console's index may be downloading (up to ~15 s)
                m = Art::AppMedia().Find(key, title, &pending);
                if (!pending) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
        }
        SDL_Surface* shots[kMaxShots] = {};
        std::string captions[kMaxShots];
        if (m) {
            const std::string dir = Platform::AppPath("cache");
            mkdir(dir.c_str(), 0755);
            mkdir((dir + "/media").c_str(), 0755);
            std::vector<std::pair<std::string, std::string>> urls;   // url, caption
            if (!m->titleUrl.empty()) urls.push_back({m->titleUrl, "Title screen"});
            if (!m->snapUrl.empty()) urls.push_back({m->snapUrl, "Gameplay"});
            for (const auto& u : m->shots) urls.push_back({u, "Screenshot"});
            int n = 0;
            for (const auto& [url, caption] : urls) {
                if (n == kMaxShots) break;
                const std::string path = dir + "/media/" + std::to_string(std::hash<std::string>{}(url)) + ".img";
                struct stat st{};
                if (stat(path.c_str(), &st) != 0 || st.st_size == 0) {
                    Http::Request r;
                    r.url = url;
                    r.timeoutSeconds = 30;
                    r.compressed = false;
                    if (Http::Download(r, path) != Http::Result::Ok) continue;
                }
                SDL_Surface* img = ImageLoader::Load(path);
                if (!img) { std::remove(path.c_str()); continue; }   // not an image: fetch again next time
                shots[n] = img;
                captions[n] = caption;
                ++n;
            }
        }
        // Steam: the wide art for the top of the page (big enough to show sharp), and the logo.
        SDL_Surface* hero = nullptr;
        SDL_Surface* logo = nullptr;
        SDL_Surface* thumb = nullptr;
        if (m) {
            const std::string dir = Platform::AppPath("cache") + "/media/";
            auto fetchImage = [&dir](const std::string& url) -> SDL_Surface* {
                const std::string path = dir + std::to_string(std::hash<std::string>{}(url)) + ".img";
                struct stat st{};
                if (stat(path.c_str(), &st) != 0 || st.st_size == 0) {
                    Http::Request r;
                    r.url = url;
                    r.timeoutSeconds = 30;
                    r.compressed = false;
                    if (Http::Download(r, path) != Http::Result::Ok) { std::remove(path.c_str()); return nullptr; }
                }
                SDL_Surface* img = ImageLoader::Load(path);
                if (!img) std::remove(path.c_str());
                return img;
            };
            for (const auto& url : m->heroUrls) {
                hero = fetchImage(url);
                if (hero && hero->w >= 800) break;
                if (hero) { SDL_FreeSurface(hero); hero = nullptr; }
            }
            if (!m->logoUrl.empty()) logo = fetchImage(m->logoUrl);
            if (!m->youtubeId.empty()) thumb = fetchImage("https://i.ytimg.com/vi/" + m->youtubeId + "/mqdefault.jpg");
        }
        std::lock_guard<std::mutex> lock(job->mutex);
        job->hero = hero;
        job->logo = logo;
        job->trailerThumb = thumb;
        job->media = m;
        for (int i = 0; i < kMaxShots; ++i) {
            job->shots[i] = shots[i];
            job->captions[i] = captions[i];
        }
        job->done = true;
    }).detach();
    return true;
}

void GameDetailsScreen::pollMedia(SDL_Renderer* renderer) {
    std::lock_guard<std::mutex> lock(media_->mutex);
    if (!media_->done) return;
    media_->done = false;
    mediaInfo_ = media_->media;
    for (auto [surface, texture] : {std::pair<SDL_Surface**, SDL_Texture**>{&media_->hero, &heroTex_}, {&media_->logo, &logoTex_},
                                     {&media_->trailerThumb, &trailerThumb_}}) {
        if (!*surface) continue;
        *texture = SDL_CreateTextureFromSurface(renderer, *surface);
        if (*texture) {
            SDL_SetTextureBlendMode(*texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(*texture, SDL_ScaleModeLinear);
        }
        SDL_FreeSurface(*surface);
        *surface = nullptr;
    }
    for (int i = 0; i < kMaxShots; ++i) {
        if (!media_->shots[i]) continue;
        shotCaptions_[i] = media_->captions[i];
        shots_[i] = SDL_CreateTextureFromSurface(renderer, media_->shots[i]);
        SDL_FreeSurface(media_->shots[i]);
        media_->shots[i] = nullptr;
    }
}

std::vector<int> GameDetailsScreen::shotIndexes() const {
    std::vector<int> v;
    for (int i = 0; i < kMaxShots; ++i) if (shots_[i]) v.push_back(i);
    return v;
}

bool GameDetailsScreen::canPlayTrailer() const {
    return mediaInfo_ && !mediaInfo_->trailer.empty() && Platform::CanPlayTrailers();
}

void GameDetailsScreen::playTrailer() {
    if (!canPlayTrailer()) return;
    Platform::PlayTrailer(mediaInfo_->trailer, mediaInfo_->youtubeId);
}

void GameDetailsScreen::openViewer(int shot) {
    if (shot < 0 || shot >= kMaxShots || !shots_[shot]) return;
    viewerIndex_ = shot;
    viewerOpen_ = true;
}

// A screenshot, big: Left / Right switch, B closes.
void GameDetailsScreen::renderViewer(SDL_Renderer* renderer) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_Rect all{0, 0, SCREEN_W, SCREEN_H};
    SDL_RenderFillRect(renderer, &all);
    Touch::Block();
    const auto shots = shotIndexes();
    if (!shots_[viewerIndex_] || shots.empty()) { viewerOpen_ = false; return; }
    const bool several = shots.size() > 1;
    // Settle after a drag / an arrow: the picture eases back to the middle.
    if (!viewerDragging_) {
        viewerSlidePx_ *= 0.78f;
        if (std::fabs(viewerSlidePx_) < 1.0f) viewerSlidePx_ = 0.0f;
    }
    // The whole screen, keeping the picture's shape; its neighbor slides in beside it.
    auto draw = [&](int shot, int offset) {
        SDL_Texture* tex = shots_[shot];
        int tw = 0, th = 0;
        SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th);
        tw = std::max(1, tw);
        th = std::max(1, th);
        const float us = UiScale();
        float s = std::min((float)SCREEN_W / tw, (float)SCREEN_H / th);
        // Small pictures (retro screenshots, 240x160 on a GBA) are pixel art: blow them up by a
        // whole number of screen pixels per pixel, unsmoothed, so the pixels stay crisp.
        const bool pixelArt = tw < 640;
        if (pixelArt) s = std::max(1.0f, std::floor(s * us)) / us;
        SDL_Rect dst{0, 0, (int)std::lround(tw * s), (int)std::lround(th * s)};
        dst.x = (SCREEN_W - dst.w) / 2 + offset;
        dst.y = (SCREEN_H - dst.h) / 2;
        if (pixelArt) SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);
        SDL_RenderCopy(renderer, tex, nullptr, &dst);
        if (pixelArt) SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
    };
    const int slide = (int)viewerSlidePx_;
    draw(viewerIndex_, slide);
    if (several && slide < 0) draw(neighborShot(1), slide + SCREEN_W);
    if (several && slide > 0) draw(neighborShot(-1), slide - SCREEN_W);

    // Caption on a dark band at the top.
    for (int i = 0; i < 70; ++i) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, (Uint8)(150 - i * 2));
        SDL_RenderDrawLine(renderer, 0, i, SCREEN_W, i);
    }
    const int pos = (int)(std::find(shots.begin(), shots.end(), viewerIndex_) - shots.begin()) + 1;
    const std::string caption = shotCaptions_[viewerIndex_] +
                                (several ? "   " + std::to_string(pos) + " / " + std::to_string(shots.size()) : "");
    RenderTextCentered(renderer, GetFont(18, true), caption, SCREEN_W / 2, 26, Color(SDL_Color{255, 255, 255, 255}));

    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 32);   // tap the picture: close
    // Closing: B, a tap on the picture, or the touch back button (DrawHints' B).
    const SDL_Color disc{0, 0, 0, 150}, white{255, 255, 255, 235};
    if (several) {
        // Arrows at the sides (the whole side strip is the tap target).
        const int r = 30, cy = SCREEN_H / 2;
        for (int dir : {-1, 1}) {
            const int cx = dir < 0 ? 24 + r : SCREEN_W - 24 - r;
            FillCircle(renderer, cx, cy, r, disc);
            SDL_SetRenderDrawColor(renderer, white.r, white.g, white.b, white.a);
            for (int w = -2; w <= 2; ++w) {   // a thick chevron: < or >
                const int tipX = cx + dir * 8 + w, backX = cx - dir * 6 + w;
                SDL_RenderDrawLine(renderer, backX, cy - 13, tipX, cy);
                SDL_RenderDrawLine(renderer, tipX, cy, backX, cy + 13);
            }
            Touch::AddItem(dir < 0 ? SDL_Rect{0, 80, SCREEN_W / 5, SCREEN_H - 160}
                                   : SDL_Rect{SCREEN_W - SCREEN_W / 5, 80, SCREEN_W / 5, SCREEN_H - 160}, dir < 0 ? 30 : 31);
        }
        DrawHints(renderer, {{"DPAD", "Previous / next"}, {"B", "Close"}});
    } else {
        DrawHints(renderer, {{"B", "Close"}});
    }
    (void)t;
}

int GameDetailsScreen::neighborShot(int dir) const {
    const auto shots = shotIndexes();
    if (shots.empty()) return viewerIndex_;
    auto it = std::find(shots.begin(), shots.end(), viewerIndex_);
    int pos = it == shots.end() ? 0 : (int)(it - shots.begin());
    pos = (pos + (dir > 0 ? 1 : (int)shots.size() - 1)) % (int)shots.size();
    return shots[pos];
}

void GameDetailsScreen::stepViewer(int dir) {
    if (shotIndexes().size() < 2) return;
    viewerIndex_ = neighborShot(dir);
    viewerSlidePx_ += dir > 0 ? UiUtils::SCREEN_W : -UiUtils::SCREEN_W;   // was beside the old one: slides in from there
    viewerSlidePx_ = std::max(-(float)UiUtils::SCREEN_W, std::min(viewerSlidePx_, (float)UiUtils::SCREEN_W));
}

bool GameDetailsScreen::dragX(int dxPixels) {
    if (!viewerOpen_) return false;
    viewerDragging_ = true;
    // One picture: it moves a little and springs back.
    viewerSlidePx_ += shotIndexes().size() > 1 ? dxPixels : dxPixels / 3.0f;
    return true;
}

void GameDetailsScreen::dragXEnd(float vx) {
    if (!viewerDragging_) return;
    viewerDragging_ = false;
    if (shotIndexes().size() < 2) return;
    // Far enough, or a flick: the next / previous picture.
    if (viewerSlidePx_ < -UiUtils::SCREEN_W / 6.0f || vx < -700.0f) stepViewer(1);
    else if (viewerSlidePx_ > UiUtils::SCREEN_W / 6.0f || vx > 700.0f) stepViewer(-1);
}
