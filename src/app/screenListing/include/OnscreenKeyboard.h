#pragma once
#include <string>
#include <vector>
#include <algorithm>

// SDL
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

// Other imports
#include "../../../utils/include/UiUtils.h"
#include "../../ControllerButtons.h"
#include "../KeyboardMath.h"


// OnscreenKeyboard handles state, rendering, and input for the virtual keyboard: a panel of
// 4 rows of keys (ui::KeyboardFor sizes it for the width it gets). Every key can be tapped:
// it moves the cursor there and presses A. On Android the system keyboard types instead, and
// the panel only says so.
class OnscreenKeyboard {
public:
    enum class Mode { Letters, Special };

    OnscreenKeyboard();
    ~OnscreenKeyboard();
    // The panel's height in a space w units wide.
    static int Height(int w);
    // Where the panel goes docked at the bottom of the screen, above the footer (its hints,
    // the portrait tab bar): the space it is centred in, its height the panel's.
    static SDL_Rect Docked();
    // The keys are drawn (KeyboardMath::ShowKeys): on a PC only while a controller is connected;
    // there the PC's own keyboard always types (Docked() is then 0 tall when they're hidden).
    static bool KeysShown();
    // The footer's hints while a field is typed into, for the keyboard in use: the keys' controls
    // (DPAD Move with `dpad`, A Type, X Delete), or with the system keyboard A to bring it back;
    // then `extra`, then B `done` ("Done", "Save"). KeyboardMath::TypingHints.
    static std::vector<UiUtils::Hint> TypingHints(const std::string& done, const std::vector<UiUtils::Hint>& extra = {},
                                                  bool dpad = true);
    // Draws the panel centred in the space from x, w units wide, its top at y.
    void render(SDL_Renderer* renderer, int x, int y, int w);
    // Touch ids from kTapKeys up are the keys of the keyboard drawn last (MenuSystem::handleTap
    // passes them here first): true if it was one.
    static constexpr int kTapKeys = KeyboardMath::kTapKeys;
    static bool HandleTap(int id);
    bool handleInput(const SDL_Event& e, std::string& text, bool& showOnscreenKeyboard);
    void setCaps(bool caps);
    void setMode(Mode mode);
    Mode getMode() const;
    void resetPosition();
    // End of a frame (MenuSystem::render): hides the system keyboard if no
    // keyboard was drawn this frame (its screen closed it some other way).
    static void EndFrame();
    void setRows(const std::vector<std::string>& rows);
    const std::vector<std::string>& getRows() const;
    int getRow() const;
    int getCol() const;

private:
    void renderSystemKeyboardPanel(SDL_Renderer* renderer, int x, int y, int w);
    void moveAcross(int delta);   // Left / Right, over a run of spaces (one wide key) in one step
    Mode mode;
    bool caps;
    int row, col;
    std::vector<std::string> rowsLetters;
    std::vector<std::string> rowsSpecial;
    std::vector<std::string> currentRows;
    void updateRows();
};