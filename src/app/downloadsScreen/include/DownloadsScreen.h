#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "../../Screen.h"
#include "../../../downloads/DownloadQueue.h"

// Everything in the download queue: progress, speed and time left, with
// pause / resume / cancel / retry / move-to-top per game.
class DownloadsScreen : public Screen {
public:
    ~DownloadsScreen() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;

    enum class Action { Pause, Resume, Cancel, Retry, Top, Remove };
    // The buttons a row offers for an entry in `state` (first = what A does).
    static std::vector<Action> ActionsFor(Downloads::State state);

private:
    void act(const Downloads::Entry& entry, Action action);
    // FitGirl: Retry / Resume that needs FuckingFast's check opens it here; when it's
    // passed the entry goes on.
    bool needsHostCheck(const Downloads::Entry& entry, Action action) const;
    void pollHostCheck();
    void bulk(const std::vector<Downloads::Entry>& list);   // Pause all / Resume all, else Clear finished
    // Entries as the screen shows them: the buttons a row offers (none while an action is in flight).
    std::vector<Action> actionsOf(const Downloads::Entry& entry) const;
    std::string transitionOf(const Downloads::Entry& entry) const;
    long long freeBytes(const std::vector<Downloads::Entry>& list);   // cached; refreshed off the UI thread
    SDL_Texture* coverFor(SDL_Renderer* renderer, const Downloads::Entry& entry, bool& isLogo, std::string& key);

    int focusId_ = -1;      // entry id of the focused row (-1: the first)
    int focusAction_ = 0;   // which of its buttons
    float scroll_ = 0, maxScroll_ = 0;   // content pixels above the view, and the most that can be
    bool reveal_ = false;   // bring the focused row into view at the next render
    int viewTop_ = 0, viewH_ = 0;
    std::set<int> removing_;   // Remove pressed, the entry still listed
    // Free space of the volume the downloads go to: read by a short-lived thread (an SD card can be slow).
    struct FreeProbe { std::atomic<long long> bytes{-1}; std::atomic<bool> busy{false}; };
    std::shared_ptr<FreeProbe> probe_ = std::make_shared<FreeProbe>();
    Uint32 probeAt_ = 0;
    int hostCheckFor_ = -1;  // entry id whose FuckingFast check is open
    std::map<std::string, SDL_Texture*> covers_;   // by cover URL / logo path; nullptr = none
};
