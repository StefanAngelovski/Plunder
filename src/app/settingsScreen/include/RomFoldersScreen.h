#pragma once
#include <string>
#include <vector>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"
#include "../../screenListing/include/SearchBar.h"

// Settings -> ROM folders: where each console's games are saved, as ui::ListRows. Every console
// shows its folder; A edits it with the on-screen keyboard (saved to
// config.json, see Platform::SetCustomRomDir). Y searches the consoles; X goes
// back to the OS's usual folder (on Android X types the path; clear it for that).
class RomFoldersScreen : public Screen {
public:
    RomFoldersScreen();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;

private:
    void startEditing();
    void finishEditing();
    void resetFocused();
    void reload();              // re-read the folders after a change
    void applyFolder(int index, const std::string& folder);
    void pollPicker();          // result of the OS folder picker (Android)

    void refilter();            // shown_ from the search text
    int selected() const { return focus_ < (int)shown_.size() ? shown_[focus_] : -1; }
    int visibleRows() const { return pageRows_; }

    std::vector<std::string> custom_, usual_;   // per console in AllConsoles() order
    std::vector<int> shown_;    // AllConsoles() indices matching the search

    int focus_ = 0;             // index into shown_
    float scroll_ = 0, maxScroll_ = 0;   // units
    bool reveal_ = true;        // bring the focused row into view at the next render
    int pageRows_ = 1;          // rows that fit the band (L / R page by this many)
    int lastCls_ = -1;
    int editIdx_ = 0;           // console being edited
    SearchBar search_{"Search consoles"};
    bool editing_ = false;
    std::string text_;          // path being edited
    std::string message_;       // result of the last change
    bool messageError_ = false;
    OnscreenKeyboard keyboard_;
};
