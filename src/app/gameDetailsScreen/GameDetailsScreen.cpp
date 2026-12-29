#include <cstdlib>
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
#include "../../stores/EpicStorePage.h"
#include "../../net/Http.h"
#include <json-c/json.h>
#include "../../ui/Effects.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Prefs.h"
#include "../sitesScreen/ConsolesScreen.h"
#include "../menuApp/include/MenuSystem.h"
#include "GamePageLayout.h"
#include "../../stores/StoreLibrary.h"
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
    if (viewerTurned_)   // left the page with a screenshot open: the chosen rotation again
        Platform::SetRotation(ui::RequestedRotation(ui::Prefs::Instance().rotation(), Platform::HasBuiltInGamepad()));
    if (hostCheckOpen_) {   // left the page with the check open: keep a passed result, drop the rest
        std::string cookies, userAgent;
        bool passed = false;
        if (Platform::TakeHostCheckResult(cookies, userAgent, passed) && passed) FuckingFast::SetSession(cookies, userAgent);
    }
    if (placeholder_) SDL_DestroyTexture(placeholder_);
    for (auto* t : shots_) if (t) SDL_DestroyTexture(t);
    for (SDL_Texture* t : {heroTex_, logoTex_, trailerThumb_, ownCover_}) if (t) SDL_DestroyTexture(t);
    for (auto& [path, tex] : badgeTex_) if (tex) SDL_DestroyTexture(tex);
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

void GameDetailsScreen::removeInstalledGame() {
    confirmRemove_ = false;
    actionIdx_ = 0;
    std::optional<Downloads::Entry> queued = queueEntry();
    Downloads::Queue* q = Downloads::App();
    if (!q || !queued || removing()) return;
    removingUrl_ = queued->gameUrl;
    std::weak_ptr<RemoveResult> result = removeResult_;
    q->uninstallAsync(removingUrl_, [result](bool ok, std::string message) {   // on the queue's worker
        auto r = result.lock();
        if (!r) return;   // the page is gone
        std::lock_guard<std::mutex> l(r->m);
        r->ready = true;
        r->ok = ok;
        r->message = std::move(message);
    });
}

// From Remove until its result is shown (pollRemove clears removingUrl_). Also true when the
// queue is removing this game for another screen (the Library).
bool GameDetailsScreen::removing() const {
    if (!removingUrl_.empty()) return true;
    Downloads::Queue* q = Downloads::App();
    if (!q || gameUrl_.empty()) return false;
    if (q->removing(gameUrl_)) return true;
    for (const auto& r : ranked_) if (q->removing(r.source.url)) return true;
    return false;
}

// The removal finished: say how it went.
void GameDetailsScreen::pollRemove() {
    if (removingUrl_.empty()) return;
    std::lock_guard<std::mutex> l(removeResult_->m);
    if (!removeResult_->ready) return;
    removeResult_->ready = false;
    removingUrl_.clear();
    showDownloadPopup = true;
    downloadPopupMessage = removeResult_->message;
    downloadPopupTitle = removeResult_->ok ? "Removed" : "Couldn't remove";
}

void GameDetailsScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == 2) { showDownloadPopup = false; downloadPopupTitle.clear(); return; }
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id == 4) { removeInstalledGame(); return; }
    if (id == 5) { confirmRemove_ = false; return; }
    if (id == 7) { pickerOpen_ = false; return; }
    if (id == 8) return;   // the picker panel (not a row)
    if (id >= 20 && id < 20 + kMaxShots) { openViewer(id - 20); return; }
    if (id == 30 || id == 31) { stepViewer(id == 31 ? 1 : -1); return; }   // viewer arrows
    if (id == 32) { viewerOpen_ = false; return; }
    if (id == kTapArt) { openViewer(kViewerArt); return; }
    if (id == kTapAchClose) { achSheet_ = -1; return; }
    if (id == kTapAchPanel) return;
    if (id == kTapAchOpen) { openAchievementPage(); return; }
    if (id == kTapAchAll) { openAchievementList(0); return; }
    if (id == kTapAchListClose) { achListOpen_ = false; return; }
    if (id >= kTapAchList && id < kTapAchList + (int)retroRes_.set.achievements.size()) {
        achListIdx_ = id - kTapAchList;
        achSheet_ = achListIdx_;
        return;
    }
    if (id >= kTapAch && id < kTapAch + achCount_) { achIdx_ = id - kTapAch; achSheet_ = achIdx_; return; }
    if (id >= 100 && id < 100 + (int)ranked_.size()) { pickerOpen_ = false; pickSource(id - 100); return; }
    activate(id, menuSystem);   // 0 Download, 3 Remove, 6 Sources, 9 Pause, 10 Cancel, 29 Trailer, 35 Console
}

// An action button: 0 the Download / status button, 3 Remove game, 6 Sources, 9 Pause,
// 10 Cancel the download, 29 Trailer, 35 the console it's saved for, 36 Download by torrent.
void GameDetailsScreen::activate(int id, MenuSystem& menuSystem) {
    if (removing()) return;   // the buttons wait for the removal to finish
    if (details.isStore && (id == 0 || id == 37)) { runStoreAction(id == 37); return; }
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
        case 35: openConsolePicker(menuSystem); break;
        case 36: startTorrentDownload(); break;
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

// A store game's button: Play / Install through its launcher, or the store page (`storePage`, or
// when that's all there is). The label says "Starting…" for a few seconds; a failure pops up.
void GameDetailsScreen::runStoreAction(bool storePage) {
    const Stores::StoreGame& g = details.store;
    std::string uri, status;
    if (!storePage && g.installed && !g.playUri.empty()) { uri = g.playUri; status = "Starting" + std::string("\xE2\x80\xA6"); }
    else if (!storePage && g.owned && !g.installUri.empty()) { uri = g.installUri; status = "Opening " + (g.via.empty() ? Stores::StoreName(g.store) : g.via) + "\xE2\x80\xA6"; }
    else { uri = g.storeUri; status = "Opening" + std::string("\xE2\x80\xA6"); }
    if (uri.empty()) return;
    std::string error;
    if (!Stores::Launch(uri, error)) {
        downloadPopupTitle = "Couldn't open " + g.title;
        downloadPopupMessage = error;
        showDownloadPopup = true;
        return;
    }
    storeStatus_ = status;
    storeStatusAt_ = SDL_GetTicks();
}

// Moves the controller to a row of the page and scrolls it into view.
void GameDetailsScreen::focusRow(int row) {
    focusRow_ = row;
    if (row == 0) pageScrollTarget_ = 0.0f;
    else if (row == 1) galleryFollow_ = true;   // render scrolls the Media row into view (galleryScrollTarget)
    else if (row == 3) {}   // renderAchievements scrolls the focused badge into view
    else pageScrollTarget_ = std::max(pageScrollTarget_, (float)std::max(0, aboutTop_ - ui::Layout().headerH));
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
    if (achievementInput(e)) return;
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
        else if (b == BUTTON_DPAD_DOWN) focusRow(nTiles ? 1 : achCount_ ? 3 : 2);
    } else if (focusRow_ == 1) {
        if (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) { galleryFree_ = false; galleryVel_ = 0.0f; }
        if (b == BUTTON_DPAD_LEFT) galleryIdx_ = std::max(0, galleryIdx_ - 1);
        else if (b == BUTTON_DPAD_RIGHT) galleryIdx_ = std::min(std::max(0, nTiles - 1), galleryIdx_ + 1);
        else if (b == BUTTON_A && nTiles) {
            const int tile = stripTiles_[std::min(galleryIdx_, nTiles - 1)];
            if (tile < 0) playTrailer(); else openViewer(tile);
        }
        else if (b == BUTTON_DPAD_UP) focusRow(0);
        else if (b == BUTTON_DPAD_DOWN) focusRow(achCount_ ? 3 : 2);
    } else {
        // Reading: Down / Up scroll the page; back at the top, Up returns to the gallery or the buttons.
        // With achievements, Up gets back to their View all button once it would show.
        const float achAnchor = achCount_ ? (float)(achButtonY_ - ui::Layout().headerH) : 0.0f;
        const float anchor = achCount_ ? std::max(0.0f, achAnchor) : nTiles ? galleryScrollTarget() : 0.0f;
        if (b == BUTTON_DPAD_DOWN) pageScrollTarget_ = std::min(pageMaxScroll_, pageScrollTarget_ + 220.0f);
        else if (b == BUTTON_DPAD_UP) {
            if (pageScrollTarget_ - 220.0f <= anchor) {
                if (achCount_) { achIdx_ = achCount_; focusRow(3); }
                else focusRow(nTiles ? 1 : 0);
            } else pageScrollTarget_ -= 220.0f;
        }
    }
}

