// The game page's drawing, on the UI kit (src/ui/Components.h): the hero (cover or Steam art,
// title, chips), the action buttons, the stats, the details card, Media, About, and the
// overlays (Sources list, screenshot viewer, remove confirmation, messages). Layout values come
// from GamePage::LayoutFor (GamePageLayout.h) and ui::Layout(); everything sits above
// ui::Layout().footerH (the hints, and the portrait tab bar) once scrolled to the end.
#include <algorithm>
#include <tuple>
#include <cmath>
#include <set>
#include <sstream>
#include "include/GameDetailsScreen.h"
#include "GamePageLayout.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/SiteStats.h"
#include "../../art/CoverShape.h"
#include "../../art/ArtPacks.h"
#include "../../art/SteamMedia.h"
#include "../../ui/Components.h"
#include "../../ui/Effects.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"

namespace {
using namespace UiUtils;

constexpr SDL_Color kRed{239, 93, 93, 255};
constexpr SDL_Color kWhite{255, 255, 255, 255};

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

std::string speedText(double bytesPerSecond) {
    char buf[32];
    if (bytesPerSecond >= 1024.0 * 1024.0) std::snprintf(buf, sizeof buf, "%.1f MB/s", bytesPerSecond / (1024.0 * 1024.0));
    else std::snprintf(buf, sizeof buf, "%.0f KB/s", bytesPerSecond / 1024.0);
    return buf;
}

// A style's font with another weight (the kit's styles fix size per class; the page bolds some).
TTF_Font* styleFont(ui::Style style, Weight weight) {
    return ui::Font(style, weight);
}

SDL_Color loColor() {
    const ThemeColors& t = Theme::getInstance().colors();
    return Mix(t.textSecondary, t.textPrimary, 0.45f);
}

GamePage::PageLayout pageLayout() { return GamePage::LayoutFor(ui::Layout(), ui::kOverlayPillBottom); }

// The scrolled page lives in a band above the footer (R17): its touch targets only count
// for their part inside the band (the drawing is clipped to it).
void touchIn(const SDL_Rect& rect, const SDL_Rect& band, int id) {
    SDL_Rect both;
    if (SDL_IntersectRect(&rect, &band, &both)) Touch::AddItem(both, id);
}
}  // namespace

// ---- Pictures --------------------------------------------------------------------------------

SDL_Texture* GameDetailsScreen::shownHero() const { return pageLayout().showsHero ? heroTex_ : nullptr; }

SDL_Texture* GameDetailsScreen::backdropSource() const {
    if (shownHero()) return shownHero();
    // Portrait: the cover, the same picture as the band on top.
    if (!pageLayout().showsHero && iconTexture) return iconTexture;
    // Retro games: the gameplay picture, else any screenshot, else the cover.
    for (int i = 0; i < kMaxShots; ++i) if (shots_[i] && shotCaptions_[i] == "Gameplay") return shots_[i];
    for (int i = 0; i < kMaxShots; ++i) if (shots_[i]) return shots_[i];
    return iconTexture;
}

// The kit caches blurred and rounded copies by key: one per picture of this game's page.
std::string GameDetailsScreen::keyOf(SDL_Texture* tex) const {
    if (!tex) return "";
    if (tex == iconTexture && !listCoverUrl_.empty()) return listCoverUrl_;   // the list's copies are the same picture
    std::string role = "cover";
    if (tex == heroTex_) role = "hero";
    else if (tex == trailerThumb_) role = "trailer";
    else
        for (int i = 0; i < kMaxShots; ++i)
            if (tex == shots_[i]) role = "shot" + std::to_string(i);
    return "game:" + tappedUrl_ + "#" + role;
}

float GameDetailsScreen::galleryScrollTarget() const {
    return (float)std::max(0, galleryBottom_ + ui::space::s7 - (SCREEN_H - ui::Layout().footerH));
}

// The page's backdrop: the art blurred and darkened behind everything (ui::Backdrop).
// Landscape: Steam's wide art sharp across the top, drifting up slower than the page and
// fading as it scrolls. Portrait: the card's cover (never Steam's art) fills a band at the top
// of the page, fading into the backdrop under the title.
void GameDetailsScreen::renderBackdrop(SDL_Renderer* renderer, float scroll, bool portrait, int artH) {
    const ThemeColors& t = Theme::getInstance().colors();
    const int W = SCREEN_W, H = SCREEN_H;
    const SDL_Color dark = t.backgroundDark;
    SDL_Texture* src = backdropSource();
    ui::Backdrop(renderer, src, keyOf(src));
    if (portrait) {
        SDL_Texture* art = iconTexture ? iconTexture : src;
        const int y = -(int)std::lround(scroll);
        if (art && y + artH > 0) {
            ui::DrawFill(renderer, art, SDL_Rect{0, y, W, artH}, 255);
            // The mockup's shade: a little at the top (the back button), clear, then solid under the text.
            const int a = artH * 30 / 100, b = artH * 72 / 100;
            FillVerticalGradient(renderer, SDL_Rect{0, y, W, a}, WithAlpha(dark, 77), WithAlpha(dark, 0));
            FillVerticalGradient(renderer, SDL_Rect{0, y + a, W, b - a}, WithAlpha(dark, 0), WithAlpha(dark, 204));
            FillVerticalGradient(renderer, SDL_Rect{0, y + b, W, artH - b + 1}, WithAlpha(dark, 204), WithAlpha(dark, 255));
        }
        return;
    }
    if (heroTex_) {
        // Full screen, its lower part fading into the blurred backdrop.
        const float fade = std::max(0.0f, 1.0f - scroll / (H * 0.58f));
        if (fade > 0.0f) {
            SDL_Rect box{0, -(int)(scroll * 0.45f), W, H};
            ui::DrawFill(renderer, heroTex_, box, (Uint8)(255 * fade));
            FillVerticalGradient(renderer, SDL_Rect{0, box.y + H * 45 / 100, W, H * 55 / 100 + 2},
                                 WithAlpha(dark, 0), WithAlpha(dark, (Uint8)(150 * fade)));
        }
    }
    // Darker on the left, where the text is, and toward the bottom.
    FillHorizontalGradient(renderer, SDL_Rect{0, 0, W * 70 / 100, H}, WithAlpha(dark, 200), WithAlpha(dark, 0));
    FillVerticalGradient(renderer, SDL_Rect{0, H / 2, W, H / 2}, WithAlpha(dark, 0), WithAlpha(dark, 150));
}

