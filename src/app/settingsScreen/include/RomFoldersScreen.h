#pragma once
#include <string>
#include <vector>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"

// Settings -> ROM Folders: where each console's games are saved. Every console
// shows its folder; A edits it with the on-screen keyboard (saved to
// config.json, see Platform::SetCustomRomDir), Y goes back to the OS's usual folder.
class RomFoldersScreen : public Screen {
public:
    RomFoldersScreen();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;

private:
    void startEditing();
    void finishEditing();
    void resetFocused();
    void reload();              // re-read the folders after a change
    void applyFolder(int index, const std::string& folder);
    void pollPicker();          // result of the OS folder picker (Android)

    std::vector<std::string> custom_, usual_;   // per console in AllConsoles() order

    int focus_ = 0;
    int scroll_ = 0;            // first visible row
    bool editing_ = false;
    std::string text_;          // path being edited
    std::string message_;       // result of the last change
    bool messageError_ = false;
    OnscreenKeyboard keyboard_;
};