// A finger drag scrolls the page with the finger.
bool GameDetailsScreen::scrollBy(int dyPixels) {
    if (viewerOpen_) return true;   // nothing scrolls up / down under the viewer
    if (achSheet_ >= 0) return true;   // nor under an achievement's sheet
    if (achListOpen_) {   // View all's list (renderAchievementList clamps it)
        achListScroll_ = std::max(0.0f, achListScroll_ - (float)dyPixels);
        return true;
    }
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
    // On opening the page (and its other sites) and every few seconds while it is open: files deleted
    // outside Plunder (Explorer, a file manager) no longer count as installed, so it offers Download again.
    const std::string checkKey = gameUrl_ + '\n' + std::to_string(ranked_.size());
    const Uint32 now = SDL_GetTicks();
    if (checkedFilesFor_ != checkKey || now - checkedFilesAt_ >= 3000) {
        checkedFilesFor_ = checkKey;
        checkedFilesAt_ = now;
        q->forgetDeleted(gameUrl_);
        for (const auto& r : ranked_)
            if (r.source.url != gameUrl_) q->forgetDeleted(r.source.url);
    }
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
                if (!queued->torrent && !details.hostCheckUrl.empty() && !FuckingFast::HasSession()) { passHostCheck(); return; }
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
    if (needsConsole()) { openConsolePicker(menuSystem); return; }   // no folder to save it in yet
    if (details.downloadUrl.empty() && !details.verifyUrl.empty()) { downloadNeedsCheck(); return; }
    if (details.downloadUrl.empty() && torrentOnly()) { startDownloadNow(true); return; }   // FitGirl without FuckingFast
    if (details.downloadUrl.empty()) {
        showDownloadPopup = true;
        downloadPopupMessage = details.downloadNote.empty() ? "No download link available." : details.downloadNote;
        return;
    }
    if (!details.hostCheckUrl.empty() && !FuckingFast::HasSession()) { passHostCheck(); return; }
    startDownloadNow();
}

bool GameDetailsScreen::torrentOnly() const {
    return details.downloadUrl.empty() && details.verifyUrl.empty() && !details.torrentUrl.empty() && Downloads::TorrentsAvailable();
}

bool GameDetailsScreen::needsConsole() const {
    return GamePage::NeedsConsole(details.downloadUrl, details.verifyUrl, details.mappedFolder);
}