// ---- The page ----------------------------------------------------------------------------------

void GameDetailsScreen::render(SDL_Renderer* renderer, TTF_Font* font) {
    (void)font;
    const ThemeColors& t = Theme::getInstance().colors();
    pollMedia(renderer);
    syncViewerRotation();
    updateRetro();
    const ui::LayoutInfo& L = ui::Layout();
    const GamePage::PageLayout P = pageLayout();
    const int W = SCREEN_W, H = SCREEN_H, M = P.margin;
    const int contentBottom = H - L.footerH;
    const bool portrait = P.portrait;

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
    renderBackdrop(renderer, pageScroll_, portrait, P.artH);
    // Tapping the picture shows it full screen (registered first: the page's buttons win over it).
    if (artTexture()) {
        if (portrait) {
            if (P.artH + off > 0) Touch::AddItem(SDL_Rect{0, off, W, P.artH}, kTapArt);
        } else if (heroTex_) {
            Touch::AddItem(SDL_Rect{0, 0, W, contentBottom}, kTapArt);
        }
    }
    // Everything that scrolls is clipped to the band above the footer (R17); reset before the
    // fixed top controls, the footer and the overlays.
    const SDL_Rect band{0, 0, W, contentBottom};
    SDL_RenderSetClipRect(renderer, &band);

    using Downloads::State;
    const std::optional<Downloads::Entry> queued = queueEntry();
    const State qs = queued ? queued->state : State::Canceled;
    const bool downloading = qs == State::Downloading || qs == State::Finishing;
    const bool removingGame = removing();   // Remove pressed: the files are going (on the queue's worker)
    const bool installed = qs == State::Done && queued && !queued->installedFiles.empty() && !removingGame;
    const bool sourcesRow = showSourcesRow() && Sources::SwitchAllowed(queued ? std::optional<State>(qs) : std::nullopt, false, false);
    const std::string consoleLabel = StripTrailingCount(details.consoleName);
    const SDL_Color hi = t.textPrimary;
    const SDL_Color lo = loColor();
    const ui::KitMetrics& kit = ui::Kit();

    // ---- Landscape: the cover on the right of the hero, when there's no wide art -------------
    int cardW = 0;
    if (!portrait && !heroTex_ && iconTexture) {
        int cw = 0, ch = 0;
        Art::FitCover(Art::CurrentCoverShape(), P.coverMaxW, P.coverMaxH, cw, ch);
        const SDL_Rect card{W - M - cw, P.coverTop + (P.coverBandH - ch) / 2 + off, cw, ch};
        ui::Picture(renderer, card, iconTexture, keyOf(iconTexture));   // never dimmed
        cardW = cw;
    }
    const int s720 = H;   // landscape values below are the Handheld page's, scaled by the canvas height
    const int textW = portrait ? W - 2 * M
                      : cardW > 0 ? W - 2 * M - cardW - 56 * s720 / 720
                                  : std::min(W - 2 * M, std::max(560 * s720 / 720, W * 60 / 100));

    // ---- Hero text, from the bottom up: chips, summary (landscape), logo or title, eyebrow ------
    {
        int y = portrait ? P.artH - P.textGap : P.buttonsY - P.textGap;
        std::vector<std::string> chips;
        std::string genres = mediaInfo_ && !mediaInfo_->genres.empty() ? mediaInfo_->genres : details.genre;
        std::stringstream in(genres);
        for (std::string g; std::getline(in, g, ',') && chips.size() < 3;) if (!trimmed(g).empty()) chips.push_back(trimmed(g));
        if (!chips.empty()) {
            y -= kit.chipH;
            int cx = M;
            for (const auto& c : chips) {
                const int cw = ui::ChipWidth(c);
                if (cx + cw > M + textW) break;
                ui::Chip(renderer, cx, y + off, c);
                cx += cw + ui::space::s2 + 2;
            }
            y -= portrait ? ui::space::s3 : ui::space::s4 + 2;
        }
        if (!portrait) {
            const std::string summary = mediaInfo_ && !mediaInfo_->summary.empty() ? mediaInfo_->summary : leadOf(details.about);
            if (!summary.empty()) {
                TTF_Font* sf = ui::Font(ui::Style::Body);
                const int lh = TextHeight(sf) + 2;
                std::vector<std::string> lines = WrapText(sf, ClampTextToLines(summary, sf, textW, 2), textW);
                if (lines.size() > 2) lines.resize(2);
                y -= (int)lines.size() * lh;
                for (size_t i = 0; i < lines.size(); ++i) DrawText(renderer, sf, lines[i], M, y + off + (int)i * lh, lo);
                y -= ui::space::s4;
            }
        }
        int lw = 0, lh = 0;
        if (logoTex_) SDL_QueryTexture(logoTex_, nullptr, nullptr, &lw, &lh);
        if (lw > 0 && lh > 0) {
            const int maxW = portrait ? textW : std::min(textW, 460 * s720 / 720), maxH = portrait ? P.artH / 4 : 140 * s720 / 720;
            const float s = std::min((float)maxW / lw, (float)maxH / lh);
            SDL_Rect logo{M, 0, (int)(lw * s), (int)(lh * s)};
            y -= logo.h;
            logo.y = y + off;
            SDL_RenderCopy(renderer, logoTex_, nullptr, &logo);
            y -= ui::space::s4 + 2;
        } else {
            TTF_Font* tf = ui::Font(ui::Style::Title);
            const std::string title = displayTitle();
            std::vector<std::string> lines = WrapText(tf, ClampTextToLines(title, tf, textW, 2), textW);
            if (lines.size() > 2) lines.resize(2);
            const int tlh = TextHeight(tf) - 4;
            y -= (int)lines.size() * tlh;
            for (size_t i = 0; i < lines.size(); ++i) DrawText(renderer, tf, lines[i], M, y + off + (int)i * tlh, hi);
            y -= ui::space::s3;
        }
        TTF_Font* ef = ui::Font(ui::Style::Label);
        if (portrait) {
            // "Game Boy Advance · Hexrom" (the mockup's eyebrow).
            std::string eyebrow = consoleLabel;
            if (!site_.empty()) eyebrow += (eyebrow.empty() ? "" : " \xC2\xB7 ") + site_;
            if (!eyebrow.empty()) DrawText(renderer, ef, Ellipsize(ef, eyebrow, textW), M, y - TextHeight(ef) + off, WithAlpha(hi, 184));
        } else if (!consoleLabel.empty()) {
            DrawText(renderer, styleFont(ui::Style::Label, Weight::Bold), upperAscii(consoleLabel), M, y - 20 * s720 / 720 + off,
                     t.accentPrimary);
        }
    }

    // ---- Actions: the Download button, then square icon buttons -------------------------------
    actionIds_.clear();
    std::string primaryLabel;
    int below = P.buttonsY + kit.buttonH;   // page y under the buttons
    bool actionsWrapped = false;            // the icons went to a second row
    if (details.isStore) {
        // A PC store's game: Play when installed, Install when owned and the launcher can install
        // it, else its Store page; the store page also as an icon beside Play / Install.
        const Stores::StoreGame& g = details.store;
        Uint32 icon = Icon::Public;
        ui::ButtonKind kind = ui::ButtonKind::Primary;
        if (g.installed && !g.playUri.empty()) { primaryLabel = "Play"; icon = Icon::Play; }
        else if (g.owned && !g.installUri.empty()) { primaryLabel = "Install"; icon = Icon::Download; }
        else if (!g.storeUri.empty()) { primaryLabel = "Store page"; icon = Icon::Public; }
        else { primaryLabel = g.owned ? "In your library" : "Unavailable"; icon = Icon::Close; kind = ui::ButtonKind::Secondary; }
        if (!storeStatus_.empty() && SDL_GetTicks() - storeStatusAt_ < 4000) { primaryLabel = storeStatus_; icon = Icon::Schedule; }
        std::vector<int> icons;
        if (!g.storeUri.empty() && icon != Icon::Public) icons.push_back(37);
        const int bh = kit.buttonH, gap = ui::space::s3;
        const GamePage::ActionRow row = GamePage::FitActions(W - 2 * M, ui::ButtonWidth(kind, icon, primaryLabel), P.primaryMinW,
                                                             (int)icons.size(), bh, gap, portrait);
        const int by = P.buttonsY;
        touchIn(ui::Button(renderer, M, by + off, kind, icon, primaryLabel, focusRow_ == 0 && actionIdx_ == 0, -1, -1.0f, row.primaryW),
                band, 0);
        actionIds_.push_back(0);
        int bx = row.wrap ? M : M + row.primaryW + gap;
        const int iy = row.wrap ? by + bh + gap : by;
        for (int id : icons) {
            const int idx = (int)actionIds_.size();
            touchIn(ui::Button(renderer, bx, iy + off, ui::ButtonKind::Icon, Icon::Public, "", focusRow_ == 0 && actionIdx_ == idx, -1),
                    band, id);
            actionIds_.push_back(id);
            bx += bh + gap;
        }
        below = iy + bh;
        actionsWrapped = row.wrap;
    } else {
        const bool idle = !queued || qs == State::Canceled;
        const bool needsCheck = (idle && details.downloadUrl.empty() && !details.verifyUrl.empty()) || qs == State::NeedsCheck;
        const bool available = !idle || !details.downloadUrl.empty() || needsCheck || torrentOnly();
        const bool askConsole = idle && needsConsole();   // no ROM folder yet: pick the console first
        bool checking;
        {
            std::lock_guard<std::mutex> lock(refetch_->mutex);
            checking = refetch_->busy;
        }
        float progress = -1.0f;
        Uint32 icon = Icon::Download;
        if (removingGame) { primaryLabel = "Removing\xE2\x80\xA6"; icon = Icon::Schedule; }
        else if (downloading) {
            const auto& q = *queued;
            if (qs == State::Downloading && q.bytesTotal > 0) progress = std::min(1.0f, float(q.bytesDone) / float(q.bytesTotal));
            primaryLabel = qs == State::Finishing ? "Finishing\xE2\x80\xA6" :
                           progress >= 0.0f ? "Downloading " + std::to_string((int)(progress * 100)) + "%" : "Downloading\xE2\x80\xA6";
            icon = Icon::Downloading;
            if (progress < 0.0f) progress = 0.0f;   // the faint fill: it's under way
        } else if (!available) { primaryLabel = "Unavailable"; icon = Icon::Close; }
        else if (checking) { primaryLabel = "Loading\xE2\x80\xA6"; icon = Icon::Schedule; }
        else if (browserOpen_ || hostCheckOpen_) { primaryLabel = "Checking\xE2\x80\xA6"; icon = Icon::Schedule; }
        else if (askConsole) { primaryLabel = "Choose console"; icon = Icon::Gamepad; }
        else if (needsCheck) { primaryLabel = "Pass check & download"; icon = Icon::Public; }
        else if (qs == State::Queued) { primaryLabel = "Queued"; icon = Icon::Schedule; }
        else if (qs == State::Paused) { primaryLabel = "Resume"; icon = Icon::Play; }
        else if (qs == State::Failed) { primaryLabel = "Retry"; icon = Icon::Refresh; }
        else if (qs == State::Done) { primaryLabel = "Installed"; icon = Icon::CheckCircle; }
        else primaryLabel = "Download";
        const ui::ButtonKind kind = removingGame || !available ? ui::ButtonKind::Secondary
                                    : qs == State::Failed ? ui::ButtonKind::Danger : ui::ButtonKind::Primary;

        // While it downloads: Pause / Resume and Cancel, as on Downloads. The pause button stays
        // (as Resume) once paused, so Cancel never slides under a second press.
        struct IconButton { int id; Uint32 icon; ui::ButtonKind kind; };
        std::vector<IconButton> icons;
        if (downloading) icons.push_back({9, Icon::Pause, ui::ButtonKind::Icon});
        else if (qs == State::Paused) icons.push_back({9, Icon::Play, ui::ButtonKind::Icon});
        if (downloading || qs == State::Queued || qs == State::Paused) icons.push_back({10, Icon::Close, ui::ButtonKind::Danger});
        if (sourcesRow && !portrait) icons.push_back({6, Icon::Layers, ui::ButtonKind::Icon});   // Portrait: the top pill
        if (idle && available && !askConsole) icons.push_back({35, Icon::Gamepad, ui::ButtonKind::Icon});   // save it for another console
        if (idle && available && !askConsole && !needsCheck && !torrentOnly() && !details.torrentUrl.empty() && Downloads::TorrentsAvailable())
            icons.push_back({36, Icon::Hub, ui::ButtonKind::Icon});   // the same files by torrent (Internet Archive, FitGirl)
        if (canPlayTrailer()) icons.push_back({29, Icon::Movie, ui::ButtonKind::Icon});
        if (installed) icons.push_back({3, Icon::Delete, ui::ButtonKind::Danger});

        const int bh = kit.buttonH, gap = ui::space::s3;
        const GamePage::ActionRow row = GamePage::FitActions(W - 2 * M, ui::ButtonWidth(kind, icon, primaryLabel), P.primaryMinW,
                                                             (int)icons.size(), bh, gap, portrait);
        const int by = P.buttonsY;
        touchIn(ui::Button(renderer, M, by + off, kind, icon, primaryLabel, focusRow_ == 0 && actionIdx_ == 0, -1, progress,
                           row.primaryW), band, 0);
        actionIds_.push_back(0);
        int bx = row.wrap ? M : M + row.primaryW + gap;
        const int iy = row.wrap ? by + bh + gap : by;
        for (const auto& b : icons) {
            const int idx = (int)actionIds_.size();
            touchIn(ui::Button(renderer, bx, iy + off, b.kind, b.icon, "", focusRow_ == 0 && actionIdx_ == idx, -1), band, b.id);
            actionIds_.push_back(b.id);
            bx += bh + gap;
        }
        below = iy + bh;
        actionsWrapped = row.wrap;
        if (sourcesRow && portrait) actionIds_.push_back(6);   // the pill at the top: last in the row for the D-pad
    }
    actionIdx_ = std::max(0, std::min(actionIdx_, (int)actionIds_.size() - 1));

    // One line under the buttons: progress, why it failed / where it went, or the source.
    TTF_Font* lineFont = ui::Font(ui::Style::Caption);
    {
        std::string line;
        SDL_Color color = lo;
        if (downloading) {
            line = qs == State::Finishing ? queued->status : Downloads::ProgressLine(*queued);
        } else if ((qs == State::Failed || qs == State::Done || qs == State::NeedsCheck) && !queued->status.empty()) {
            line = queued->status;
            if (qs == State::Failed) color = kRed;
        } else if ((!queued || qs == State::Canceled) && needsConsole()) {
            line = details.downloadNote.empty() ? "Plunder can't tell which console this is for. Pick one to download it." : details.downloadNote;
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
                   (fromReason_.empty() ? "" : " \xC2\xB7 " + fromReason_) + " \xC2\xB7 " + std::to_string(ranked_.size()) +
                   (Sources::OneSite(ranked_) ? " uploads" : " sources");
        }
        below += ui::space::s3;
        if (!line.empty()) {
            DrawText(renderer, lineFont, Ellipsize(lineFont, line, W - 2 * M), M, below + off, color);
            below += TextHeight(lineFont);
        }
    }

    // ---- Stats: icon, value, label (landscape: a strip split by thin lines; Portrait: tiles) ----
    struct Stat { Uint32 icon; std::string value, label; };
    std::vector<Stat> stats, more;
    auto stat = [&](Uint32 icon, const std::string& v, const char* label) {
        std::string low = v;
        for (char& c : low) c = (char)std::tolower((unsigned char)c);
        if (v.empty() || low == "unknown" || low == "n/a" || low == "-") return;   // sites' placeholders
        ((int)stats.size() < P.maxStats ? stats : more).push_back({icon, v, label});
    };
    if (!portrait) stat(Icon::Gamepad, consoleLabel, "Console");   // Portrait: in the eyebrow
    stat(Icon::SdCard, details.fileSize, "Size");
    stat(Icon::Calendar, details.releaseDate, "Released");
    stat(Icon::Public, details.language, "Region");
    if (ranked_.size() > 1) {
        std::set<std::string> sites;
        for (const auto& r : ranked_) sites.insert(r.source.site);
        stat(Icon::Hub, std::to_string(ranked_.size()) + (sites.size() > 1 ? " sites" : " uploads"), "Sources");
    }
    stat(Icon::Download, details.downloads, "Downloads");
    int py;   // page y: where the next section goes
    TTF_Font* valueFont = styleFont(ui::Style::Body, Weight::SemiBold);
    TTF_Font* labelFont = ui::Font(ui::Style::Caption);
    if (portrait) {
        py = below + ui::space::s4;
        if (!stats.empty()) {
            const int n = (int)stats.size(), gap = ui::space::s2, pad = ui::space::s3;
            const int sw = (W - 2 * M - (n - 1) * gap) / n;
            TTF_Font* vf = styleFont(ui::Style::Body, Weight::Bold);
            const int sh = 2 * pad + TextHeight(vf) + TextHeight(labelFont);
            for (int i = 0; i < n; ++i) {
                const SDL_Rect box{M + i * (sw + gap), py + off, sw, sh};
                ui::Tile(renderer, box, false, -1);
                DrawText(renderer, vf, Ellipsize(vf, stats[i].value, sw - 2 * pad), box.x + pad, box.y + pad, hi);
                DrawText(renderer, labelFont, Ellipsize(labelFont, stats[i].label, sw - 2 * pad), box.x + pad,
                         box.y + pad + TextHeight(vf), lo);
            }
            py += sh + P.sectionGap;
        }
        // The description's first lines (the mockup's text under the stats).
        const std::string summary = mediaInfo_ && !mediaInfo_->summary.empty() ? mediaInfo_->summary : leadOf(details.about);
        if (!summary.empty()) {
            TTF_Font* sf = ui::Font(ui::Style::Body);
            const int lh = TextHeight(sf) + 4;
            std::vector<std::string> lines = WrapText(sf, ClampTextToLines(summary, sf, W - 2 * M, 4), W - 2 * M);
            if (lines.size() > 4) lines.resize(4);
            for (size_t i = 0; i < lines.size(); ++i) DrawText(renderer, sf, lines[i], M, py + off + (int)i * lh, lo);
            py += (int)lines.size() * lh + P.sectionGap;
        }
    } else {
        const int k = P.statsH;   // the strip's parts, in 58ths of its height (the Handheld strip)
        const int statsY = GamePage::StatsTop(P, actionsWrapped, kit.buttonH, ui::space::s3);
        if (!stats.empty()) {
            const int n = (int)stats.size(), sw = (W - 2 * M) / n;
            for (int i = 0; i < n; ++i) {
                const int x0 = M + i * sw, pad = i ? 28 * k / 58 : 0, sy = statsY + off;
                if (i) {
                    SDL_SetRenderDrawColor(renderer, hi.r, hi.g, hi.b, 45);
                    SDL_Rect sep{x0, sy + 8 * k / 58, 1, 42 * k / 58};
                    SDL_RenderFillRect(renderer, &sep);
                }
                DrawIcon(renderer, stats[i].icon, x0 + pad + 16 * k / 58, sy + 29 * k / 58, 30 * k / 58, WithAlpha(hi, 210));
                DrawText(renderer, valueFont, Ellipsize(valueFont, stats[i].value, sw - pad - 60 * k / 58), x0 + pad + 44 * k / 58,
                         sy + 5 * k / 58, hi);
                DrawText(renderer, labelFont, stats[i].label, x0 + pad + 44 * k / 58, sy + 33 * k / 58, lo);
            }
        }
        py = statsY + P.statsH + P.sectionGap + ui::space::s3;
    }

    // ---- Below the fold ----------------------------------------------------------------------
    TTF_Font* headingFont = ui::Font(ui::Style::Heading);
    const int headingH = TextHeight(headingFont) + ui::space::s4;
    auto detailsCard = [&]() {
        // Details card: who made it, and the rest of the facts (Portrait: two columns).
        std::vector<std::pair<std::string, std::string>> info;
        if (details.showFields)   // a site's own facts first (1337x: seeders, leechers, uploader)
            for (const auto& f : details.fields) info.push_back({f.label, f.value});
        if (mediaInfo_ && !mediaInfo_->developer.empty()) info.push_back({"Developer", mediaInfo_->developer});
        if (!details.publisher.empty()) info.push_back({"Publisher", details.publisher});
        if (!details.genre.empty() && !(mediaInfo_ && !mediaInfo_->genres.empty())) info.push_back({"Genre", details.genre});
        for (const auto& s : more) info.push_back({s.label, s.value});
        if (info.size() > 4) info.resize(4);
        if (info.empty()) return;
        const int n = (int)info.size(), cols = portrait ? std::min(n, 2) : n, rows = (n + cols - 1) / cols;
        TTF_Font* lf = ui::Font(ui::Style::Label);
        TTF_Font* vf = valueFont;
        const int padX = portrait ? ui::space::s4 : 28 * s720 / 720, padY = portrait ? ui::space::s3 : 20 * s720 / 720;
        const int cellH = 2 * padY + TextHeight(lf) + TextHeight(vf) + ui::space::s1;
        const int cardW = portrait ? W - 2 * M : std::min(W - 2 * M, n * 330 * s720 / 720);
        const SDL_Rect card{M, py + off, cardW, rows * cellH};
        ui::Tile(renderer, card, false, -1);
        const int cw = card.w / cols;
        for (int i = 0; i < n; ++i) {
            const int x0 = card.x + (i % cols) * cw, y0 = card.y + (i / cols) * cellH;
            if (i % cols) {
                SDL_SetRenderDrawColor(renderer, hi.r, hi.g, hi.b, 40);
                SDL_Rect sep{x0, y0 + padY, 1, cellH - 2 * padY};
                SDL_RenderFillRect(renderer, &sep);
            }
            DrawText(renderer, lf, info[i].first, x0 + padX, y0 + padY, lo);
            DrawText(renderer, vf, Ellipsize(vf, info[i].second, cw - 2 * padX), x0 + padX, y0 + padY + TextHeight(lf) + ui::space::s1, hi);
        }
        py += card.h + P.sectionGap;
    };
    if (!portrait) detailsCard();

    // Media: the trailer and screenshots, 16:9 tiles in a row that scrolls sideways.
    stripTiles_.clear();
    if (canPlayTrailer()) stripTiles_.push_back(-1);
    for (int i : shotIndexes()) stripTiles_.push_back(i);
    galleryIdx_ = std::max(0, std::min(galleryIdx_, (int)stripTiles_.size() - 1));
    if (stripTiles_.empty() && focusRow_ == 1) focusRow_ = 0;
    galleryTop_ = galleryBottom_ = py;
    if (!stripTiles_.empty()) {
        DrawText(renderer, headingFont, "Media", M, py + off, hi);
        py += headingH;
        galleryTop_ = py;
        const int th = P.tileH, tw = th * 16 / 9, gap = portrait ? ui::space::s3 : L.gap + 4;
        const int n = (int)stripTiles_.size(), rowW = W - 2 * M, total = n * (tw + gap) - gap;
        galleryMax_ = (float)std::max(0, total - rowW);
        if (galleryFree_) {
            // Moved by touch: a flick slides on and slows down; the focus stays on a tile in view.
            const Uint32 now = SDL_GetTicks();
            if (galleryVel_ != 0.0f && !galleryDragging_) {
                const float dt = std::min(0.05f, (now - galleryTick_) / 1000.0f);
                galleryScroll_ += galleryVel_ * dt;
                galleryVel_ *= std::pow(0.02f, dt);
                if (std::fabs(galleryVel_) < 30.0f || galleryScroll_ <= 0.0f || galleryScroll_ >= galleryMax_) galleryVel_ = 0.0f;
            }
            galleryTick_ = now;
            galleryScroll_ = std::max(0.0f, std::min(galleryScroll_, galleryMax_));
            const int step = tw + gap;
            const int first = std::min(n - 1, (int)std::ceil(galleryScroll_ / step));
            const int last = std::max(first, std::min(n - 1, (int)std::floor((galleryScroll_ + rowW - tw) / step)));
            galleryIdx_ = std::max(first, std::min(galleryIdx_, last));
        } else {
            float want = galleryScroll_;
            const float fx = (float)galleryIdx_ * (tw + gap);
            if (fx - want > rowW - tw) want = fx - (rowW - tw);
            if (fx < want) want = fx;
            want = std::max(0.0f, std::min(want, galleryMax_));
            galleryScroll_ += (want - galleryScroll_) * 0.3f;
            if (std::fabs(want - galleryScroll_) < 0.5f) galleryScroll_ = want;
        }
        for (int k = 0; k < n; ++k) {
            const int tile = stripTiles_[k];
            SDL_Texture* source = tile >= 0 ? shots_[tile] : trailerThumb_ ? trailerThumb_ : heroTex_ ? heroTex_ : backdropSource();
            const SDL_Rect box{M + k * (tw + gap) - (int)galleryScroll_, py + off, tw, th};
            const int id = tile < 0 ? 29 : 20 + tile;
            if (box.x > W || box.x + box.w < 0 || box.y > H || box.y + box.h < 0) continue;
            const bool focused = focusRow_ == 1 && galleryIdx_ == k;
            touchIn(ui::Card(renderer, box, source, "", "", focused, -1, keyOf(source)), band, id);
            if (tile < 0) {
                // The trailer: darkened, a play disc in the middle and its name at the bottom left.
                const SDL_Rect d = ui::CardArtRect(box, false, false, focused);
                FillRoundedRect(renderer, d, ui::CardRadius(d), SDL_Color{0, 0, 0, 110});
                const int disc = th * 32 / 168;
                FillCircle(renderer, d.x + d.w / 2, d.y + d.h / 2 - disc / 4, disc, WithAlpha(kWhite, 235));
                DrawIcon(renderer, Icon::Play, d.x + d.w / 2 + 2, d.y + d.h / 2 - disc / 4, disc * 5 / 4, SDL_Color{16, 20, 24, 255});
                TTF_Font* lf = styleFont(ui::Style::Label, Weight::SemiBold);
                DrawText(renderer, lf, "Trailer", d.x + ui::space::s4, d.y + d.h - ui::space::s4 - TextHeight(lf), kWhite);
            }
        }
        py += th;
        galleryBottom_ = py;
        py += P.sectionGap + ui::space::s1;
    }
    if (portrait) detailsCard();

    // Achievements (RetroAchievements): GameDetailsRetro.cpp.
    renderAchievements(renderer, py, off, band);

    // About: the whole description, plain text on the page.
    aboutTop_ = py;
    const bool aboutHasText = std::any_of(details.about.begin(), details.about.end(), [](unsigned char c) { return !std::isspace(c); });
    if (aboutHasText) {
        DrawText(renderer, headingFont, "About", M, py + off, hi);
        py += headingH;
        TTF_Font* bodyFont = ui::Font(ui::Style::Body);
        const int lineH = TextHeight(bodyFont) + 6;
        const int textWidth = portrait ? W - 2 * M : std::min(W - 2 * M, 1000 * s720 / 720);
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
        py += (int)aboutWrapped.size() * lineH + ui::space::s6;
    }
    // Where it all comes from.
    {
        std::string credit = "Game info from " + (ranked_.empty() || activeSource_ < 0 ? site_ : ranked_[activeSource_].source.site);
        if (mediaInfo_) credit += !mediaInfo_->source.empty() ? " \xC2\xB7 Pictures from " + mediaInfo_->source :
                                  heroTex_ || Art::UsesSteam(mediaKey()) ? " \xC2\xB7 Pictures from Steam" : " \xC2\xB7 Pictures from libretro-thumbnails";
        TTF_Font* cf = ui::Font(ui::Style::Caption);
        credit = Ellipsize(cf, credit, W - 2 * M);
        DrawText(renderer, cf, credit, (W - TextWidth(cf, credit)) / 2, py + off, WithAlpha(lo, 150));
        py += TextHeight(cf);
    }
    // The end of the page scrolls up to just above the footer (R17).
    pageMaxScroll_ = (float)std::max(0, py + ui::space::s5 - contentBottom);
    if (galleryFollow_) {   // D-pad down to the Media row: now that it's measured, bring it into view
        galleryFollow_ = false;
        pageScrollTarget_ = std::min(galleryScrollTarget(), pageMaxScroll_);
    }

    SDL_RenderSetClipRect(renderer, nullptr);
    // More below: the page fades out above the footer instead of stopping at a hard edge.
    if (pageScroll_ < pageMaxScroll_ - 1.0f) {
        const int fh = std::min(L.footerH, contentBottom / 8);
        FillVerticalGradient(renderer, SDL_Rect{0, contentBottom - fh, W, fh}, WithAlpha(t.backgroundDark, 0),
                             WithAlpha(t.backgroundDark, 235));
        // ...and stays that dark behind the hints, down to the bottom edge: over bright art (Steam's, full
        // screen) the band would otherwise end in mid-air with the art showing again below it.
        FillRoundedRect(renderer, SDL_Rect{0, contentBottom, W, H - contentBottom}, 0, WithAlpha(t.backgroundDark, 235));
    }
    // Scrolled: a fade at the top keeps the back button and the downloads pill clear of the page.
    if (pageScroll_ > 1.0f)
        FillVerticalGradient(renderer, SDL_Rect{0, 0, W, L.headerH + ui::space::s5},
                             WithAlpha(t.backgroundDark, (Uint8)std::min(230.0f, pageScroll_ * 2.0f)), WithAlpha(t.backgroundDark, 0));

    // ---- Top controls: back (Portrait, and touch mode where the hints are hidden); Sources (Portrait)
    {
        const int bh = kit.buttonH;
        const int ty = portrait ? P.topControlsY : ui::space::s5;
        if (portrait || TouchMode()) ui::Button(renderer, M, ty, ui::ButtonKind::Icon, Icon::ChevronLeft, "", false, kTapBack);
        if (portrait && sourcesRow) {
            const std::string label = std::to_string(ranked_.size()) + (Sources::OneSite(ranked_) ? " uploads" : " sources");
            const int pw = ui::PillWidth(label, SDL_Color{0, 0, 0, 0}, Icon::Layers);
            const bool focused = focusRow_ == 0 && !actionIds_.empty() && actionIds_[actionIdx_] == 6;
            ui::Pill(renderer, W - M - pw, ty + (bh - kit.pillH) / 2, label, SDL_Color{0, 0, 0, 0}, Icon::Layers, focused, 6);
        }
    }

    // ---- Footer ---------------------------------------------------------------------------------
    if (showDownloadPopup || (confirmRemove_ && installed) || pickerOpen_ || viewerOpen_ || achSheet_ >= 0 || achListOpen_) {
        // the popup / confirmation / Sources list / screenshot viewer / achievement sheet draws its own hints
    } else if (focusRow_ == 3) {
        ui::HintBar(renderer, {{"DPAD", "Move"}, {"A", achIdx_ >= achCount_ ? "View all" : "Details"}, {"B", "Back"}});
    } else if (focusRow_ == 1 && !stripTiles_.empty()) {
        ui::HintBar(renderer, {{"DPAD", "Move"}, {"A", stripTiles_[galleryIdx_] < 0 ? "Play trailer" : "View"}, {"B", "Back"}});
    } else if (focusRow_ == 2) {
        ui::HintBar(renderer, {{"DPAD", "Scroll"}, {"B", "Back"}});
    } else {
        const int id = actionIds_.empty() ? 0 : actionIds_[actionIdx_];
        const std::string action = id == 6 ? "Sources" : id == 29 ? "Trailer" : id == 3 ? "Remove game" : id == 36 ? "Download by torrent" :
                                   id == 37 ? "Store page" : details.isStore ? primaryLabel :
                                   id == 9 ? (qs == State::Paused ? "Resume" : "Pause") : id == 10 ? "Cancel download" :
                                   downloading || qs == State::Queued ? "View downloads" : qs == State::Done ? "Details" : primaryLabel;
        std::vector<Hint> hints{{"DPAD", "Move"}};
        if (!removingGame) hints.push_back({"A", action});   // nothing to press until the removal is done
        if (!TouchMode() && !shotIndexes().empty()) hints.push_back({"X", "Screenshots"});
        hints.push_back({"B", "Back"});
        ui::HintBar(renderer, hints);
    }

    if (pickerOpen_ && !showDownloadPopup) renderPicker(renderer);
    if (viewerOpen_ && !showDownloadPopup) renderViewer(renderer);
    if (achListOpen_ && !showDownloadPopup && !viewerOpen_ && !pickerOpen_) renderAchievementList(renderer);
    if (achSheet_ >= 0 && !showDownloadPopup && !viewerOpen_ && !pickerOpen_) renderAchievementSheet(renderer);
    if (showDownloadPopup) {
        renderPopup(renderer);
    } else if (confirmRemove_ && installed) {
        renderRemoveConfirm(renderer, *queued);
    } else {
        confirmRemove_ = false;
    }
}

