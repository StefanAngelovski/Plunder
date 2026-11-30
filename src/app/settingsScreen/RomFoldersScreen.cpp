#include "include/RomFoldersScreen.h"

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../model/Consoles.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;

namespace {
constexpr int kRowH = 54, kRowGap = 6;
constexpr int kListTop = HEADER_H + 8;
constexpr int kListBottom = SCREEN_H - FOOTER_H - 34;   // room for the message line
constexpr int kVisibleRows = (kListBottom - kListTop) / (kRowH + kRowGap);

// Keeps the end of a long path visible: "…/Games/ROMs/GBA".
std::string EllipsizeFront(TTF_Font* font, const std::string& text, int maxWidth) {
    if (TextWidth(font, text) <= maxWidth) return text;
    const std::string dots = "\xE2\x80\xA6";
    for (size_t start = 1; start < text.size(); ++start) {
        if ((text[start] & 0xC0) == 0x80) continue;   // don't cut inside a UTF-8 character
        std::string shown = dots + text.substr(start);
        if (TextWidth(font, shown) <= maxWidth) return shown;
    }
    return dots;
}
}  // namespace

RomFoldersScreen::RomFoldersScreen() { reload(); }

void RomFoldersScreen::reload() {
    custom_.clear();
    usual_.clear();
    for (const auto& c : AllConsoles()) {
        custom_.push_back(Platform::CustomRomDir(c.id));
        usual_.push_back(Platform::DefaultRomDir(c.id));
    }
}

void RomFoldersScreen::startEditing() {
    const ConsoleInfo& c = AllConsoles()[focus_];
    (void)c;
    text_ = custom_[focus_].empty() ? usual_[focus_] : custom_[focus_];
    keyboard_.resetPosition();
    editing_ = true;
    message_.clear();
}

void RomFoldersScreen::finishEditing() {
    editing_ = false;
    const ConsoleInfo& c = AllConsoles()[focus_];
    std::string path = text_;
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    const std::string current = custom_[focus_];
    const std::string usual = usual_[focus_];
    if (path == (current.empty() ? usual : current)) return;   // unchanged
    if (!path.empty() && path[0] != '/') {
        message_ = "Use a full path starting with /, e.g. /storage/emulated/0/ROMs/gba";
        messageError_ = true;
        return;
    }
    // Typing the usual folder (or clearing the field) means "no custom folder".
    (void)c;
    applyFolder(focus_, path);
}

// Saves a folder for the focused console (picked or typed).
void RomFoldersScreen::applyFolder(int index, const std::string& folder) {
    const ConsoleInfo& c = AllConsoles()[index];
    std::string path = folder;
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    std::string saved = (path.empty() || path == usual_[index]) ? "" : path;
    if (!Platform::SetCustomRomDir(c.id, saved)) {
        message_ = "Couldn't save the setting.";
        messageError_ = true;
        return;
    }
    reload();
    messageError_ = false;
    message_ = saved.empty() ? c.name + " games go to the usual folder again."
                             : c.name + " games will be saved in " + saved;
}

void RomFoldersScreen::pollPicker() {
    std::string key, path;
    bool canceled = false;
    if (!Platform::TakePickedFolder(key, path, canceled)) return;
    const auto& consoles = AllConsoles();
    for (int i = 0; i < (int)consoles.size(); ++i) {
        if (consoles[i].id != key) continue;
        if (canceled) return;
        if (path.empty()) {
            message_ = "Choose a folder on this device (internal storage or SD card), not a cloud drive.";
            messageError_ = true;
            return;
        }
        focus_ = i;
        applyFolder(i, path);
        return;
    }
}

void RomFoldersScreen::resetFocused() {
    const ConsoleInfo& c = AllConsoles()[focus_];
    if (custom_[focus_].empty()) return;
    messageError_ = !Platform::SetCustomRomDir(c.id, "");
    reload();
    message_ = messageError_ ? "Couldn't save the setting." : c.name + " games go to the usual folder again.";
}

void RomFoldersScreen::handleTap(int id, MenuSystem&) {
    if (editing_ || id < 0 || id >= (int)AllConsoles().size()) return;
    focus_ = id;
    if (Platform::CanPickFolder()) Platform::PickFolder(AllConsoles()[id].id);
    else startEditing();
}

void RomFoldersScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (editing_) {
        keyboard_.handleInput(e, text_, editing_);
        if (!editing_) finishEditing();   // Done / B closes the keyboard and saves
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const int count = (int)AllConsoles().size();
    switch (e.cbutton.button) {
        case BUTTON_B: menuSystem.popScreen(); return;
        case BUTTON_DPAD_DOWN: focus_ = (focus_ + 1) % count; break;
        case BUTTON_DPAD_UP: focus_ = (focus_ + count - 1) % count; break;
        case BUTTON_RIGHTSHOULDER: focus_ = std::min(count - 1, focus_ + kVisibleRows); break;
        case BUTTON_LEFTSHOULDER: focus_ = std::max(0, focus_ - kVisibleRows); break;
        case BUTTON_A:
            // Android: the system folder picker; elsewhere: type the path.
            if (Platform::CanPickFolder()) Platform::PickFolder(AllConsoles()[focus_].id);
            else startEditing();
            return;
        case BUTTON_X:
            if (Platform::CanPickFolder()) startEditing();   // type the path instead
            return;
        case BUTTON_Y: resetFocused(); break;
        default: return;
    }
    if (focus_ < scroll_) scroll_ = focus_;
    if (focus_ >= scroll_ + kVisibleRows) scroll_ = focus_ - kVisibleRows + 1;
}

