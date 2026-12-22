// Settings -> RetroAchievements (see include/RetroLoginScreen.h), on the UI kit; a twin of RetroLoginScreen.
#include "include/RetroLoginScreen.h"

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../retro/RetroAccount.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"
#include "SettingsField.h"

#include <thread>

using namespace UiUtils;

namespace {
// Touch ids: the rows 0..2 (as focus_), the back chevron, the signed-in row's Sign out button.
constexpr int kTapBack = 100, kTapAccount = 50;   // the account row: kTapAccount, its button kTapAccount + 1
const std::string kEllipsis = "\xE2\x80\xA6";
}  // namespace

RetroLoginScreen::RetroLoginScreen() {
    if (!Retro::IsLoggedIn() && Retro::SignInHasExpired()) status_->message = "Your sign-in ran out. Sign in again.";
}

int RetroLoginScreen::rowCount() const { return Retro::IsLoggedIn() ? 1 : 3; }

void RetroLoginScreen::startLogin() {
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        status_->busy = true;
        status_->error = false;
        status_->message = "Signing in" + kEllipsis;
    }
    std::shared_ptr<Status> status = status_;
    std::string user = user_, password = password_;
    std::thread([status, user, password]() {
        std::string error;
        bool ok = Retro::LogIn(user, password, error);
        std::lock_guard<std::mutex> lock(status->mutex);
        status->busy = false;
        status->error = !ok;
        status->message = ok ? "Signed in. Game pages now show which achievements you have." : error;
    }).detach();
    password_.clear();   // not kept in memory either
}

void RetroLoginScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kTapBack && !keyboardOpen_) { menuSystem.popScreen(); return; }
    if (id == kTapAccount) return;                 // the row itself: nothing (its button logs out)
    if (id == kTapAccount + 1) id = 0;
    if (keyboardOpen_ || id < 0 || id >= rowCount()) return;
    focus_ = id;
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    handleInput(ev, menuSystem);
}

void RetroLoginScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        if (status_->busy) return;
    }
    if (keyboardOpen_) {
        keyboard_.handleInput(e, focus_ == 0 ? user_ : password_, keyboardOpen_);
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const Uint8 b = e.cbutton.button;
    const bool loggedIn = Retro::IsLoggedIn();
    const int rows = rowCount();
    if (b == BUTTON_B) { menuSystem.popScreen(); return; }
    if (b == BUTTON_DPAD_DOWN) focus_ = (focus_ + 1) % rows;
    else if (b == BUTTON_DPAD_UP) focus_ = (focus_ + rows - 1) % rows;
    else if (b == BUTTON_A) {
        if (loggedIn) {
            Retro::LogOut();
            focus_ = 0;
            std::lock_guard<std::mutex> lock(status_->mutex);
            status_->error = false;
            status_->message = "Signed out.";
        } else if (focus_ < 2) {
            keyboardOpen_ = true;
        } else {
            startLogin();
        }
    }
    if (focus_ >= rowCount()) focus_ = 0;
}

void RetroLoginScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, "Settings", "RetroAchievements", 0, keyboardOpen_ ? -1 : kTapBack);

    bool busy, error;
    std::string message;
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        busy = status_->busy;
        error = status_->error;
        message = status_->message;
    }
    const bool loggedIn = Retro::IsLoggedIn();
    TTF_Font* body = ui::Font(ui::Style::Body);
    TTF_Font* label = ui::Font(ui::Style::Label);
    const int colW = std::min(W - 2 * M, ui::ColumnWidth(L.cls));
    int y = hr.y + hr.h + L.gap;

    if (loggedIn) {
        const Retro::Account acc = Retro::CurrentAccount();
        ui::ListRow(r, SDL_Rect{M, y, colW, kit.rowH}, nullptr, "Signed in as " + acc.user,
                    std::to_string(acc.score) + " points \xC2\xB7 game pages show which achievements you have", {"Sign out"}, 0, true,
                    kTapAccount);
        y += kit.rowH + ui::space::s4;
    } else {
        if (!keyboardOpen_) {
            for (const auto& line : WrapText(body, "Your RetroAchievements account, the same as in RetroArch or PPSSPP. Game pages then show which "
                                                   "achievements you have. Plunder keeps only the sign-in, never your password.", colW)) {
                DrawText(r, body, line, M, y, lo);
                y += TextHeight(body);
            }
            y += ui::space::s4;
        }
        // Username and password: a label over each field.
        const int fh = SettingsField::Height();
        for (int i = 0; i < 2; ++i) {
            const bool editing = keyboardOpen_ && focus_ == i;
            const bool focused = (focus_ == i && !keyboardOpen_) || editing;
            DrawText(r, label, i == 0 ? "Username" : "Password", M, y, focused ? t.textPrimary : WithAlpha(t.textPrimary, 173));
            y += TextHeight(label) + ui::space::s1;
            const std::string& value = i == 0 ? user_ : password_;
            std::string shown = value;
            if (i == 1) { shown.clear(); for (size_t k = 0; k < value.size(); ++k) shown += "\xE2\x80\xA2"; }   // bullets
            SettingsField::Draw(r, SDL_Rect{M, y, colW, fh}, shown, i == 0 ? "Username" : "Password", focused, editing, false,
                                keyboardOpen_ ? -1 : i);
            y += fh + ui::space::s3;
        }
        y += ui::space::s1;
        if (!keyboardOpen_) {
            const std::string text = busy ? "Signing in" + kEllipsis : "Sign in";
            const int bw = std::max(ui::ButtonWidth(ui::ButtonKind::Primary, 0, text), kit.buttonH * 3);
            const SDL_Rect b = ui::Button(r, M, y, ui::ButtonKind::Primary, 0, text, focus_ == 2 && !busy, busy ? -1 : 2, -1, bw);
            if (busy) DrawSpinner(r, b.x + b.w + ui::space::s5, b.y + b.h / 2, 12, t.accentPrimary);
            y += b.h + ui::space::s4;
        }
    }
    if (!keyboardOpen_ && !message.empty()) {
        for (const auto& line : WrapText(body, message, colW)) {
            if (y + TextHeight(body) > H - L.footerH) break;
            DrawText(r, body, line, M, y, error ? ui::Danger() : lo);
            y += TextHeight(body);
        }
    }

    if (keyboardOpen_) {
        // Docked at the bottom, like the search keyboard.
        const SDL_Rect kb = OnscreenKeyboard::Docked();
        keyboard_.render(r, kb.x, kb.y, kb.w);
        ui::HintBar(r, OnscreenKeyboard::TypingHints("Done"));
    } else if (loggedIn) {
        ui::HintBar(r, {{"A", "Sign out"}, {"B", "Back"}});
    } else {
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", focus_ == 2 ? "Sign in" : "Edit"}, {"B", "Back"}});
    }
}
