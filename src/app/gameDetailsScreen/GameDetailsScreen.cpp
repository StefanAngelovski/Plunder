#include <cmath>
#include "../../utils/include/Touch.h"
#include "include/GameDetailsScreen.h"
#include "../../utils/include/ImageLoader.h"
#include "../../scraper/engine/Url.h"
#include <algorithm>
#include "../../utils/include/Theme.h"
#include "../../platform/Platform.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../scraper/Vimm/include/VimmScraper.h"

GameDetailsScreen::GameDetailsScreen(const GameDetails& details, SDL_Texture* iconTexture)
    : details(details), iconTexture(iconTexture), triedSession_(VimmAccount::Generation()) {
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
    const std::string consoleLabel = StripTrailingCount(details.consoleName);
    DrawHeader(renderer, details.title.empty() ? "Game" : details.title, consoleLabel);

    const int top = HEADER_H + 12;
    const int bottom = SCREEN_H - FOOTER_H - 8;

    // ---- Left column: cover + action ----------------------------------------------
    // Narrower cover column on narrow screens (4:3, square).
    const int colX = MARGIN_X, colW = std::max(240, std::min(340, SCREEN_W * 27 / 100)), inset = 14;
    int coverW = colW - 2 * inset, coverH = 0;
    bool hasCover = false;
    if (iconTexture) {
        int tw = 0, th = 0;
        SDL_QueryTexture(iconTexture, nullptr, nullptr, &tw, &th);
        if (tw > 0 && th > 0) { hasCover = true; coverH = std::min(300, th * coverW / tw); }
    }
    if (!hasCover) coverH = 180;
    const bool downloading = downloadManager.isDownloading();
    const int actionH = downloading ? 132 : 56;
    SDL_Rect panel{colX, top, colW, inset + coverH + 16 + actionH + inset};
    DrawShadow(renderer, panel, 22, 26, 120, 10);
    FillRoundedRect(renderer, panel, 22, t.cardBackground);
    StrokeRoundedRect(renderer, panel, 22, 1, WithAlpha(t.textPrimary, 18));

    SDL_Rect cover{colX + inset, top + inset, coverW, coverH};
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
    const SDL_Rect actionArea{colX + inset, actionY, coverW, actionH};
    if (!downloading) {
        const bool needsCheck = details.downloadUrl.empty() && !details.verifyUrl.empty();
        bool available = !details.downloadUrl.empty() || needsCheck;
        SDL_Rect btn = actionArea;
        const bool showFocus = buttonFocused && !TouchMode();
        if (showFocus) {
            DrawShadow(renderer, btn, 14, 18, 120, 6);
            FillRoundedRect(renderer, btn, 14, available ? t.accentPrimary : Lighten(t.cardBackground, 0.12f));
            DrawFocusRing(renderer, btn, 14, t.accentPrimary, 3, 3);
        } else {
            FillRoundedRect(renderer, btn, 14, available ? WithAlpha(t.accentPrimary, 40) : Lighten(t.cardBackground, 0.08f));
            StrokeRoundedRect(renderer, btn, 14, 2, available ? WithAlpha(t.accentPrimary, 140) : WithAlpha(t.textSecondary, 60));
        }
        SDL_Color fg = !available ? t.textSecondary : (showFocus ? t.backgroundDark : t.textPrimary);
        bool checking;
        {
            std::lock_guard<std::mutex> lock(refetch_->mutex);
            checking = refetch_->busy;
        }
        const char* label = !available ? "Unavailable" : checking ? "Loading..." : browserOpen_ ? "Checking..." :
                            needsCheck ? "Pass check & download" : "Download";
        RenderTextCenteredInBox(renderer, GetFont(19, true), label, btn, Color(fg));
        Touch::AddItem(btn, 0);
    } else {
        std::string progressText = downloadManager.getProgressText();
        bool unzipping = progressText.find("Unzipping") != std::string::npos;
        float progress = -1.0f;
        std::string pct;
        if (downloadManager.getTotalBytes() > 0) {
            progress = std::min(1.0f, float(downloadManager.getCurrentBytes()) / float(downloadManager.getTotalBytes()));
            pct = std::to_string((int)(progress * 100)) + "%";
        }
        if (unzipping) progress = -1.0f;
        TTF_Font* lf = GetFont(17, true);
        DrawText(renderer, lf, unzipping ? "Unzipping…" : "Downloading…", actionArea.x, actionArea.y, t.textPrimary);
        if (!pct.empty() && !unzipping) {
            int pw = TextWidth(lf, pct);
            DrawText(renderer, lf, pct, actionArea.x + actionArea.w - pw, actionArea.y, t.accentPrimary);
        }
        SDL_Rect bar{actionArea.x, actionArea.y + 30, actionArea.w, 10};
        DrawProgressBar(renderer, bar, progress);
        TTF_Font* sf = GetFont(14);
        DrawText(renderer, sf, Ellipsize(sf, progressText, actionArea.w), actionArea.x, bar.y + 18, t.textSecondary);
        SDL_Rect cancel{actionArea.x, actionArea.y + actionArea.h - 44, actionArea.w, 44};
        bool cancelFocused = downloadManager.getButtonFocus() == 1 && !TouchMode();
        SDL_Color red{239, 93, 93, 255};
        FillRoundedRect(renderer, cancel, 12, cancelFocused ? red : WithAlpha(red, 36));
        if (cancelFocused) DrawFocusRing(renderer, cancel, 12, red, 3, 3);
        RenderTextCenteredInBox(renderer, GetFont(17, true), "Cancel", cancel, Color(cancelFocused ? SDL_Color{255, 255, 255, 255} : red));
        Touch::AddItem(cancel, 1);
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
    if (showDownloadPopup) {
        // skip
    } else if (downloading) {
        DrawHints(renderer, {{"DPAD", "Focus"}, {"A", "Confirm"}, {"B", "Back"}});
    } else if (buttonFocused) {
        DrawHints(renderer, {{"DPAD", "Read about"}, {"A", "Download"}, {"B", "Back"}});
    } else {
        DrawHints(renderer, {{"DPAD", "Scroll, down to Download"}, {"B", "Back"}});
    }

    if (showDownloadPopup) {
        RenderDownloadPopup(renderer, downloadPopupMessage);
        Touch::Block();
        Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 2);   // tap anywhere closes it
    }
}

void GameDetailsScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == 2) { showDownloadPopup = false; return; }
    if (id == 1) {
        if (downloadManager.isDownloading()) downloadManager.setButtonFocus(1);
        else return;
    } else {
        buttonFocused = true;
    }
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    handleInput(ev, menuSystem);
}

void GameDetailsScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    // --- Download/cancel button navigation always takes priority when downloading ---
    if (downloadManager.isDownloading()) {
        if (e.type == SDL_KEYDOWN || e.type == SDL_CONTROLLERBUTTONDOWN) {
            // Left/right to move focus
            if ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_LEFT) ||
                (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_DPAD_LEFT)) {
                int focus = downloadManager.getButtonFocus();
                if (focus > 0) downloadManager.setButtonFocus(focus - 1);
                return;
            }
            if ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RIGHT) ||
                (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_DPAD_RIGHT)) {
                int focus = downloadManager.getButtonFocus();
                if (focus < 1) downloadManager.setButtonFocus(focus + 1);
                return;
            }
            // A or B or X on Cancel
            if (downloadManager.getButtonFocus() == 1 &&
                ((e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_x)) ||
                 (e.type == SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button == BUTTON_A || e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_X)))) {
                if (cancelSound) {
                    Mix_PlayChannel(-1, cancelSound, 0);
                }
                downloadManager.cancelDownload();
                return;
            }
        }
        // Block all other input while downloading
        return;
    }
    // Result/error message: confirm or back closes it.
    if (showDownloadPopup) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN &&
            (e.cbutton.button == BUTTON_A || e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_X))
            showDownloadPopup = false;
        return;
    }
    int totalLines = aboutTotalLines;  // measured in render() with the real font
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        // Back/close (now B is back)
        if (e.cbutton.button == BUTTON_B) { // B = back
            menuSystem.popScreen();
        }
        // Activate download button (A = select)
        if (buttonFocused && e.cbutton.button == BUTTON_A) {
            if (downloadManager.isDownloading()) return; // Guard
            if (details.downloadUrl.empty() && !details.verifyUrl.empty()) { downloadNeedsCheck(); return; }
            if (details.downloadUrl.empty()) {
                showDownloadPopup = true;
                downloadPopupMessage = details.downloadNote.empty() ? "No download link available." : details.downloadNote;
                return;
            }
            startDownloadNow();
            return;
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
    if (aboutMaxScrollPx <= 0.0f) return true;   // nothing to scroll (and no D-pad fallback)
    aboutScrollPx = std::max(0.0f, std::min(aboutScrollPx - (float)dyPixels, aboutMaxScrollPx));
    aboutScrollTargetPx = aboutScrollPx;
    return true;
}

// Starts details.downloadUrl (and any further discs) into downloads/, moved to the ROM folder when done.
void GameDetailsScreen::startDownloadNow() {
    const std::string url = details.downloadUrl;
    if (!details.mappedFolder.empty())
        printf("[Download] Will attempt move to mapped folder '%s' after completion.\n", details.mappedFolder.c_str());
    else
        printf("[Download] No mapped folder stored; file will be deleted after download per policy.\n");
    // File name: the site's (Content-Disposition) or the URL's last part.
    std::string filename = details.downloadFileName;
    if (filename.empty()) {
        size_t slash = url.find_last_of('/');
        if (slash != std::string::npos && slash + 1 < url.size()) filename = url.substr(slash + 1);
        size_t q = filename.find('?'); if (q != std::string::npos) filename = filename.substr(0, q);
        // "Super%20Mario%20World%20(USA).sfc" -> "Super Mario World (USA).sfc"
        filename = Url::Decode(filename);
    }
    std::replace(filename.begin(), filename.end(), '/', '_');   // no path separators
    if (filename.empty() || filename == "." || filename == "..") filename = "download.bin";
    mkdir("downloads", 0755);
    downloadManager.startDownload(url, std::string("downloads/") + filename, details);

    // Completion popup
    std::thread([this]() {
        while (downloadManager.isDownloading()) SDL_Delay(500);
        downloadPopupMessage = downloadManager.getProgressText();
        showDownloadPopup = true;
    }).detach();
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
    Uint32 now = SDL_GetTicks();
    float dt = aboutStickTick ? std::min(0.1f, (now - aboutStickTick) / 1000.0f) : 0.0f;
    aboutStickTick = now;
    float amount = StickScrollAmount(FirstController());
    if (amount == 0.0f || aboutMaxScrollPx <= 0.0f) return;
    aboutScrollPx = std::max(0.0f, std::min(aboutScrollPx + amount * 900.0f * dt, aboutMaxScrollPx));   // up to 900 px/s
    aboutScrollTargetPx = aboutScrollPx;
}