#include "include/VimmSessionScreen.h"

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../platform/Platform.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;

namespace {
int dialogWidth() { return UiUtils::PanelWidth(860); }
constexpr int kRowH = 52, kRowStep = 64;
// Any game page works for the check; this one is small and always there.
const char* kCheckPage = "https://vimm.net/vault/5033";
}  // namespace

VimmSessionScreen::VimmSessionScreen() {}

std::vector<VimmSessionScreen::Row> VimmSessionScreen::rows() const {
    std::vector<Row> out;
    if (Platform::CanVerifyInBrowser()) out.push_back(kCheck);
    out.push_back(kCode);
    if (VimmAccount::HasSession()) out.push_back(kForget);
    return out;
}

void VimmSessionScreen::saveCode() {
    std::string error;
    if (code_.empty()) return;
    if (VimmAccount::SetSession(code_, error)) {
        error_ = false;
        message_ = "Saved. Vimm's Lair downloads work until the session runs out.";
        code_.clear();
    } else {
        error_ = true;
        message_ = error;
    }
}

void VimmSessionScreen::activate(Row row) {
    switch (row) {
        case kCheck:
            browserOpen_ = true;
            message_.clear();
            Platform::VerifyInBrowser(kCheckPage);
            break;
        case kCode:
            keyboard_.resetPosition();
            keyboardOpen_ = true;
            break;
        case kForget:
            VimmAccount::Clear();
            error_ = false;
            message_ = "Session forgotten.";
            break;
    }
    if (focus_ >= (int)rows().size()) focus_ = 0;
}

void VimmSessionScreen::tick() {
    std::string session;
    if (!browserOpen_ || !Platform::TakeVerifyResult(session)) return;
    browserOpen_ = false;
    std::string error;
    if (session.empty()) {
        error_ = true;
        message_ = "The check wasn't finished.";
    } else if (VimmAccount::SetSession(session, error)) {
        error_ = false;
        message_ = "Done. Vimm's Lair downloads work until the session runs out.";
    } else {
        error_ = true;
        message_ = error;
    }
}

void VimmSessionScreen::handleTap(int id, MenuSystem&) {
    auto list = rows();
    if (keyboardOpen_ || browserOpen_ || id < 0 || id >= (int)list.size()) return;
    focus_ = id;
    activate(list[id]);
}

void VimmSessionScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (browserOpen_) return;
    if (keyboardOpen_) {
        keyboard_.handleInput(e, code_, keyboardOpen_);
        if (!keyboardOpen_) saveCode();   // Done / B closes the keyboard and saves
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    auto list = rows();
    const int count = (int)list.size();
    switch (e.cbutton.button) {
        case BUTTON_B: menuSystem.popScreen(); return;
        case BUTTON_DPAD_DOWN: focus_ = (focus_ + 1) % count; break;
        case BUTTON_DPAD_UP: focus_ = (focus_ + count - 1) % count; break;
        case BUTTON_A: activate(list[focus_]); break;
        default: break;
    }
}

void VimmSessionScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ThemeColors& t = Theme::getInstance().colors();
    DrawBackground(r);
    DrawHeader(r, "Vimm's Lair", "Settings", VimmAccount::HasSession() ? "Session saved" : "");

    auto list = rows();
    const int w = dialogWidth();
    const int height = keyboardOpen_ ? 560 : 500;
    const int x = (SCREEN_W - w) / 2, y = HEADER_H + (SCREEN_H - HEADER_H - FOOTER_H - height) / 2;
    DrawPanel(r, SDL_Rect{x, y, w, height}, 24);
    TTF_Font* body = GetFont(17);
    int cy = y + 26;
    DrawText(r, GetFont(23, true), VimmAccount::HasSession() ? "Session saved" : "Human check", x + 32, cy, t.textPrimary);
    cy += 40;

    if (keyboardOpen_) {
        SDL_Rect field{x + 32, cy, w - 64, kRowH};
        FillRoundedRect(r, field, 12, Lighten(t.backgroundDark, 0.06f));
        DrawFocusRing(r, field, 12, t.accentPrimary, 2, 2);
        bool empty = code_.empty();
        int tw = DrawText(r, GetFont(18), Ellipsize(GetFont(18), empty ? "PHPSESSID value" : code_, field.w - 40), field.x + 16,
                          field.y + (kRowH - TextHeight(GetFont(18))) / 2, empty ? WithAlpha(t.textSecondary, 150) : t.textPrimary);
        if ((SDL_GetTicks() / 500) % 2 == 0)
            FillRoundedRect(r, SDL_Rect{field.x + 16 + (empty ? 0 : tw) + 2, field.y + 13, 2, kRowH - 26}, 0, t.accentPrimary);
        keyboard_.render(r, GetFont(20), x + 44, field.y + kRowH + 16, w - 88, y + height - (field.y + kRowH + 16) - 16);
        DrawHints(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Save"}});
        return;
    }

    std::string help = Platform::CanVerifyInBrowser()
        ? "Vimm's Lair shows its downloads only after a quick \"are you human\" check. Pass it in the page Plunder opens (or just press "
          "Download on a game); Plunder keeps the session it gets, and asks again when it runs out."
        : "Vimm's Lair shows its downloads only after a quick \"are you human\" check, which needs a real browser. On your phone or PC, "
          "open a game on vimm.net/vault and pass the check. Then copy the PHPSESSID cookie of vimm.net (Firefox: F12 > Storage > Cookies; "
          "Chrome: F12 > Application > Cookies) and enter it here.";
    for (const std::string& line : WrapText(body, help, w - 64)) { DrawText(r, body, line, x + 32, cy, t.textSecondary); cy += 24; }
    cy += 16;

    for (int i = 0; i < (int)list.size(); ++i) {
        SDL_Rect row{x + 32, cy + i * kRowStep, w - 64, kRowH};
        bool focused = focus_ == i && !TouchMode();
        FillRoundedRect(r, row, 14, focused ? t.accentPrimary : WithAlpha(t.accentPrimary, 45));
        if (focused) DrawFocusRing(r, row, 14, t.accentPrimary, 3, 3);
        Touch::AddItem(row, i);
        const char* label = list[i] == kCheck ? (browserOpen_ ? "Checking..." : "Pass the check now")
                          : list[i] == kCode ? "Enter session code"
                                             : "Forget session";
        RenderTextCenteredInBox(r, GetFont(18, true), label, row, Color(focused ? t.backgroundDark : t.textPrimary));
    }
    if (!message_.empty()) {
        SDL_Color c = error_ ? SDL_Color{255, 120, 110, 255} : t.textSecondary;
        RenderTextWrapped(r, body, message_, x + 32, cy + (int)list.size() * kRowStep + 6, w - 64, Color(c));
    }
    DrawHints(r, {{"DPAD", "Move"}, {"A", "Select"}, {"B", "Back"}});
}