// ---- Overlays --------------------------------------------------------------------------------------

// A download's result or an error: a dialog; A, B or a tap anywhere closes it.
void GameDetailsScreen::renderPopup(SDL_Renderer* renderer) {
    std::string lower = downloadPopupMessage;
    for (auto& ch : lower) ch = (char)std::tolower((unsigned char)ch);
    const bool isError = lower.find("fail") != std::string::npos || lower.find("error") != std::string::npos ||
                         lower.find("no download") != std::string::npos || lower.find("cancel") != std::string::npos ||
                         lower.find("couldn't") != std::string::npos;
    const std::string title = !downloadPopupTitle.empty() ? downloadPopupTitle : isError ? "Something went wrong" : "Download";
    ui::Dialog(renderer, title, {downloadPopupMessage}, {"OK"}, 0, 2);
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 2);   // tap anywhere closes it (the OK button too)
    ui::HintBar(renderer, {{"A", "OK"}});
}

// "Remove <game>?" with the files that would be deleted; Remove (4) / Keep (5).
void GameDetailsScreen::renderRemoveConfirm(SDL_Renderer* renderer, const Downloads::Entry& entry) {
    std::vector<std::string> lines;
    std::string folder = entry.installedFiles.empty() ? "" : entry.installedFiles.front();
    folder = folder.substr(0, folder.find_last_of('/') == std::string::npos ? 0 : folder.find_last_of('/'));
    if (const size_t cut = folder.find_last_of('/'); cut != std::string::npos) folder = folder.substr(cut + 1);
    lines.push_back(folder.empty() ? "These files will be deleted:" : "These files will be deleted from " + folder + ":");
    for (const auto& f : entry.installedFiles) {
        if (lines.size() == 5) { lines.push_back("and " + std::to_string(entry.installedFiles.size() - 4) + " more"); break; }
        const size_t slash = f.find_last_of('/');
        lines.push_back(slash == std::string::npos ? f : f.substr(slash + 1));
    }
    ui::Dialog(renderer, "Remove " + entry.title + "?", lines, {"Remove", "Keep"}, 0, 4, ui::ButtonKind::Danger);
    ui::HintBar(renderer, {{"A", "Remove"}, {"B", "Keep"}});
}

