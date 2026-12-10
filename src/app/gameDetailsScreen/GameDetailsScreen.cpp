#include <cmath>
#include "../../art/CoverShape.h"
#include "../../utils/include/Touch.h"
#include "include/GameDetailsScreen.h"
#include "../../utils/include/ImageLoader.h"
#include "../../scraper/engine/Url.h"
#include <algorithm>
#include "../../utils/include/Theme.h"
#include "../../platform/Platform.h"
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
    if (placeholder_) SDL_DestroyTexture(placeholder_);
    for (auto* t : shots_) if (t) SDL_DestroyTexture(t);
    if (cancelSound) {
        Mix_FreeChunk(cancelSound);
        cancelSound = nullptr;
    }
    if (mixerInitialized) {
        Mix_CloseAudio();
        mixerInitialized = false;
    }
}

void DrawAnimatedLBorder(SDL_Renderer* renderer, const SDL_Rect& rect, float progress, SDL_Color color, int thickness = 4, int lLen = 24) {
    // progress: 0.0 = L corners, 1.0 = full border
    int x0 = rect.x, y0 = rect.y, x1 = rect.x + rect.w, y1 = rect.y + rect.h;
    int t = thickness;
    // Animate lengths
    int hLen = int(lLen + (rect.w - lLen) * progress); // horizontal
    int vLen = int(lLen + (rect.h - lLen) * progress); // vertical
    // Lower left
    SDL_Rect vertLL = {x0, y1 - vLen, t, vLen};
    SDL_Rect horzLL = {x0, y1 - t, hLen, t};
    // Upper right
    SDL_Rect vertUR = {x1 - t, y0, t, vLen};
    SDL_Rect horzUR = {x1 - hLen, y0, hLen, t};
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &vertLL);
    SDL_RenderFillRect(renderer, &horzLL);
    SDL_RenderFillRect(renderer, &vertUR);
    SDL_RenderFillRect(renderer, &horzUR);
    // If progress == 1, draw full border
    if (progress > 0.99f) {
        SDL_Rect top = {x0, y0, rect.w, t};
        SDL_Rect bot = {x0, y1 - t, rect.w, t};
        SDL_Rect left = {x0, y0, t, rect.h};
        SDL_Rect right = {x1 - t, y0, t, rect.h};
        SDL_RenderFillRect(renderer, &top);
        SDL_RenderFillRect(renderer, &bot);
        SDL_RenderFillRect(renderer, &left);
        SDL_RenderFillRect(renderer, &right);
    }
}

// Helper for restoring music volume after cancel sound
static void RestoreMusicVolume() {
    Mix_VolumeMusic(MIX_MAX_VOLUME);
}

// Helper: modal showing a download result or error message.
static void RenderDownloadPopup(SDL_Renderer* renderer, const std::string& message) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    DrawScrim(renderer);
    const int w = PanelWidth(760);
    const int x = (SCREEN_W - w) / 2;
    // Message dialog
    std::string lower = message;
    for (auto& ch : lower) ch = (char)std::tolower((unsigned char)ch);
    bool isError = lower.find("fail") != std::string::npos || lower.find("error") != std::string::npos ||
                   lower.find("no download") != std::string::npos || lower.find("cancel") != std::string::npos;
    TTF_Font* bodyFont = GetFont(18);
    std::vector<std::string> lines = WrapText(bodyFont, message, w - 64);
    if (lines.size() > 6) lines.resize(6);
    int h = 150 + (int)lines.size() * 26;
    int y = (SCREEN_H - h) / 2 - 10;
    DrawPanel(renderer, SDL_Rect{x, y, w, h}, 24);
    SDL_Color tone = isError ? SDL_Color{239, 93, 93, 255} : t.accentPrimary;
    FillCircle(renderer, x + 50, y + 50, 18, WithAlpha(tone, 50));
    FillCircle(renderer, x + 50, y + 50, 7, tone);
    DrawText(renderer, GetFont(24, true), isError ? "Something went wrong" : "Download", x + 82, y + 34, t.textPrimary);
    int ty = y + 92;
    for (const auto& l : lines) { DrawText(renderer, bodyFont, l, x + 32, ty, t.textSecondary); ty += 26; }
    DrawHints(renderer, {{"A", "OK"}});
}

