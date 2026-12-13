// Settings -> Vimm's Lair (see include/VimmSessionScreen.h), on the UI kit. The session code is
// shown only on screen while typed: never logged.
#include "include/VimmSessionScreen.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../platform/Platform.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"
#include "SettingsField.h"

using namespace UiUtils;

namespace {
constexpr int kTapBack = 100;   // rows: their index
// Any game page works for the check; this one is small and always there.
const char* kCheckPage = "https://vimm.net/vault/5033";
const std::string kEllipsis = "\xE2\x80\xA6";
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

void VimmSessionScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kTapBack && !keyboardOpen_ && !browserOpen_) { menuSystem.popScreen(); return; }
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
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    const bool saved = VimmAccount::HasSession();
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, saved ? "Settings \xC2\xB7 session saved" : "Settings", "Vimm's Lair", 0,
                                   keyboardOpen_ ? -1 : kTapBack);
    TTF_Font* body = ui::Font(ui::Style::Body);
    const int colW = std::min(W - 2 * M, ui::ColumnWidth(L.cls));
    int y = hr.y + hr.h + L.gap;

    if (keyboardOpen_) {
        TTF_Font* label = ui::Font(ui::Style::Label);
        DrawText(r, label, "Session code", M, y, t.textPrimary);
        y += TextHeight(label) + ui::space::s1;
        SettingsField::Draw(r, SDL_Rect{M, y, colW, SettingsField::Height()}, code_, "PHPSESSID value", true, true);
        const int kbW = std::min(W - 2 * M, PanelWidth(712)), kbH = ui::kKeyboardH;
        keyboard_.render(r, GetFont(20), (W - kbW) / 2, H - L.footerH - kbH - ui::space::s3, kbW, kbH);   // its panel reaches a little past the rect
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Save"}});
        return;
    }

    const std::string help = Platform::CanVerifyInBrowser()
        ? "Vimm's Lair shows its downloads only after a quick \"are you human\" check. Pass it in the page Plunder opens (or just press "
          "Download on a game); Plunder keeps the session it gets, and asks again when it runs out."
        : "Vimm's Lair shows its downloads only after a quick \"are you human\" check, which needs a real browser. On your phone or PC, "
          "open a game on vimm.net/vault and pass the check. Then copy the PHPSESSID cookie of vimm.net (Firefox: F12 > Storage > Cookies; "
          "Chrome: F12 > Application > Cookies) and enter it here.";
    auto list = rows();
    // The help text gets what the rows leave of the band (it wraps more on narrow screens).
    const int rowsH = (int)list.size() * (kit.rowH + ui::space::s3);
    const int helpBottom = H - L.footerH - rowsH - ui::space::s4 - (message_.empty() ? 0 : TextHeight(body) * 2);
    const std::vector<std::string> lines = WrapText(body, help, colW);
    const int fit = std::max(1, std::min((int)lines.size(), (helpBottom - y) / std::max(1, TextHeight(body))));
    for (int i = 0; i < fit; ++i) {
        // The last line that fits ends in "…" when the rest is cut (short bands).
        const bool cut = i == fit - 1 && fit < (int)lines.size();
        std::string shown = lines[i];
        if (cut) {
            const std::string withDots = lines[i] + kEllipsis;
            // Fits with "…" added, else drop the last word or letters for it (Ellipsize adds the "…").
            shown = TextWidth(body, withDots) <= colW ? withDots : Ellipsize(body, lines[i], TextWidth(body, lines[i]) - 1);
        }
        DrawText(r, body, shown, M, y, lo);
        y += TextHeight(body);
    }
    y += ui::space::s4;

    const int chev = kit.segmentedH * 24 / 40;
    for (int i = 0; i < (int)list.size(); ++i) {
        const SDL_Rect row{M, y, colW, kit.rowH};
        std::string title, sub;
        switch (list[i]) {
            case kCheck:
                title = browserOpen_ ? "Checking" + kEllipsis : "Pass the check now";
                sub = "Opens vimm.net in a page over Plunder";
                break;
            case kCode:
                title = "Enter session code";
                sub = "The PHPSESSID cookie from a browser that passed the check";
                break;
            case kForget:
                title = "Forget session";
                sub = "Downloads ask for the check again";
                break;
        }
        ui::ListRow(r, row, nullptr, title, sub, {}, -1, focus_ == i, i, "", chev + ui::space::s2);
        DrawIcon(r, Icon::ChevronRight, row.x + row.w - ui::ListRowTextInset(row.h) - chev / 2, row.y + row.h / 2, chev, lo);
        y += kit.rowH + ui::space::s3;
    }
    if (!message_.empty()) {
        y += ui::space::s1;
        for (const auto& line : WrapText(body, message_, colW)) {
            if (y + TextHeight(body) > H - L.footerH) break;
            DrawText(r, body, line, M, y, error_ ? ui::Danger() : lo);
            y += TextHeight(body);
        }
    }
    ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Select"}, {"B", "Back"}});
}
