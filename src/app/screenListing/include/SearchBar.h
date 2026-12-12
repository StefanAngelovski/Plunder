#pragma once
// A search field drawn under a screen's header that filters the list below it
// as you type ("Search consoles"). Y (or tapping the field) starts typing; the
// keyboard docks at the bottom (the system keyboard on Android); B or Done
// puts it away and the filter stays.
#include <string>
#include <SDL2/SDL.h>
#include "OnscreenKeyboard.h"
#include "../../../utils/include/UiUtils.h"

class SearchBar {
public:
    explicit SearchBar(std::string placeholder) : placeholder_(std::move(placeholder)) {}

    static constexpr int kHeight = 56;   // bar + gap: shift the list down by this
    int keyboardTop() const { return UiUtils::SCREEN_H - 268; }   // the keyboard (240 units) sits at the bottom: 452 on 720 tall

    bool typing() const { return typing_; }
    const std::string& text() const { return text_; }
    bool hasText() const { return text_.find_first_not_of(' ') != std::string::npos; }

    // Takes the event if it's ours: Y starts typing; while typing, everything.
    // changed() then says whether the text changed (re-filter).
    bool handleInput(const SDL_Event& e);
    bool changed() { bool c = changed_; changed_ = false; return c; }
    void startTyping();
    void finishTyping();     // a list item was tapped while typing
    // Controller: Up from the top of the list moves onto the field (A types, Down leaves).
    void focus() { focused_ = true; }
    bool focused() const { return focused_ && !typing_; }

    void renderBar(SDL_Renderer* r, int y, const std::string& rightNote = "");
    // The field in the UI kit's glass look, filling `f` (layout units). focusRing: draw the focus
    // ring (the screen's own focus; typing always shows it). Tapping it types (Y), or brings
    // the keyboard back (A).
    void renderField(SDL_Renderer* r, SDL_Rect f, bool focusRing);
    void renderKeyboard(SDL_Renderer* r);   // call last (on top); only draws while typing

private:
    std::string placeholder_;
    std::string text_;
    bool typing_ = false;
    bool focused_ = false;
    bool changed_ = false;
    OnscreenKeyboard keyboard_;
};