void GameDetailsScreen::render(SDL_Renderer* renderer, TTF_Font* font) {
    (void)font;
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    DrawBackground(renderer);
    pollMedia(renderer);
    const std::string consoleLabel = StripTrailingCount(details.consoleName);
    DrawHeader(renderer, details.title.empty() ? "Game" : details.title, consoleLabel);

    const int top = HEADER_H + 12;
    const int bottom = SCREEN_H - FOOTER_H - 8;

    // ---- Left column: cover + action ----------------------------------------------
    // Narrower cover column on narrow screens (4:3, square).
    const int colX = MARGIN_X, colW = std::max(240, std::min(340, SCREEN_W * 27 / 100)), inset = 14;
    using Downloads::State;
    const std::optional<Downloads::Entry> queued = queueEntry();
    const State qs = queued ? queued->state : State::Canceled;
    const bool downloading = qs == State::Downloading || qs == State::Finishing;
    const bool installed = qs == State::Done && queued && !queued->installedFiles.empty();
    const bool sourcesRow = showSourcesRow() && Sources::SwitchAllowed(queued ? std::optional<State>(qs) : std::nullopt, false, false);
    if (!installed && actionFocus_ == 1) actionFocus_ = 0;
    if (!sourcesRow && actionFocus_ == 2) actionFocus_ = 0;
    const int actionH = (downloading ? 112 : installed ? 56 + 10 + 48 : 56) + (sourcesRow ? 46 : 0);
    // The cover has the shape picked in Settings -> Cover Shape (cropped to fill),
    // as big as fits above the action buttons.
    bool hasCover = false;
    if (iconTexture) {
        int tw = 0, th = 0;
        SDL_QueryTexture(iconTexture, nullptr, nullptr, &tw, &th);
        hasCover = tw > 0 && th > 0;
    }
    int coverW = 0, coverH = 0;
    Art::FitCover(Art::CurrentCoverShape(), colW - 2 * inset, std::max(120, bottom - top - 2 * inset - 16 - actionH), coverW, coverH);
    const int coverX = colX + (colW - coverW) / 2;
    SDL_Rect panel{colX, top, colW, inset + coverH + 16 + actionH + inset};
    DrawShadow(renderer, panel, 22, 26, 120, 10);
    FillRoundedRect(renderer, panel, 22, t.cardBackground);
    StrokeRoundedRect(renderer, panel, 22, 1, WithAlpha(t.textPrimary, 18));

    SDL_Rect cover{coverX, top + inset, coverW, coverH};
    if (hasCover) {
        int tw = 0, th = 0;
        SDL_QueryTexture(iconTexture, nullptr, nullptr, &tw, &th);
        SDL_Rect src{0, 0, tw, th};
        float boxAspect = (float)cover.w / cover.h, texAspect = (float)tw / th;
        if (texAspect > boxAspect) { int cw = (int)(th * boxAspect); src.x = (tw - cw) / 2; src.w = cw; }
        else { int ch = (int)(tw / boxAspect); src.y = (th - ch) / 2; src.h = ch; }
        SDL_SetTextureAlphaMod(iconTexture, 255);
        SDL_RenderCopy(renderer, iconTexture, &src, &cover);
    } else {
        FillRoundedRect(renderer, cover, 14, Lighten(t.cardBackground, 0.05f));
        if (!placeholderTried_ && !placeholderPath_.empty()) {
            placeholderTried_ = true;
            if (SDL_Surface* surface = ImageLoader::Load(placeholderPath_)) {
                placeholder_ = SDL_CreateTextureFromSurface(renderer, surface);
                SDL_FreeSurface(surface);
                if (placeholder_) SDL_SetTextureBlendMode(placeholder_, SDL_BLENDMODE_BLEND);
            }
        }
        int lw = 0, lh = 0;
        if (placeholder_) SDL_QueryTexture(placeholder_, nullptr, nullptr, &lw, &lh);
        if (lw > 0 && lh > 0) {
            // The site's logo, whole and centred, a little faded: "no cover art".
            float scale = std::min((float)(cover.w * 3 / 4) / lw, (float)(cover.h / 2) / lh);
            SDL_Rect dst{0, 0, (int)(lw * scale), (int)(lh * scale)};
            dst.x = cover.x + (cover.w - dst.w) / 2;
            dst.y = cover.y + (cover.h - dst.h) / 2;
            SDL_SetTextureAlphaMod(placeholder_, 170);
            SDL_RenderCopy(renderer, placeholder_, nullptr, &dst);
        } else {
            RenderTextCentered(renderer, GetFont(16), "No cover art", cover.x + cover.w / 2, cover.y + cover.h / 2, Color(t.textSecondary));
        }
    }
    MaskCorners(renderer, cover, 14, t.cardBackground);

    const int actionY = cover.y + cover.h + 16;
    const SDL_Rect actionArea{colX + inset, actionY, colW - 2 * inset, actionH};
    if (!downloading) {
        const bool idle = !queued || qs == State::Canceled;
        const bool needsCheck = (idle && details.downloadUrl.empty() && !details.verifyUrl.empty()) || qs == State::NeedsCheck;
        bool available = !idle || !details.downloadUrl.empty() || needsCheck;
        SDL_Rect btn{actionArea.x, actionArea.y, actionArea.w, 56};
        const bool showFocus = buttonFocused && actionFocus_ == 0 && !TouchMode();
        SDL_Color tone = qs == State::Failed ? SDL_Color{239, 93, 93, 255} : t.accentPrimary;
        if (showFocus) {
            DrawShadow(renderer, btn, 14, 18, 120, 6);
            FillRoundedRect(renderer, btn, 14, available ? tone : Lighten(t.cardBackground, 0.12f));
            DrawFocusRing(renderer, btn, 14, tone, 3, 3);
        } else {
            FillRoundedRect(renderer, btn, 14, available ? WithAlpha(tone, 40) : Lighten(t.cardBackground, 0.08f));
            StrokeRoundedRect(renderer, btn, 14, 2, available ? WithAlpha(tone, 140) : WithAlpha(t.textSecondary, 60));
        }
        SDL_Color fg = !available ? t.textSecondary : (showFocus ? t.backgroundDark : t.textPrimary);
        bool checking;
        {
            std::lock_guard<std::mutex> lock(refetch_->mutex);
            checking = refetch_->busy;
        }
        const char* label = !available ? "Unavailable" : checking ? "Loading..." : browserOpen_ ? "Checking..." :
                            needsCheck ? "Pass check & download" :
                            qs == State::Queued ? "Queued" :
                            qs == State::Paused ? "Paused \xE2\x80\x94 Resume" :
                            qs == State::Failed ? "Failed \xE2\x80\x94 Retry" :
                            qs == State::Done ? "Installed \xE2\x9C\x93" : "Download";
        RenderTextCenteredInBox(renderer, GetFont(19, true), label, btn, Color(fg));
        Touch::AddItem(btn, 0);
        if (sourcesRow) {
            // "From Hexrom · fastest for you        3 sources ›": opens the Sources picker.
            SDL_Rect row{actionArea.x, btn.y + btn.h + 10, actionArea.w, 36};
            const bool on = buttonFocused && actionFocus_ == 2 && !TouchMode();
            FillRoundedRect(renderer, row, 10, on ? WithAlpha(t.accentPrimary, 60) : WithAlpha(t.textPrimary, 10));
            if (on) DrawFocusRing(renderer, row, 10, t.accentPrimary, 2, 2);
            bool picking;
            {
                std::lock_guard<std::mutex> lock(best_->mutex);
                picking = best_->pickBusy;
            }
            TTF_Font* sf = GetFont(14, true);
            const std::string right = std::to_string(ranked_.size()) + " sources \xE2\x80\xBA";
            const int rwid = TextWidth(sf, right);
            DrawText(renderer, sf, right, row.x + row.w - 12 - rwid, row.y + 9, t.accentPrimary);
            const std::string left = picking ? "Loading\xE2\x80\xA6" :
                "From " + ranked_[activeSource_].source.site + (fromReason_.empty() ? "" : " \xC2\xB7 " + fromReason_);
            DrawText(renderer, GetFont(14), Ellipsize(GetFont(14), left, row.w - 36 - rwid), row.x + 12, row.y + 9, t.textSecondary);
            Touch::AddItem(row, 6);
        }
        if (installed) {
            // Remove game: deletes what this download put into the ROM folder (asks first).
            SDL_Rect rm{actionArea.x, btn.y + btn.h + 10, actionArea.w, 48};
            const SDL_Color red{239, 93, 93, 255};
            const bool on = buttonFocused && actionFocus_ == 1 && !TouchMode();
            FillRoundedRect(renderer, rm, 12, on ? red : WithAlpha(red, 30));
            if (on) DrawFocusRing(renderer, rm, 12, red, 3, 3);
            else StrokeRoundedRect(renderer, rm, 12, 2, WithAlpha(red, 140));
            RenderTextCenteredInBox(renderer, GetFont(17, true), "Remove game", rm, Color(on ? SDL_Color{255, 255, 255, 255} : red));
            Touch::AddItem(rm, 3);
        }
    } else {
        // Downloading: progress and what's happening; the button opens Downloads.
        const Downloads::Entry& q = *queued;
        float progress = q.bytesTotal > 0 ? std::min(1.0f, float(q.bytesDone) / float(q.bytesTotal)) : -1.0f;
        if (qs == State::Finishing) progress = -1.0f;
        std::string pct = progress >= 0.0f ? std::to_string((int)(progress * 100)) + "%" : "";
        TTF_Font* lf = GetFont(17, true);
        DrawText(renderer, lf, qs == State::Finishing ? "Finishing\xE2\x80\xA6" : "Downloading\xE2\x80\xA6", actionArea.x, actionArea.y, t.textPrimary);
        if (!pct.empty()) {
            int pw = TextWidth(lf, pct);
            DrawText(renderer, lf, pct, actionArea.x + actionArea.w - pw, actionArea.y, t.accentPrimary);
        }
        SDL_Rect bar{actionArea.x, actionArea.y + 30, actionArea.w, 10};
        DrawProgressBar(renderer, bar, progress);
        TTF_Font* sf = GetFont(14);
        DrawText(renderer, sf, Ellipsize(sf, qs == State::Finishing ? q.status : Downloads::ProgressLine(q), actionArea.w),
                 actionArea.x, bar.y + 18, t.textSecondary);
        SDL_Rect open{actionArea.x, actionArea.y + actionArea.h - 36, actionArea.w, 36};
        const bool showFocus = buttonFocused && !TouchMode();
        FillRoundedRect(renderer, open, 12, showFocus ? t.accentPrimary : WithAlpha(t.accentPrimary, 36));
        if (showFocus) DrawFocusRing(renderer, open, 12, t.accentPrimary, 3, 3);
        RenderTextCenteredInBox(renderer, GetFont(16, true), "View downloads", open,
                                Color(showFocus ? t.backgroundDark : t.textPrimary));
        Touch::AddItem(actionArea, 0);
    }

    // ---- Right column: facts + about ------------------------------------------------
    const int rx = colX + colW + 36;
    const int rw = SCREEN_W - MARGIN_X - rx;
    int y = top;
    std::vector<std::pair<std::string, std::string>> facts;
    auto add = [&facts](const char* label, const std::string& v) { if (!v.empty()) facts.push_back({label, v}); };
    add("CONSOLE", consoleLabel);
    add("REGION", details.language);
    add("SIZE", details.fileSize);
    add("RELEASED", details.releaseDate);
    add("DOWNLOADS", details.downloads);
    add("GENRE", details.genre);
    add("PUBLISHER", details.publisher);
    if (!facts.empty()) {
        const int cols = rw >= 600 ? 3 : 2, cellH = 66, gap = 12;
        const int cellW = (rw - (cols - 1) * gap) / cols;
        TTF_Font* lf = GetFont(13, true);
        TTF_Font* vf = GetFont(19, true);
        for (size_t i = 0; i < facts.size(); ++i) {
            SDL_Rect cell{rx + (int)(i % cols) * (cellW + gap), y + (int)(i / cols) * (cellH + gap), cellW, cellH};
            FillRoundedRect(renderer, cell, 14, WithAlpha(t.cardBackground, 200));
            DrawText(renderer, lf, facts[i].first, cell.x + 16, cell.y + 12, t.textSecondary);
            DrawText(renderer, vf, Ellipsize(vf, facts[i].second, cell.w - 32), cell.x + 16, cell.y + 32, t.textPrimary);
        }
        y += (int)((facts.size() + cols - 1) / cols) * (cellH + gap) + 10;
    }

    // Screenshots and trailer: a strip of tiles (tap / X opens the viewer, Y the trailer).
    {
        const std::vector<int> shots = shotIndexes();
        const bool trailer = canPlayTrailer();
        stripTiles_.clear();
        // The controller's focus ring on a strip tile.
        auto focusRing = [&](const SDL_Rect& tile) {
            if (stripFocus_ != (int)stripTiles_.size() - 1 || TouchMode()) return;
            StrokeRoundedRect(renderer, SDL_Rect{tile.x - 4, tile.y - 4, tile.w + 8, tile.h + 8}, 15, 3, t.accentPrimary);
        };
        if (!shots.empty() || trailer) {
            const int tileH = std::max(72, std::min(120, (bottom - y) / 3)), tileW = tileH * 4 / 3, gap = 12;
            // As many screenshots as fit beside the trailer tile.
            const int fit = std::max(1, (rw + gap) / (tileW + gap) - (trailer ? 1 : 0));
            int tx = rx, drawn = 0;
            for (int i : shots) {
                if (drawn++ == fit) break;
                SDL_Rect tile{tx, y, tileW, tileH};
                int tw = 0, th = 0;
                SDL_QueryTexture(shots_[i], nullptr, nullptr, &tw, &th);
                FillRoundedRect(renderer, tile, 12, SDL_Color{0, 0, 0, 255});
                if (tw > 0 && th > 0) {
                    float s = std::min((float)tile.w / tw, (float)tile.h / th);
                    SDL_Rect dst{0, 0, (int)(tw * s), (int)(th * s)};
                    dst.x = tile.x + (tile.w - dst.w) / 2;
                    dst.y = tile.y + (tile.h - dst.h) / 2;
                    SDL_RenderCopy(renderer, shots_[i], nullptr, &dst);
                }
                StrokeRoundedRect(renderer, tile, 12, 1, WithAlpha(t.textPrimary, 40));
                stripTiles_.push_back(i);
                focusRing(tile);
                Touch::AddItem(tile, 20 + i);
                tx += tileW + gap;
            }
            if (trailer) {
                SDL_Rect tile{tx, y, tileW, tileH};
                FillRoundedRect(renderer, tile, 12, WithAlpha(t.cardBackground, 230));
                StrokeRoundedRect(renderer, tile, 12, 2, WithAlpha(t.accentPrimary, 150));
                FillCircle(renderer, tile.x + tile.w / 2, tile.y + tile.h / 2 - 10, 20, WithAlpha(t.accentPrimary, 220));
                // ▶ inside the circle
                const int cx = tile.x + tile.w / 2 + 3, cy = tile.y + tile.h / 2 - 10;
                SDL_SetRenderDrawColor(renderer, t.backgroundDark.r, t.backgroundDark.g, t.backgroundDark.b, 255);
                for (int dx = -7; dx <= 8; ++dx) {
                    const int half = (8 - dx) * 9 / 15;
                    SDL_RenderDrawLine(renderer, cx + dx, cy - half, cx + dx, cy + half);
                }
                RenderTextCenteredInBox(renderer, GetFont(14, true), "Trailer", SDL_Rect{tile.x, tile.y + tile.h - 34, tile.w, 26}, Color(t.textPrimary));
                stripTiles_.push_back(-1);
                focusRing(tile);
                Touch::AddItem(tile, 29);
            }
            y += tileH + 18;
        }
        if (stripFocus_ >= (int)stripTiles_.size()) stripFocus_ = stripTiles_.empty() ? -1 : (int)stripTiles_.size() - 1;
    }

    bool aboutHasText = std::any_of(details.about.begin(), details.about.end(), [](unsigned char c) { return !std::isspace(c); });
    TTF_Font* bodyFont = GetFont(18);
    const int lineH = 27;
    SDL_Rect aboutBox{rx, y, rw, bottom - y};
    if (aboutHasText && aboutBox.h > 80) {
        DrawText(renderer, GetFont(20, true), "About", rx, y, t.textPrimary);
        aboutBox.y += 36; aboutBox.h -= 36;
        const int padX = 20, padY = 14;
        int textW = aboutBox.w - 2 * padX - 14;
        if (aboutWrapWidth != textW) {
            aboutWrapped = WrapText(bodyFont, details.about, textW);
            while (!aboutWrapped.empty() && aboutWrapped.back().empty()) aboutWrapped.erase(aboutWrapped.end() - 1);
            while (!aboutWrapped.empty() && aboutWrapped.front().empty()) aboutWrapped.erase(aboutWrapped.begin());
            aboutWrapWidth = textW;
        }
        aboutBox.h = std::min(aboutBox.h, (int)aboutWrapped.size() * lineH + 2 * padY);  // shrink to fit short text
        FillRoundedRect(renderer, aboutBox, 16, WithAlpha(t.cardBackground, 160));
        const int viewH = aboutBox.h - 2 * padY;
        int maxVisible = std::max(1, viewH / lineH);
        aboutMaxVisibleLines = maxVisible;
        aboutTotalLines = (int)aboutWrapped.size();
        // Smooth pixel scrolling (finger, stick) that eases to the D-pad's target.
        aboutMaxScrollPx = (float)std::max(0, aboutTotalLines * lineH - viewH);
        {
            Uint32 now = SDL_GetTicks();
            float dt = aboutLastTick ? std::min(0.1f, (now - aboutLastTick) / 1000.0f) : 0.0f;
            aboutLastTick = now;
            aboutScrollTargetPx = std::max(0.0f, std::min(aboutScrollTargetPx, aboutMaxScrollPx));
            aboutScrollPx += (aboutScrollTargetPx - aboutScrollPx) * (1.0f - std::exp(-dt * 16.0f));
            if (std::fabs(aboutScrollTargetPx - aboutScrollPx) < 0.5f) aboutScrollPx = aboutScrollTargetPx;
        }
        aboutScrollOffset = (int)std::ceil(aboutScrollPx / lineH);
        SDL_Rect textClip{aboutBox.x, aboutBox.y + padY / 2, aboutBox.w, aboutBox.h - padY};
        SDL_RenderSetClipRect(renderer, &textClip);
        const int firstLine = std::max(0, (int)(aboutScrollPx / lineH));
        for (int i = firstLine; i < aboutTotalLines && i <= firstLine + maxVisible + 1; ++i)
            DrawText(renderer, bodyFont, aboutWrapped[i], aboutBox.x + padX, aboutBox.y + padY + i * lineH - (int)aboutScrollPx, Mix(t.textSecondary, t.textPrimary, 0.55f));
        SDL_RenderSetClipRect(renderer, nullptr);
        if (aboutMaxScrollPx > 0.0f)
            DrawScrollbar(renderer, aboutBox.x + aboutBox.w - 16, aboutBox.y + padY, viewH, (float)viewH / (aboutTotalLines * lineH), aboutScrollPx / aboutMaxScrollPx);
    } else {
        aboutMaxVisibleLines = 0;
        aboutTotalLines = 0;
    }

    // ---- Footer (the popup draws its own hints) ---------------------------------------
    if (showDownloadPopup || (confirmRemove_ && installed) || pickerOpen_ || viewerOpen_) {
        // the popup / confirmation / Sources list / screenshot viewer draws its own hints
    } else if (stripFocus_ >= 0 && stripFocus_ < (int)stripTiles_.size()) {
        DrawHints(renderer, {{"DPAD", "Move"}, {"A", stripTiles_[stripFocus_] < 0 ? "Play trailer" : "View"}, {"B", "Back"}});
    } else if (buttonFocused) {
        const char* action = downloading || qs == State::Queued ? "View downloads" : qs == State::Paused ? "Resume" :
                             qs == State::Failed ? "Retry" : actionFocus_ == 1 ? "Remove game" : actionFocus_ == 2 ? "Sources" :
                             qs == State::Done ? "Details" : "Download";
        std::vector<Hint> hints{{"DPAD", "Read about"}, {"A", action}};
        if (!TouchMode()) {   // touch: the picture and trailer tiles are tapped directly
            if (!shotIndexes().empty()) hints.push_back({"X", "Screenshots"});
            if (canPlayTrailer()) hints.push_back({"Y", "Trailer"});
        }
        hints.push_back({"B", "Back"});
        DrawHints(renderer, hints);
    } else {
        std::vector<Hint> hints{{"DPAD", "Scroll, down to Download"}};
        if (!TouchMode()) {   // touch: the picture and trailer tiles are tapped directly
            if (!shotIndexes().empty()) hints.push_back({"X", "Screenshots"});
            if (canPlayTrailer()) hints.push_back({"Y", "Trailer"});
        }
        hints.push_back({"B", "Back"});
        DrawHints(renderer, hints);
    }

    if (!showDownloadPopup && !(confirmRemove_ && installed) && (qs == State::Failed || qs == State::Done || qs == State::NeedsCheck))
        DrawFooterStatus(renderer, queued->status);   // why it failed / where it went
    if (pickerOpen_ && !showDownloadPopup) renderPicker(renderer);
    if (viewerOpen_ && !showDownloadPopup) renderViewer(renderer);
    if (showDownloadPopup) {
        RenderDownloadPopup(renderer, downloadPopupMessage);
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
    actionFocus_ = 0;
    std::optional<Downloads::Entry> queued = queueEntry();
    Downloads::Queue* q = Downloads::App();
    if (!q || !queued) return;
    std::string message;
    q->uninstall(queued->gameUrl, message);
    showDownloadPopup = true;
    downloadPopupMessage = message;
}

void GameDetailsScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == 2) { showDownloadPopup = false; return; }
    if (id == 3) { buttonFocused = true; actionFocus_ = 1; confirmRemove_ = true; return; }
    if (id == 4) { removeInstalledGame(); return; }
    if (id == 5) { confirmRemove_ = false; return; }
    if (id == 6) { buttonFocused = true; actionFocus_ = 2; pickerOpen_ = true; pickerFocus_ = std::max(0, activeSource_); pickerFollowFocus_ = true; return; }
    if (id == 7) { pickerOpen_ = false; return; }
    if (id == 8) return;   // the picker panel (not a row)
    if (id >= 20 && id < 20 + kMaxShots) { openViewer(id - 20); return; }
    if (id == 29) { playTrailer(); return; }
    if (id == 30 || id == 31) { stepViewer(id == 31 ? 1 : -1); return; }   // viewer arrows
    if (id == 32) { viewerOpen_ = false; return; }
    if (id >= 100 && id < 100 + (int)ranked_.size()) { pickerOpen_ = false; pickSource(id - 100); return; }
    buttonFocused = true;
    actionFocus_ = 0;
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    handleInput(ev, menuSystem);
}

void GameDetailsScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    // Result/error message: confirm or back closes it.
    if (showDownloadPopup) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN &&
            (e.cbutton.button == BUTTON_A || e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_X))
            showDownloadPopup = false;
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
    int totalLines = aboutTotalLines;  // measured in render() with the real font
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        // Back/close (now B is back)
        if (e.cbutton.button == BUTTON_B) { // B = back
            menuSystem.popScreen();
            return;
        }
        // The screenshot / trailer strip: Right goes in, Left / Right move along it,
        // Left past the first tile goes back to the Download button, Up / Down leave it.
        const int tiles = (int)stripTiles_.size();
        if (stripFocus_ >= 0 && tiles > 0) {
            const auto b = e.cbutton.button;
            if (b == BUTTON_DPAD_RIGHT) { stripFocus_ = std::min(tiles - 1, stripFocus_ + 1); return; }
            if (b == BUTTON_DPAD_LEFT) {
                if (stripFocus_ > 0) --stripFocus_;
                else { stripFocus_ = -1; buttonFocused = true; actionFocus_ = 0; buttonFocusStart = SDL_GetTicks(); }
                return;
            }
            if (b == BUTTON_DPAD_UP || b == BUTTON_DPAD_DOWN) { stripFocus_ = -1; return; }
            if (b == BUTTON_A) {
                const int tile = stripTiles_[std::min(stripFocus_, tiles - 1)];
                if (tile < 0) playTrailer(); else openViewer(tile);
                return;
            }
        } else if (e.cbutton.button == BUTTON_DPAD_RIGHT && tiles > 0) {
            stripFocus_ = 0;
            buttonFocused = false;
            return;
        }
        if (e.cbutton.button == BUTTON_X) { const auto s = shotIndexes(); if (!s.empty()) openViewer(s.front()); return; }
        if (e.cbutton.button == BUTTON_Y) { playTrailer(); return; }
        // Activate download button (A = select)
        if (buttonFocused && e.cbutton.button == BUTTON_A) {
            if (actionFocus_ == 1) confirmRemove_ = true;
            else if (actionFocus_ == 2) { pickerOpen_ = true; pickerFocus_ = std::max(0, activeSource_); pickerFollowFocus_ = true; }
            else pressAction(menuSystem);
            return;
        }
        // Download / Sources row.
        if (buttonFocused && showSourcesRow() && Sources::SwitchAllowed(queuedState(), false, false)) {
            if (e.cbutton.button == BUTTON_DPAD_DOWN && actionFocus_ == 0) { actionFocus_ = 2; return; }
            if (e.cbutton.button == BUTTON_DPAD_UP && actionFocus_ == 2) { actionFocus_ = 0; return; }
        }
        // Installed: Down/Up move between the Installed button and Remove game.
        {
            auto entry = queueEntry();
            const bool hasRemove = entry && entry->state == Downloads::State::Done && !entry->installedFiles.empty();
            if (buttonFocused && hasRemove) {
                if (e.cbutton.button == BUTTON_DPAD_DOWN && actionFocus_ == 0) { actionFocus_ = 1; return; }
                if (e.cbutton.button == BUTTON_DPAD_UP && actionFocus_ == 1) { actionFocus_ = 0; return; }
            }
        }
        // Down scrolls the About text; at its end it moves on to the Download button.
        // Up leaves the button, then scrolls back up.
        (void)totalLines;
        if (e.cbutton.button == BUTTON_DPAD_DOWN) {
            if (!buttonFocused && aboutScrollTargetPx < aboutMaxScrollPx - 0.5f) {
                aboutScrollTargetPx = std::min(aboutMaxScrollPx, aboutScrollTargetPx + 3 * kAboutLineH);
            } else if (!buttonFocused) {
                buttonFocused = true;
                buttonFocusStart = SDL_GetTicks();
            }
        } else if (e.cbutton.button == BUTTON_DPAD_UP) {
            if (buttonFocused) buttonFocused = false;
            else aboutScrollTargetPx = std::max(0.0f, aboutScrollTargetPx - 3 * kAboutLineH);
        }
    }
}

