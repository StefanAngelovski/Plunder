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
    // Typing starts with the caret at the end of the text.
    void resetCaret() { caret_ = std::string::npos; scroll_ = 0; }
    // Draws a field's text in `area` (left-aligned, centred vertically): while editing, scrolled
    // sideways to keep the caret in view with the caret drawn where it is, and a tap on it moves
    // the caret there; otherwise ellipsized. A field drawn this way also lets Left / Right (and
    // Home / End, and swipes on Android) move the caret; others type at the end. Its drawn width.
    int drawText(SDL_Renderer* r, TTF_Font* font, const std::string& text, SDL_Rect area, SDL_Color color, bool editing,
                 const std::string& hint = "", SDL_Color hintColor = SDL_Color{0, 0, 0, 0});
    // Android types in its own text box, which shows the field's hint itself: the field draws none.
    static bool NativeHint(bool editing);
    // End of a frame (MenuSystem::render): hides the system keyboard if no
    // keyboard was drawn this frame (its screen closed it some other way).
    static void EndFrame();
    void setRows(const std::vector<std::string>& rows);
    const std::vector<std::string>& getRows() const;
    int getRow() const;
    int getCol() const;

private:
    void renderSystemKeyboardPanel(SDL_Renderer* renderer, int x, int y, int w);
    void type(std::string& text, const std::string& s);   // at the caret
    void erase(std::string& text);                        // the character before the caret
    void moveCaret(const std::string& text, SDL_Keycode key);
    void placeCaret(int x);                               // a tap at x (UI units) on the drawn text
    size_t caret_ = std::string::npos;
    int scroll_ = 0;
    bool caretMoves_ = false;
    SDL_Rect textArea_{0, 0, 0, 0};
    std::vector<int> edges_;          // drawText: each caret position's x in the text...
    std::vector<size_t> offsets_;     // ...and its byte offset
    // Android: the native text box over the field (Platform::ShowNativeTextField) while this one types.
    bool drawNativeField(SDL_Renderer* r, TTF_Font* font, const std::string& text, SDL_Rect area, SDL_Color color,
                         const std::string& hint, SDL_Color hintColor);
    std::string nativeText_;          // the text the box has (its own edits, or what we last set)
    void moveAcross(int delta);   // Left / Right, over a run of spaces (one wide key) in one step
    Mode mode;
    bool caps;
    int row, col;
    std::vector<std::string> rowsLetters;
    std::vector<std::string> rowsSpecial;
    std::vector<std::string> currentRows;
    void updateRows();
};