#include "include/SearchBar.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../ControllerButtons.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../ui/Layout.h"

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

namespace {
// The keyboard's controls, over it (the hosting screen's footer shows its own hints).
const std::string kHelp = "A type   X delete   B done";
int helpH() { return UiUtils::TouchMode() ? 0 : TextHeight(ui::Font(ui::Style::Label)) + ui::space::s2; }
}  // namespace

int SearchBar::keyboardTop() const { return OnscreenKeyboard::Docked().y - helpH(); }

void SearchBar::renderKeyboard(SDL_Renderer* r) {
    if (!typing_) return;
    const SDL_Rect k = OnscreenKeyboard::Docked();
    if (!TouchMode()) {
        TTF_Font* hf = ui::Font(ui::Style::Label);
        DrawText(r, hf, kHelp, SCREEN_W - ui::Layout().marginX - TextWidth(hf, kHelp), k.y - helpH(),
                 Mix(Theme::getInstance().colors().textSecondary, Theme::getInstance().colors().textPrimary, 0.45f));
    }
    keyboard_.render(r, k.x, k.y, k.w);
}