void RomFoldersScreen::render(SDL_Renderer* r, TTF_Font*) {
    pollPicker();
    const ThemeColors& t = Theme::getInstance().colors();
    const auto& consoles = AllConsoles();
    DrawBackground(r);
    int custom = 0;
    for (const auto& dir : custom_) custom += !dir.empty();
    DrawHeader(r, "ROM Folders", "Settings", custom ? std::to_string(custom) + " custom" : "");

    TTF_Font* nameFont = GetFont(19);
    TTF_Font* nameBold = GetFont(19, true);
    TTF_Font* pathFont = GetFont(16);
    TTF_Font* small = GetFont(13, true);
    const int x = MARGIN_X, w = SCREEN_W - 2 * MARGIN_X - 16;
    for (int i = 0; i < kVisibleRows && scroll_ + i < (int)consoles.size(); ++i) {
        const int idx = scroll_ + i;
        const ConsoleInfo& c = consoles[idx];
        SDL_Rect row{x, kListTop + i * (kRowH + kRowGap), w, kRowH};
        const bool focused = idx == focus_;
        FillRoundedRect(r, row, 12, focused ? Lighten(t.backgroundDark, 0.08f) : WithAlpha(t.backgroundDark, 150));
        if (focused) DrawFocusRing(r, row, 12, t.accentPrimary, 2, 2);
        if (!editing_) Touch::AddItem(row, idx);

        const std::string& customDir = custom_[idx];
        const std::string& dir = customDir.empty() ? usual_[idx] : customDir;
        const int textY = row.y + (kRowH - TextHeight(nameFont)) / 2;
        DrawText(r, focused ? nameBold : nameFont, c.name, row.x + 18, textY, t.textPrimary);

        int right = row.x + row.w - 18;
        if (!customDir.empty()) {
            int pw = TextWidth(small, "CUSTOM") + 20;
            right -= pw;
            DrawPill(r, small, "CUSTOM", right, row.y + (kRowH - 24) / 2, WithAlpha(t.accentPrimary, 60), t.accentPrimary, 10, 24);
            right -= 14;
        }
        const int pathLeft = row.x + 380;
        std::string shown = dir.empty() ? "Not supported here - set a folder to enable" : dir;
        shown = EllipsizeFront(pathFont, shown, right - pathLeft);
        SDL_Color pathColor = dir.empty() ? WithAlpha(t.textSecondary, 140) : (customDir.empty() ? t.textSecondary : t.textPrimary);
        DrawText(r, pathFont, shown, right - TextWidth(pathFont, shown), row.y + (kRowH - TextHeight(pathFont)) / 2, pathColor);
    }
    if ((int)consoles.size() > kVisibleRows)
        DrawScrollbar(r, SCREEN_W - MARGIN_X - 6, kListTop, kVisibleRows * (kRowH + kRowGap) - kRowGap,
                      (float)kVisibleRows / consoles.size(), (float)scroll_ / (consoles.size() - kVisibleRows));

    if (!message_.empty()) {
        SDL_Color c = messageError_ ? SDL_Color{255, 120, 110, 255} : t.textSecondary;
        DrawText(r, GetFont(16), Ellipsize(GetFont(16), message_, SCREEN_W - 2 * MARGIN_X), MARGIN_X, kListBottom + 6, c);
    }

    if (editing_) {
        // Editor: the path field over a dimmed list, keyboard below it.
        FillRoundedRect(r, SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, 0, SDL_Color{0, 0, 0, 150});
        const int pw = PanelWidth(900), ph = 470;
        const int px = (SCREEN_W - pw) / 2, py = HEADER_H + (SCREEN_H - HEADER_H - FOOTER_H - ph) / 2;
        DrawPanel(r, SDL_Rect{px, py, pw, ph}, 24);
        DrawText(r, GetFont(22, true), consoles[focus_].name + " folder", px + 32, py + 24, t.textPrimary);
        DrawText(r, GetFont(15), "Usual: " + (usual_[focus_].empty() ? std::string("none on this system") : usual_[focus_]) + "   (clear the field to use it)",
                 px + 32, py + 60, t.textSecondary);
        SDL_Rect field{px + 32, py + 92, pw - 64, 52};
        FillRoundedRect(r, field, 12, Lighten(t.backgroundDark, 0.06f));
        DrawFocusRing(r, field, 12, t.accentPrimary, 2, 2);
        TTF_Font* fieldFont = GetFont(18);
        std::string shown = EllipsizeFront(fieldFont, text_, field.w - 40);
        int tw = DrawText(r, fieldFont, shown, field.x + 16, field.y + (field.h - TextHeight(fieldFont)) / 2, t.textPrimary);
        if ((SDL_GetTicks() / 500) % 2 == 0)
            FillRoundedRect(r, SDL_Rect{field.x + 16 + tw + 2, field.y + 13, 2, field.h - 26}, 0, t.accentPrimary);
        keyboard_.render(r, GetFont(20), px + 44, field.y + field.h + 18, pw - 88, py + ph - (field.y + field.h + 18) - 16);
        DrawHints(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Save"}});
    } else {
        if (Platform::CanPickFolder())
            DrawHints(r, {{"DPAD", "Move"}, {"A", "Choose folder"}, {"X", "Type path"}, {"Y", "Use usual"}, {"B", "Back"}});
        else
            DrawHints(r, {{"DPAD", "Move"}, {"A", "Change"}, {"Y", "Use usual"}, {"B", "Back"}});
    }
}
