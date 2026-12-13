// Settings -> Internet Archive (see include/ArchiveLoginScreen.h), on the UI kit.
#include "include/ArchiveLoginScreen.h"

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"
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
// Touch ids: the rows 0..2 (as focus_), the back chevron, the logged-in row's Log out button.
constexpr int kTapBack = 100, kTapAccount = 50;   // the account row: kTapAccount, its button kTapAccount + 1
const std::string kEllipsis = "\xE2\x80\xA6";
}  // namespace

ArchiveLoginScreen::ArchiveLoginScreen() {}

int ArchiveLoginScreen::rowCount() const { return ArchiveAccount::IsLoggedIn() ? 1 : 3; }

void ArchiveLoginScreen::startLogin() {
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        status_->busy = true;
        status_->error = false;
        status_->message = "Logging in" + kEllipsis;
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
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, "Settings", "Internet Archive", 0, keyboardOpen_ ? -1 : kTapBack);

    bool busy, error;
    std::string message;
    {
        std::lock_guard<std::mutex> lock(status_->mutex);
        busy = status_->busy;
        error = status_->error;
        message = status_->message;
    }
    const bool loggedIn = ArchiveAccount::IsLoggedIn();
    TTF_Font* body = ui::Font(ui::Style::Body);
    TTF_Font* label = ui::Font(ui::Style::Label);
    const int colW = std::min(W - 2 * M, L.cls == ui::SizeClass::TV ? 900 : 760);
    int y = hr.y + hr.h + L.gap;

    if (loggedIn) {
        const std::string name = ArchiveAccount::ScreenName();
        ui::ListRow(r, SDL_Rect{M, y, colW, kit.rowH}, nullptr, "Logged in" + (name.empty() ? std::string() : " as " + name),
                    "Login-only games and ROM packs are listed and can be downloaded", {"Log out"}, 0, true, kTapAccount);
        y += kit.rowH + ui::space::s4;
    } else {
        if (!keyboardOpen_) {
            for (const auto& line : WrapText(body, "Needed for login-only items such as most ROM packs. Plunder keeps only the session, "
                                                   "never your password.", colW)) {
                DrawText(r, body, line, M, y, lo);
                y += TextHeight(body);
            }
            y += ui::space::s4;
        }
        // Email and password: a label over each field.
        const int fh = SettingsField::Height();
        for (int i = 0; i < 2; ++i) {
            const bool editing = keyboardOpen_ && focus_ == i;
            const bool focused = (focus_ == i && !keyboardOpen_) || editing;
            DrawText(r, label, i == 0 ? "Email" : "Password", M, y, focused ? t.textPrimary : WithAlpha(t.textPrimary, 173));
            y += TextHeight(label) + ui::space::s1;
            const std::string& value = i == 0 ? email_ : password_;
            std::string shown = value;
            if (i == 1) { shown.clear(); for (size_t k = 0; k < value.size(); ++k) shown += "\xE2\x80\xA2"; }   // bullets
            SettingsField::Draw(r, SDL_Rect{M, y, colW, fh}, shown, i == 0 ? "you@example.com" : "Password", focused, editing, false,
                                keyboardOpen_ ? -1 : i);
            y += fh + ui::space::s3;
        }
        y += ui::space::s1;
        if (!keyboardOpen_) {
            const std::string text = busy ? "Logging in" + kEllipsis : "Log in";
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
        const int kbW = std::min(W - 2 * M, PanelWidth(712)), kbH = 224;
        keyboard_.render(r, GetFont(20), (W - kbW) / 2, H - L.footerH - kbH - ui::space::s3, kbW, kbH);   // its panel reaches a little past the rect
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Done"}});
    } else if (loggedIn) {
        ui::HintBar(r, {{"A", "Log out"}, {"B", "Back"}});
    } else {
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", focus_ == 2 ? "Log in" : "Edit"}, {"B", "Back"}});
    }
}