// Finger drag over the page scrolls the About text with the finger.
bool GameDetailsScreen::scrollBy(int dyPixels) {
    if (viewerOpen_) return true;   // nothing scrolls up / down under the viewer
    if (pickerOpen_) {   // the Sources list (renderPicker clamps it)
        pickerScrollPx_ = std::max(0.0f, pickerScrollPx_ - (float)dyPixels);
        return true;
    }
    if (aboutMaxScrollPx <= 0.0f) return true;   // nothing to scroll (and no D-pad fallback)
    aboutScrollPx = std::max(0.0f, std::min(aboutScrollPx - (float)dyPixels, aboutMaxScrollPx));
    aboutScrollTargetPx = aboutScrollPx;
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
    return refetch_->busy || browserOpen_;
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
            case State::Paused: q->resume(queued->id); return;
            case State::Failed: q->retry(queued->id); return;
            case State::Done:
                showDownloadPopup = true;
                downloadPopupMessage = queued->status;
                return;
            case State::NeedsCheck:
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
    userChose_ = true;   // no switching under a running download
    if (gameUrl_.empty()) gameUrl_ = details.downloadUrl;   // opened without a game page: the file names the entry
    Downloads::Entry entry = Downloads::EntryFor(details, site_, gameUrl_);
    if (!listCoverUrl_.empty()) entry.coverUrl = listCoverUrl_;   // the list already cached this one
    if (q->add(entry) ==
        Downloads::Queue::AddResult::AlreadyThere) {
        showDownloadPopup = true;
        downloadPopupMessage = "Already in your downloads.";
    }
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

// Analog stick: smooth scrolling of the About text.
void GameDetailsScreen::tick() {
    pollCheck();
    if (!bestStarted_) { bestStarted_ = true; startBest(); }
    if (!mediaStarted_) { mediaStarted_ = true; startMedia(); }
    pollBest();
    Uint32 now = SDL_GetTicks();
    float dt = aboutStickTick ? std::min(0.1f, (now - aboutStickTick) / 1000.0f) : 0.0f;
    aboutStickTick = now;
    float amount = StickScrollAmount(FirstController());
    if (amount == 0.0f || aboutMaxScrollPx <= 0.0f) return;
    aboutScrollPx = std::max(0.0f, std::min(aboutScrollPx + amount * 900.0f * dt, aboutMaxScrollPx));   // up to 900 px/s
    aboutScrollTargetPx = aboutScrollPx;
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

void GameDetailsScreen::startMedia() {
    const std::string key = Art::PackKeyFor(details.mappedFolder);
    const std::string title = listTitle_.empty() ? tapped_.title : listTitle_;
    if (key.empty() || title.empty()) return;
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
        std::lock_guard<std::mutex> lock(job->mutex);
        job->media = m;
        for (int i = 0; i < kMaxShots; ++i) {
            job->shots[i] = shots[i];
            job->captions[i] = captions[i];
        }
        job->done = true;
    }).detach();
}

void GameDetailsScreen::pollMedia(SDL_Renderer* renderer) {
    std::lock_guard<std::mutex> lock(media_->mutex);
    if (!media_->done) return;
    media_->done = false;
    mediaInfo_ = media_->media;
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
        const float s = std::min((float)SCREEN_W / std::max(1, tw), (float)SCREEN_H / std::max(1, th));
        SDL_Rect dst{0, 0, (int)(tw * s), (int)(th * s)};
        dst.x = (SCREEN_W - dst.w) / 2 + offset;
        dst.y = (SCREEN_H - dst.h) / 2;
        SDL_RenderCopy(renderer, tex, nullptr, &dst);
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
