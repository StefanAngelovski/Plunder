#include "include/SearchBar.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../ControllerButtons.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"

using namespace UiUtils;

bool SearchBar::handleInput(const SDL_Event& e) {
    if (typing_) {
        // Every event goes to the keyboard: on Android, typed text arrives as
        // text-input / key events, not gamepad buttons.
        std::string before = text_;
        bool open = true;
        keyboard_.handleInput(e, text_, open);
        if (text_ != before) changed_ = true;
        if (!open) typing_ = false;
        return true;
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_Y) {
        startTyping();
        return true;
    }
    if (focused_ && e.type == SDL_CONTROLLERBUTTONDOWN) {
        const Uint8 b = e.cbutton.button;
        if (b == BUTTON_A) { startTyping(); return true; }
        if (b == BUTTON_DPAD_DOWN) { focused_ = false; return true; }
        if (b == BUTTON_DPAD_UP || b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) return true;
    }
    return false;
}

void SearchBar::startTyping() {
    typing_ = true;
    focused_ = false;
    keyboard_.resetPosition();
}

void SearchBar::finishTyping() {
    if (!typing_) return;
    typing_ = false;
    if (SDL_IsTextInputActive()) SDL_StopTextInput();
}

void SearchBar::renderBar(SDL_Renderer* r, int y, const std::string& rightNote) {
    const ThemeColors& t = Theme::getInstance().colors();
    SDL_Rect bar{MARGIN_X, y, SCREEN_W - 2 * MARGIN_X, kHeight - 8};
    const bool ring = typing_ || (focused_ && !TouchMode());
    FillRoundedRect(r, bar, 14, ring ? Lighten(t.backgroundDark, 0.07f) : WithAlpha(t.cardBackground, 220));
    if (ring) DrawFocusRing(r, bar, 14, t.accentPrimary, 2, typing_ ? 2 : 3);
    // Tapping the field types: starts typing (Y), or brings the system keyboard back (A).
    Touch::AddButton(bar, typing_ ? BUTTON_A : BUTTON_Y);

    // Magnifier
    const SDL_Color mc = typing_ ? t.accentPrimary : t.textSecondary;
    const int cx = bar.x + 26, cy = bar.y + bar.h / 2;
    StrokeRoundedRect(r, SDL_Rect{cx - 9, cy - 9, 15, 15}, 7, 2, mc);
    for (int i = 0; i < 6; ++i) FillRoundedRect(r, SDL_Rect{cx + 3 + i, cy + 3 + i, 3, 3}, 1, mc);

    int right = bar.x + bar.w - 16;
    if (!rightNote.empty()) {
        TTF_Font* nf = GetFont(15);
        right -= TextWidth(nf, rightNote);
        DrawText(r, nf, rightNote, right, bar.y + (bar.h - TextHeight(nf)) / 2, WithAlpha(t.textSecondary, 200));
        right -= 16;
    }
    TTF_Font* f = GetFont(19);
    const int textX = bar.x + 50, maxW = right - textX;
    const bool empty = text_.empty();
    std::string shown = empty ? placeholder_ : text_;
    int w = DrawText(r, f, Ellipsize(f, shown, maxW), textX, bar.y + (bar.h - TextHeight(f)) / 2,
                     empty ? WithAlpha(t.textSecondary, 160) : t.textPrimary);
    if (typing_ && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{textX + (empty ? 0 : w) + 2, bar.y + 12, 2, bar.h - 24}, 0, t.accentPrimary);
}

void SearchBar::renderField(SDL_Renderer* r, SDL_Rect f, bool focusRing) {
    const ThemeColors& t = Theme::getInstance().colors();
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    const bool ring = typing_ || (focusRing && !TouchMode());
    const int rad = ui::radius::md;
    if (ring) DrawGlow(r, f, rad, 18, WithAlpha(t.accentPrimary, 90));
    FillRoundedRect(r, f, rad, WithAlpha(t.textPrimary, ring ? 30 : 20));
    StrokeRoundedRect(r, f, rad, 1, WithAlpha(t.textPrimary, 32));
    if (ring) DrawFocusRing(r, f, rad, t.accentPrimary, 3, 3);
    Touch::AddButton(f, typing_ ? BUTTON_A : BUTTON_Y);
    const int pad = f.h * 14 / 46;
    DrawIcon(r, Icon::Search, f.x + pad + f.h * 9 / 46, f.y + f.h / 2, f.h * 22 / 46, ring ? t.accentPrimary : lo);
    TTF_Font* tf = ui::Font(ui::Style::Body);
    const int tx = f.x + pad + f.h * 18 / 46 + 10, maxW = f.x + f.w - pad - tx;
    const bool empty = text_.empty();
    const int ty = f.y + (f.h - TextHeight(tf)) / 2;
    const int w = DrawText(r, tf, Ellipsize(tf, empty ? placeholder_ : text_, maxW), tx, ty, empty ? lo : t.textPrimary);
    if (typing_ && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{tx + (empty ? 0 : w) + 2, f.y + f.h / 5, 2, f.h - 2 * (f.h / 5)}, 0, t.accentPrimary);
}

void SearchBar::renderKeyboard(SDL_Renderer* r) {
    if (!typing_) return;
    const ThemeColors& t = Theme::getInstance().colors();
    if (!TouchMode()) {
        TTF_Font* hf = GetFont(15);
        std::string help = "A type   X delete   B done";
        DrawText(r, hf, help, SCREEN_W - MARGIN_X - TextWidth(hf, help), keyboardTop() - 24, t.textSecondary);
    }
    const int kbW = PanelWidth(712);
    keyboard_.render(r, GetFont(20), (SCREEN_W - kbW) / 2, keyboardTop() + 16, kbW, ui::kKeyboardH);
}