void GameDetailsScreen::openConsolePicker(MenuSystem& menuSystem) {
    auto usable = [](const std::string& id) { return !Platform::RomFolder(id).empty() || !Platform::CustomRomDir(id).empty(); };
    std::vector<ListItem> items;
    for (const ConsoleInfo& c : GamePage::ConsoleChoices(AllConsoles(), details.mappedFolder, usable)) {
        ListItem it;
        it.label = c.name;
        it.consoleKey = c.id;
        items.push_back(std::move(it));
    }
    MenuSystem* ms = &menuSystem;
    auto picker = std::make_shared<ConsolesScreen>("Save to", std::move(items), "", [this, ms](const ListItem& item) {
        details.mappedFolder = chosenFolder_ = item.consoleKey;
        details.consoleName = chosenName_ = item.label;
        SDL_Log("[game] console chosen: %s (%s)", item.label.c_str(), item.consoleKey.c_str());
        ms->popScreen();   // last: it closes the picker, and this function with it
    });
    picker->setTitle("Pick the console");
    menuSystem.pushScreen(picker);
}

// Queues details.downloadUrl (and any further discs), or with asTorrent the same file from
// details.torrentUrl; the queue moves it into the ROM folder.
void GameDetailsScreen::startDownloadNow(bool asTorrent) {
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
    if (asTorrent && !details.torrentUrl.empty()) {
        entry.torrent = true;
        entry.torrentSource = details.torrentUrl;
        entry.torrentWanted.clear();
        if (!details.torrentFile.empty()) entry.torrentWanted = {details.torrentFile};   // else every file
        entry.torrentSkip = details.torrentSkip;
        entry.parts.clear();
    }
    const Downloads::Queue::AddResult added = q->add(entry);
    if (added == Downloads::Queue::AddResult::AlreadyThere) {
        showDownloadPopup = true;
        downloadPopupMessage = "Already in your downloads.";
        return;
    }
    if (added == Downloads::Queue::AddResult::BeingRemoved) {   // its removal would delete the new files
        showDownloadPopup = true;
        downloadPopupMessage = "Still being removed. Try again in a moment.";
        return;
    }
    SDL_Log("[game] queued; download screen %s", canShowStage() ? "opens" : "unavailable (no trailer or art)");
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
        downloadPopupMessage = "This download needs a browser check that only the Android and Linux apps can do.";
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
    std::snprintf(ink, sizeof ink, "%s", ui::IsLight(t.accentPrimary) ? "#0e1216" : "#ffffff");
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
    if (!Platform::ShowDownloadStage(config)) { SDL_Log("[game] the download screen didn't open"); return; }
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
    pollRemove();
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

}  // namespace

