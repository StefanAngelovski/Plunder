#include "include/ArchiveLoginScreen.h"

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"

#include <thread>

using namespace UiUtils;

namespace {
// Dialog width: 800, less on narrow screens.
int dialogWidth() { return UiUtils::PanelWidth(800); }
constexpr int kFieldH = 52, kRowStep = 66;
}

ArchiveLoginScreen::ArchiveLoginScreen() {}

int ArchiveLoginScreen::rowCount() const { return ArchiveAccount::IsLoggedIn() ? 1 : 3; }

void ArchiveLoginScreen::startLogin() {
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        status_->busy = true;
        status_->error = false;
        status_->message = "Logging in...";
    }
    std::shared_ptr<Status> status = status_;
    std::string email = email_, password = password_;
    std::thread([status, email, password]() {
        std::string error;
        bool ok = ArchiveAccount::LogIn(email, password, error);
        std::lock_guard<std::mutex> lock(status->mutex);
        status->busy = false;
        status->error = !ok;
        status->message = ok ? "Logged in. Login-only games and ROM packs now show up." : error;
    }).detach();
    password_.clear();   // not kept in memory either
}

void ArchiveLoginScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (keyboardOpen_ || id < 0 || id >= rowCount()) return;
    focus_ = id;
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    handleInput(ev, menuSystem);
}

void ArchiveLoginScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        if (status_->busy) return;
    }
    if (keyboardOpen_) {
        keyboard_.handleInput(e, focus_ == 0 ? email_ : password_, keyboardOpen_);
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const Uint8 b = e.cbutton.button;
    const bool loggedIn = ArchiveAccount::IsLoggedIn();
    const int rows = rowCount();
    if (b == BUTTON_B) { menuSystem.popScreen(); return; }
    if (b == BUTTON_DPAD_DOWN) focus_ = (focus_ + 1) % rows;
    else if (b == BUTTON_DPAD_UP) focus_ = (focus_ + rows - 1) % rows;
    else if (b == BUTTON_A) {
        if (loggedIn) {
            ArchiveAccount::LogOut();
            focus_ = 0;
            std::lock_guard<std::mutex> lock(status_->mutex);
            status_->error = false;
            status_->message = "Logged out.";
        } else if (focus_ < 2) {
            keyboardOpen_ = true;
        } else {
            startLogin();
        }
    }
    if (focus_ >= rowCount()) focus_ = 0;
}

void ArchiveLoginScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ThemeColors& t = Theme::getInstance().colors();
    DrawBackground(r);
    DrawHeader(r, "Internet Archive", "Account");

    bool busy, error;
    std::string message;
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        busy = status_->busy;
        error = status_->error;
        message = status_->message;
    }
    const bool loggedIn = ArchiveAccount::IsLoggedIn();
    const int height = keyboardOpen_ ? 560 : (loggedIn ? 330 : 470);
    const int x = (SCREEN_W - dialogWidth()) / 2, y = HEADER_H + (SCREEN_H - HEADER_H - FOOTER_H - height) / 2;
    DrawPanel(r, SDL_Rect{x, y, dialogWidth(), height}, 24);

    TTF_Font* body = GetFont(18);
    TTF_Font* label = GetFont(17);
    int cy = y + 28;
    if (loggedIn) {
        std::string name = ArchiveAccount::ScreenName();
        DrawText(r, GetFont(24, true), "Logged in" + (name.empty() ? std::string() : " as " + name), x + 32, cy, t.textPrimary);
        cy += 46;
        RenderTextWrapped(r, body, "Login-only games and ROM packs are listed and can be downloaded.", x + 32, cy, dialogWidth() - 64, t.textSecondary);
    } else {
        DrawText(r, GetFont(24, true), "Log in", x + 32, cy, t.textPrimary);
        cy += 42;
        RenderTextWrapped(r, body, "Needed for login-only items such as most ROM packs. Plunder keeps only the session, never your password.",
                          x + 32, cy, dialogWidth() - 64, t.textSecondary);
    }

    // Rows: [email, password,] button
    const int rowsTop = y + (loggedIn ? 150 : 140);
    const int fieldX = x + 170, fieldW = dialogWidth() - 170 - 32;
    if (!loggedIn) {
        for (int i = 0; i < 2; ++i) {
            SDL_Rect field{fieldX, rowsTop + i * kRowStep, fieldW, kFieldH};
            bool editing = keyboardOpen_ && focus_ == i;
            bool focused = (focus_ == i && !keyboardOpen_) || editing;
            DrawText(r, label, i == 0 ? "Email" : "Password", x + 32, field.y + (kFieldH - TextHeight(label)) / 2,
                     focused ? t.textPrimary : t.textSecondary);
            FillRoundedRect(r, field, 12, focused ? Lighten(t.backgroundDark, 0.06f) : WithAlpha(t.backgroundDark, 170));
            if (!keyboardOpen_) Touch::AddItem(field, i);
            if (focused) DrawFocusRing(r, field, 12, t.accentPrimary, 2, 2);
            const std::string& value = i == 0 ? email_ : password_;
            std::string shown = value;
            if (i == 1) { shown.clear(); for (size_t k = 0; k < value.size(); ++k) shown += "\xE2\x80\xA2"; }   // password as bullets
            bool empty = value.empty();
            int textY = field.y + (kFieldH - TextHeight(body)) / 2;
            int w = DrawText(r, body, Ellipsize(body, empty ? (i == 0 ? "you@example.com" : "Password") : shown, fieldW - 40),
                             field.x + 16, textY, empty ? WithAlpha(t.textSecondary, 150) : t.textPrimary);
            if (editing && (SDL_GetTicks() / 500) % 2 == 0)
                FillRoundedRect(r, SDL_Rect{field.x + 16 + (empty ? 0 : w) + 2, field.y + 13, 2, kFieldH - 26}, 0, t.accentPrimary);
        }
    }
    const int buttonRow = loggedIn ? 0 : 2;
    SDL_Rect button{x + dialogWidth() - 32 - 220, rowsTop + (loggedIn ? 0 : 2 * kRowStep + 6), 220, 50};
    if (!keyboardOpen_) {
        bool focused = focus_ == buttonRow && !busy;
        FillRoundedRect(r, button, 14, focused ? t.accentPrimary : WithAlpha(t.accentPrimary, 50));
        Touch::AddItem(button, buttonRow);
        if (focused) DrawFocusRing(r, button, 14, t.accentPrimary, 3, 3);
        RenderTextCenteredInBox(r, GetFont(18, true), loggedIn ? "Log out" : (busy ? "Logging in..." : "Log in"), button,
                                Color(focused ? t.backgroundDark : t.textPrimary));
        if (!message.empty()) {
            SDL_Color c = error ? SDL_Color{255, 120, 110, 255} : t.textSecondary;
            RenderTextWrapped(r, body, message, x + 32, button.y + button.h + 18, dialogWidth() - 64, Color(c));
        }
        if (busy) DrawSpinner(r, button.x - 30, button.y + button.h / 2, 12, t.accentPrimary);
    }

    if (keyboardOpen_) {
        keyboard_.render(r, GetFont(20), x + 44, rowsTop + 2 * kRowStep + 4, dialogWidth() - 88, y + height - (rowsTop + 2 * kRowStep + 4) - 16);
        DrawHints(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Done"}});
    } else if (loggedIn) {
        DrawHints(r, {{"A", "Log out"}, {"B", "Back"}});
    } else {
        DrawHints(r, {{"DPAD", "Move"}, {"A", focus_ == 2 ? "Log in" : "Edit"}, {"B", "Back"}});
    }
}