// Sources: every site with this game, best first; pick one to download from.
void GameDetailsScreen::renderPicker(SDL_Renderer* renderer) {
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    DrawScrim(renderer);
    Touch::Block();
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 7);   // outside closes
    const int n = (int)ranked_.size();
    const bool compact = L.cls == ui::SizeClass::Compact;
    const int p = compact ? ui::space::s5 : ui::space::s6;
    const int rowGap = ui::space::s2, rowH = kit.rowH, step = rowH + rowGap;
    TTF_Font* tf = ui::Font(ui::Style::Heading);
    TTF_Font* sf = ui::Font(ui::Style::Caption);
    const int w = std::min(SCREEN_W - 2 * L.marginX, L.cls == ui::SizeClass::TV ? 860 : 720);
    const int headH = TextHeight(tf) + ui::space::s1 + TextHeight(sf) + ui::space::s4;
    const int room = SCREEN_H - L.footerH - ui::kOverlayPillBottom - 2 * p - headH - ui::space::s4;
    const int shown = std::max(1, std::min(n, std::max(2, (room + rowGap) / step)));
    const int listH = shown * step - rowGap;
    const int h = p + headH + listH + p;
    const int x = (SCREEN_W - w) / 2;
    const int y = std::max(ui::kOverlayPillBottom + ui::space::s2, (SCREEN_H - L.footerH - h) / 2);
    DrawPanel(renderer, SDL_Rect{x, y, w, h}, ui::radius::xl);
    Touch::AddItem(SDL_Rect{x, y, w, h}, 8);   // the panel itself: nothing
    const bool uploads = Sources::OneSite(ranked_);   // one site's uploads (1337x): name, size, seeders
    DrawText(renderer, tf, uploads ? "Uploads" : "Sources", x + p, y + p, t.textPrimary);
    DrawText(renderer, sf, Ellipsize(sf, uploads ? "Other uploads of this game on " + ranked_[0].source.site + ", most seeded first"
                                                 : "Best first: your region, sites that work, then your download speed", w - 2 * p),
             x + p, y + p + TextHeight(tf) + ui::space::s1, loColor());
    // The list scrolls by pixels: a finger drags it (scrollBy), the D-pad keeps its row in view.
    const int maxScroll = std::max(0, n * step - rowGap - listH);
    if (pickerFollowFocus_) {
        pickerFollowFocus_ = false;
        const float top = (float)pickerFocus_ * step, bottom = top + rowH;
        if (top < pickerScrollPx_) pickerScrollPx_ = top;
        if (bottom > pickerScrollPx_ + listH) pickerScrollPx_ = bottom - listH;
    }
    pickerScrollPx_ = std::max(0.0f, std::min(pickerScrollPx_, (float)maxScroll));
    const int listX = x + p - ui::space::s3, listW = w - 2 * (p - ui::space::s3);
    const SDL_Rect listArea{listX, y + p + headH, listW, listH};
    const SDL_Rect clip{listArea.x - 6, listArea.y - 6, listArea.w + 12, listArea.h + 12};   // room for the focus ring
    SDL_RenderSetClipRect(renderer, &clip);
    const int first = (int)pickerScrollPx_ / step;
    const Downloads::SiteStats& stats = Downloads::AppSiteStats();
    for (int i = first; i < n && i <= first + shown; ++i) {
        const Sources::Ranked& r = ranked_[i];
        const SDL_Rect row{listX, listArea.y + i * step - (int)pickerScrollPx_, listW, rowH};
        std::string head = r.source.site, sub = r.source.title;
        if (uploads) {
            std::tie(head, sub) = Sources::UploadRow(r.source.title);
        } else {
            if (!r.region.empty()) sub += " \xC2\xB7 " + r.region;
            sub += " \xC2\xB7 " + (stats.Known(r.source.site) ? speedText(stats.Speed(r.source.site)) + " for you" : std::string("not used yet"));
            if (stats.Failures(r.source.site) > 0) sub += " \xC2\xB7 " + std::to_string(stats.Failures(r.source.site)) + " failed";
        }
        // Tags on the right (Best, In use); the text keeps clear of them.
        std::vector<std::pair<std::string, bool>> tags;   // label, accent
        if (i == 0) tags.push_back({"Best", true});
        if (i == activeSource_) tags.push_back({"In use", false});
        int tagsW = 0;
        for (const auto& tg : tags) tagsW += ui::ChipWidth(tg.first) + ui::space::s2;
        const int inset = ui::ListRowTextInset(rowH);
        const int textW = row.w - 2 * inset - tagsW;
        ui::ListRow(renderer, row, nullptr, Ellipsize(styleFont(ui::Style::Body, Weight::Bold), head, textW),
                    Ellipsize(sf, sub, textW), {}, -1, i == pickerFocus_, -1);
        int cx = row.x + row.w - inset;
        for (auto it = tags.rbegin(); it != tags.rend(); ++it) {
            cx -= ui::ChipWidth(it->first);
            ui::Chip(renderer, cx, row.y + (row.h - kit.chipH) / 2, it->first, it->second);
            cx -= ui::space::s2;
        }
        SDL_Rect hit;
        if (SDL_IntersectRect(&row, &listArea, &hit)) Touch::AddItem(hit, 100 + i);   // only the visible part
    }
    SDL_RenderSetClipRect(renderer, nullptr);
    if (n > shown)
        DrawScrollbar(renderer, x + w - ui::space::s3, listArea.y, listH, (float)shown / n, pickerScrollPx_ / std::max(1, maxScroll));
    ui::HintBar(renderer, {{"DPAD", "Choose"}, {"A", "Use this source"}, {"B", "Close"}});
}