void GameDetailsScreen::startBest() {
    if (tappedSite_.empty() || tappedUrl_.empty()) return;
    std::shared_ptr<BestJob> job = best_;
    const std::string site = tappedSite_, url = tappedUrl_, title = listTitle_.empty() ? tapped_.title : listTitle_;
    const bool canVerify = Platform::CanVerifyInBrowser();
    std::thread([job, site, url, title, canVerify] {
        std::vector<Catalog::Source> sources;
        if (auto scraper = Sites::Create(site))   // a site's own merged uploads (1337x), most seeded first
            for (const ListItem& u : scraper->uploads(url))
                sources.push_back({u.label, site, u.consoleName, u.downloadUrl, u.imagePath});
        if (sources.size() > 1) {
            auto tapped = std::find_if(sources.begin(), sources.end(), [&](const Catalog::Source& s) { return s.url == url; });
            if (tapped != sources.end()) std::rotate(sources.begin(), tapped, tapped + 1);   // Rank keeps the tapped one first on ties
        } else {
            sources = Catalog::SourcesFor(site, url, title);
        }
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
        if (Sources::HasDownload(pickDetails, canVerify)) {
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
    if (!chosenFolder_.empty()) { details.mappedFolder = chosenFolder_; details.consoleName = chosenName_; }   // the user's pick wins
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
    // An Epic game: its own store page first, else Steam's (by title, like any PC game).
    const bool epic = details.isStore && details.store.store == "epic";
    const std::string epicTitle = details.store.title.empty() ? title : details.store.title, epicId = details.store.id;
    const std::string coverUrl = iconTexture ? "" : details.iconUrl;   // no cover from the list: the page's picture
    std::thread([job, key, title, epic, epicTitle, epicId, coverUrl] {
        std::optional<Art::Media> m;
        if (epic)
            if (auto page = Stores::AppEpicPages().Find(epicTitle, epicId); page && (!page->media.shots.empty() || !page->media.trailer.empty()))
                m = page->media;
        if (m) {
        } else if (Art::UsesSteam(key)) {
            m = Art::AppSteamMedia().Find(title);   // PC and modern consoles: the Steam store
        } else {
            bool pending = false;
            for (int i = 0; i < 60; ++i) {   // the console's index may be downloading (up to ~15 s)
                m = Art::AppMedia().Find(key, title, &pending);
                if (!pending) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
        }
        const std::string dir = Platform::AppPath("cache");
        mkdir(dir.c_str(), 0755);
        mkdir((dir + "/media").c_str(), 0755);
        // A picture from the cache, else downloaded into it; a failed or broken one isn't kept.
        auto fetchImage = [dir](const std::string& url) -> SDL_Surface* {
            const std::string path = dir + "/media/" + std::to_string(std::hash<std::string>{}(url)) + ".img";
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

        if (!coverUrl.empty())
            if (SDL_Surface* c = fetchImage(coverUrl)) {
                std::lock_guard<std::mutex> lock(job->mutex);
                job->cover = c;
            }
        // 1. The top of the page first (Steam's wide art, big enough to show sharp, and the logo),
        //    both at once: the page shows them without waiting for the screenshots.
        SDL_Surface* hero = nullptr;
        SDL_Surface* logo = nullptr;
        std::string heroUrl;
        if (m) {
            std::thread logoWorker([&] { if (!m->logoUrl.empty()) logo = fetchImage(m->logoUrl); });
            for (const auto& url : m->heroUrls) {
                hero = fetchImage(url);
                if (hero && hero->w >= 800) { heroUrl = url; break; }
                if (hero) { SDL_FreeSurface(hero); hero = nullptr; }
            }
            logoWorker.join();
        }
        {
            std::lock_guard<std::mutex> lock(job->mutex);
            job->hero = hero;
            job->heroUrl = heroUrl;
            job->logo = logo;
            job->media = m;
            job->done = true;
        }
        if (!m) return;

        // 2. The screenshots and the trailer's thumbnail, all downloading at once. The page
        //    keeps the first kMaxShots that load, in the list's order.
        std::vector<std::pair<std::string, std::string>> urls;   // url, caption
        if (!m->titleUrl.empty()) urls.push_back({m->titleUrl, "Title screen"});
        if (!m->snapUrl.empty()) urls.push_back({m->snapUrl, "Gameplay"});
        for (const auto& u : m->shots)
            if (std::none_of(urls.begin(), urls.end(), [&](const auto& e) { return e.first == u; })) urls.push_back({u, "Screenshot"});
        std::vector<SDL_Surface*> got(urls.size(), nullptr);
        SDL_Surface* thumb = nullptr;
        std::vector<std::thread> workers;
        for (size_t i = 0; i < urls.size(); ++i) workers.emplace_back([&, i] { got[i] = fetchImage(urls[i].first); });
        if (!m->youtubeId.empty()) workers.emplace_back([&] { thumb = fetchImage("https://i.ytimg.com/vi/" + m->youtubeId + "/mqdefault.jpg"); });
        else if (!m->trailerThumb.empty()) workers.emplace_back([&] { thumb = fetchImage(m->trailerThumb); });
        for (auto& w : workers) w.join();
        SDL_Surface* shots[kMaxShots] = {};
        std::string captions[kMaxShots];
        int n = 0;
        for (size_t i = 0; i < urls.size(); ++i) {
            if (!got[i]) continue;
            if (n == kMaxShots) { SDL_FreeSurface(got[i]); continue; }
            shots[n] = got[i];
            captions[n] = urls[i].second;
            ++n;
        }
        std::lock_guard<std::mutex> lock(job->mutex);
        job->trailerThumb = thumb;
        for (int i = 0; i < kMaxShots; ++i) {
            job->shots[i] = shots[i];
            job->captions[i] = captions[i];
        }
        job->done = true;
    }).detach();
    return true;
}

void GameDetailsScreen::pollMedia(SDL_Renderer* renderer) {
    // Test hook (the screenshot harness): PLUNDER_TEST_HERO=<png> gives every game page that wide art.
    static const char* testHero = std::getenv("PLUNDER_TEST_HERO");
    if (testHero && !heroTex_)
        if (SDL_Surface* s = ImageLoader::Load(testHero)) {
            heroTex_ = SDL_CreateTextureFromSurface(renderer, s);
            SDL_FreeSurface(s);
        }
    std::lock_guard<std::mutex> lock(media_->mutex);
    if (media_->cover) {   // shown as soon as it's here, before the rest of the media
        if (!iconTexture && (ownCover_ = SDL_CreateTextureFromSurface(renderer, media_->cover))) iconTexture = ownCover_;
        SDL_FreeSurface(media_->cover);
        media_->cover = nullptr;
    }
    if (!media_->done) return;
    media_->done = false;
    mediaInfo_ = media_->media;
    if (onBannerArt_ && mediaInfo_) {   // Home's banner for this game, next time it shows it
        const std::string art = GamePage::BannerArt(media_->heroUrl, mediaInfo_->snapUrl, mediaInfo_->titleUrl);
        if (!art.empty()) onBannerArt_(art);
    }
    // Test hook (the screenshot harness): PLUNDER_TEST_TRAILER=<url> gives every game that trailer.
    if (const char* t = std::getenv("PLUNDER_TEST_TRAILER")) {
        if (!mediaInfo_) mediaInfo_ = Art::Media{};
        mediaInfo_->trailer = t;
    }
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
    SDL_Log("[game] trailer: %s", canPlayTrailer() ? mediaInfo_->trailer.c_str() : "none");
    if (!canPlayTrailer()) return;
    Platform::PlayTrailer(mediaInfo_->trailer, mediaInfo_->youtubeId);
}

void GameDetailsScreen::openViewer(int shot) {
    if (shot != kViewerArt && (shot < 0 || shot >= kMaxShots)) return;
    if (!viewerTexture(shot)) return;
    viewerIndex_ = shot;
    viewerOpen_ = true;
    viewerSlidePx_ = 0.0f;
}

void GameDetailsScreen::syncViewerRotation() {
    const bool want = viewerOpen_ && viewerIndex_ != kViewerArt;   // the cover art is often tall: left as is
    switch (ui::ViewerRotation(want, viewerTurned_, ui::Layout().cls == ui::SizeClass::Portrait)) {
        case ui::ViewerTurn::ToLandscape:
            Platform::SetRotation(ui::Rotation::Landscape);
            viewerTurned_ = true;
            break;
        case ui::ViewerTurn::Restore:
            Platform::SetRotation(ui::RequestedRotation(ui::Prefs::Instance().rotation(), Platform::HasBuiltInGamepad()));
            viewerTurned_ = false;
            break;
        case ui::ViewerTurn::None: break;
    }
}

SDL_Texture* GameDetailsScreen::artTexture() const { return shownHero() ? shownHero() : iconTexture; }

SDL_Texture* GameDetailsScreen::viewerTexture(int shot) const {
    if (shot == kViewerArt) return artTexture();
    return shot >= 0 && shot < kMaxShots ? shots_[shot] : nullptr;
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
    if (viewerIndex_ == kViewerArt || shotIndexes().size() < 2) return;
    viewerIndex_ = neighborShot(dir);
    viewerSlidePx_ += dir > 0 ? UiUtils::SCREEN_W : -UiUtils::SCREEN_W;   // was beside the old one: slides in from there
    viewerSlidePx_ = std::max(-(float)UiUtils::SCREEN_W, std::min(viewerSlidePx_, (float)UiUtils::SCREEN_W));
}

void GameDetailsScreen::touchDown(int x, int y) {
    (void)x;
    const int top = galleryTop_ - (int)std::lround(pageScroll_), bottom = galleryBottom_ - (int)std::lround(pageScroll_);
    touchOnGallery_ = !viewerOpen_ && !stripTiles_.empty() && y >= top && y < bottom;
    galleryVel_ = 0.0f;   // a finger on the row stops it sliding
}

bool GameDetailsScreen::dragX(int dxPixels) {
    if (!viewerOpen_) {
        // The Media row, when it is wider than the screen.
        if (!touchOnGallery_ || galleryMax_ <= 0.0f) return false;
        galleryDragging_ = galleryFree_ = true;
        galleryScroll_ = std::max(0.0f, std::min(galleryScroll_ - dxPixels, galleryMax_));
        return true;
    }
    viewerDragging_ = true;
    // One picture: it moves a little and springs back.
    viewerSlidePx_ += viewerIndex_ != kViewerArt && shotIndexes().size() > 1 ? dxPixels : dxPixels / 3.0f;
    return true;
}

void GameDetailsScreen::dragXEnd(float vx) {
    if (galleryDragging_) {
        galleryDragging_ = false;
        galleryVel_ = -std::max(-6000.0f, std::min(vx, 6000.0f));
        galleryTick_ = SDL_GetTicks();
        return;
    }
    if (!viewerDragging_) return;
    viewerDragging_ = false;
    if (viewerIndex_ == kViewerArt || shotIndexes().size() < 2) return;
    // Far enough, or a flick: the next / previous picture.
    if (viewerSlidePx_ < -UiUtils::SCREEN_W / 6.0f || vx < -700.0f) stepViewer(1);
    else if (viewerSlidePx_ > UiUtils::SCREEN_W / 6.0f || vx > 700.0f) stepViewer(-1);
}

// ---- Screenshots (fixtures) ------------------------------------------------------------------------

void GameDetailsScreen::showForScreenshot(const std::string& what, const std::vector<SDL_Texture*>& shots) {
    for (size_t i = 0; i < shots.size() && i < (size_t)kMaxShots; ++i) {
        if (shots_[i]) SDL_DestroyTexture(shots_[i]);
        shots_[i] = shots[i];
        shotCaptions_[i] = i == 0 ? "Gameplay" : "Title screen";
    }
    if (what == "sources") {
        // Sample sources, as the background ranking would give them (it finds none offline).
        bestStarted_ = true;
        auto source = [this](const std::string& site, const std::string& title, const std::string& region, const std::string& reason) {
            Sources::Ranked r;
            r.source.site = site;
            r.source.title = title;
            r.source.url = site == site_ ? gameUrl_ : "fixture://" + site;
            r.region = region;
            r.reason = reason;
            return r;
        };
        const std::string title = listTitle_.empty() ? details.title : listTitle_;
        ranked_ = {source(site_, title, "USA", "your region"), source("Romspedia", title + " (Europe)", "Europe", ""),
                   source("Vimm's Lair", title + " (Japan)", "Japan", "")};
        activeSource_ = 0;
        fromReason_ = "your region";
        pickerOpen_ = true;
        pickerFocus_ = 1;
        pickerFollowFocus_ = true;
    } else if (what == "remove") {
        confirmRemove_ = true;
    } else if (what == "removing") {   // Remove pressed, the files still going (no worker: it stays so)
        removingUrl_ = gameUrl_;
    } else if (what == "popup") {
        showDownloadPopup = true;
        downloadPopupMessage = "Already in your downloads.";
    } else if (what == "media") {
        focusRow(1);
    } else if (what == "viewer") {
        openViewer(0);
    }
}
