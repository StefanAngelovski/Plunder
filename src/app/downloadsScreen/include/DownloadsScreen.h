#pragma once
#include <map>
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

    enum class Action { Pause, Resume, Cancel, Retry, Top, Remove };
    // The buttons a row offers for an entry in `state` (first = what A does).
    static std::vector<Action> ActionsFor(Downloads::State state);

private:
    void act(const Downloads::Entry& entry, Action action);
    // FitGirl: Retry / Resume that needs FuckingFast's check opens it here; when it's
    // passed the entry goes on.
    bool needsHostCheck(const Downloads::Entry& entry, Action action) const;
    void pollHostCheck();
    void keepFocusVisible(int count);
    SDL_Texture* coverFor(SDL_Renderer* renderer, const Downloads::Entry& entry, bool& isLogo);

    int focusId_ = -1;      // entry id of the focused row (-1: the first)
    int focusAction_ = 0;   // which of its buttons
    int scroll_ = 0;        // first visible row
    int hostCheckFor_ = -1;  // entry id whose FuckingFast check is open
    std::map<std::string, SDL_Texture*> covers_;   // by cover URL / logo path; nullptr = none
};