// A screenshot, big: Left / Right switch, B closes.
void GameDetailsScreen::renderViewer(SDL_Renderer* renderer) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_Rect all{0, 0, SCREEN_W, SCREEN_H};
    SDL_RenderFillRect(renderer, &all);
    Touch::Block();
    const auto shots = shotIndexes();
    const bool art = viewerIndex_ == kViewerArt;
    if (!viewerTexture(viewerIndex_) || (!art && shots.empty())) { viewerOpen_ = false; return; }
    const bool several = !art && shots.size() > 1;
    // Settle after a drag / an arrow: the picture eases back to the middle.
    if (!viewerDragging_) {
        viewerSlidePx_ *= 0.78f;
        if (std::fabs(viewerSlidePx_) < 1.0f) viewerSlidePx_ = 0.0f;
    }
    // The whole screen, keeping the picture's shape; its neighbor slides in beside it.
    auto draw = [&](int shot, int offset) {
        SDL_Texture* tex = viewerTexture(shot);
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

    // Caption: a pill at the top, under the downloads pill's line.
    const int pos = (int)(std::find(shots.begin(), shots.end(), viewerIndex_) - shots.begin()) + 1;
    const std::string caption = art ? std::string("Artwork") : shotCaptions_[viewerIndex_] +
                                (several ? " \xC2\xB7 " + std::to_string(pos) + " / " + std::to_string(shots.size()) : "");
    const int pw = ui::PillWidth(caption);
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 32);   // tap the picture: close
    ui::Pill(renderer, (SCREEN_W - pw) / 2, ui::kOverlayPillBottom + ui::space::s2, caption);
    // Closing: B, a tap on the picture, or the back button (Portrait, touch mode).
    const ui::LayoutInfo& L = ui::Layout();
    const int bh = ui::Kit().buttonH;
    const int closeY = ui::kOverlayPillBottom + ui::space::s2 + (ui::Kit().pillH - bh) / 2;
    if (L.cls == ui::SizeClass::Portrait || TouchMode())
        ui::Button(renderer, L.marginX, closeY, ui::ButtonKind::Icon, Icon::Close, "", false, 32);
    // The side strips (arrows) run from under the top row (caption, Close) down to the footer.
    const int stripTop = std::max(closeY + bh, ui::kOverlayPillBottom + ui::space::s2 + ui::Kit().pillH) + ui::space::s2;
    const int stripH = std::max(0, SCREEN_H - L.footerH - stripTop);
    if (several) {
        // Arrows at the sides (the whole side strip is the tap target).
        const int cy = SCREEN_H / 2 - bh / 2, edge = ui::space::s5;
        for (int dir : {-1, 1}) {
            const int id = dir < 0 ? 30 : 31;
            Touch::AddItem(dir < 0 ? SDL_Rect{0, stripTop, SCREEN_W / 5, stripH}
                                   : SDL_Rect{SCREEN_W - SCREEN_W / 5, stripTop, SCREEN_W / 5, stripH}, id);
            ui::Button(renderer, dir < 0 ? edge : SCREEN_W - edge - bh, cy, ui::ButtonKind::Icon,
                       dir < 0 ? Icon::ChevronLeft : Icon::ChevronRight, "", false, id);
        }
        ui::HintBar(renderer, {{"DPAD", "Previous / next"}, {"B", "Close"}});
    } else {
        ui::HintBar(renderer, {{"B", "Close"}});
    }
}
