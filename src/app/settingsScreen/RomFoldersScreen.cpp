// Settings -> ROM folders (see include/RomFoldersScreen.h), on the UI kit. The rows scroll inside
// the band above ui::Layout().footerH (R17): clipped to it, touch only on their visible part.
#include "include/RomFoldersScreen.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../model/Consoles.h"
#include "../../platform/Platform.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/NameMatch.h"
#include "SettingsField.h"

using namespace UiUtils;

namespace {
constexpr int kTapBack = 100000;   // rows: their index in shown_

}  // namespace

RomFoldersScreen::RomFoldersScreen() { reload(); refilter(); }

void RomFoldersScreen::refilter() {
    shown_.clear();
    const auto& consoles = AllConsoles();
    for (int i = 0; i < (int)consoles.size(); ++i)
        if (NameMatch::Matches(search_.text(), {consoles[i].name, consoles[i].id})) shown_.push_back(i);
    focus_ = 0;
    scroll_ = 0;
    reveal_ = true;
}

bool RomFoldersScreen::scrollBy(int dyPixels) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, scroll_ - dyPixels));
    return true;
}

bool RomFoldersScreen::scrollToFraction(float fraction) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, fraction * maxScroll_));
    return true;
}

void RomFoldersScreen::reload() {
    custom_.clear();
    usual_.clear();
    for (const auto& c : AllConsoles()) {
        custom_.push_back(Platform::CustomRomDir(c.id));
        usual_.push_back(Platform::DefaultRomDir(c.id));
    }
}

void RomFoldersScreen::startEditing() {
    if (selected() < 0) return;
    editIdx_ = selected();
    text_ = custom_[editIdx_].empty() ? usual_[editIdx_] : custom_[editIdx_];
    keyboard_.resetPosition();
    editing_ = true;
    message_.clear();
}

void RomFoldersScreen::finishEditing() {
    editing_ = false;
    std::string path = text_;
#if defined(PLUNDER_PLATFORM_WINDOWS)
    std::replace(path.begin(), path.end(), '\\', '/');   // D:\ROMs\gba -> D:/ROMs/gba
#endif
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    const std::string current = custom_[editIdx_];
    const std::string usual = usual_[editIdx_];
    if (path == (current.empty() ? usual : current)) return;   // unchanged
    if (!path.empty() && !Platform::IsLocalPath(path)) {
#if defined(PLUNDER_PLATFORM_WINDOWS)
        message_ = "Use a full path, e.g. D:/ROMs/gba";
#else
        message_ = "Use a full path starting with /, e.g. /storage/emulated/0/ROMs/gba";
#endif
        messageError_ = true;
        return;
    }
    // Typing the usual folder (or clearing the field) means "no custom folder".
    applyFolder(editIdx_, path);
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
        for (int k = 0; k < (int)shown_.size(); ++k) if (shown_[k] == i) focus_ = k;
        reveal_ = true;
        applyFolder(i, path);
        return;
    }
}

void RomFoldersScreen::resetFocused() {
    if (selected() < 0) return;
    const ConsoleInfo& c = AllConsoles()[selected()];
    if (custom_[selected()].empty()) return;
    messageError_ = !Platform::SetCustomRomDir(c.id, "");
    reload();
    message_ = messageError_ ? "Couldn't save the setting." : c.name + " games go to the usual folder again.";
}

void RomFoldersScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (editing_) return;
    search_.finishTyping();
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id < 0 || id >= (int)shown_.size()) return;
    focus_ = id;
    reveal_ = true;
    if (Platform::CanPickFolder()) Platform::PickFolder(AllConsoles()[shown_[id]].id);
    else startEditing();
}

void RomFoldersScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (editing_) {
        keyboard_.handleInput(e, text_, editing_);
        if (!editing_) finishEditing();   // Done / B closes the keyboard and saves
        return;
    }
    if (search_.handleInput(e)) {
        if (search_.changed()) refilter();
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const int count = (int)shown_.size();
    if (e.cbutton.button == BUTTON_B) { menuSystem.popScreen(); return; }
    if (count == 0) {   // nothing matches: Up goes back to the search field
        if (e.cbutton.button == BUTTON_DPAD_UP) search_.focus();
        return;
    }
    const int rows = visibleRows();
    switch (e.cbutton.button) {
        case BUTTON_DPAD_DOWN: focus_ = (focus_ + 1) % count; break;
        case BUTTON_DPAD_UP:
            if (focus_ == 0) { search_.focus(); return; }   // top: onto the search field
            --focus_;
            break;
        case BUTTON_RIGHTSHOULDER: focus_ = std::min(count - 1, focus_ + rows); break;
        case BUTTON_LEFTSHOULDER: focus_ = std::max(0, focus_ - rows); break;
        case BUTTON_A:
            // Android: the system folder picker; elsewhere: type the path.
            if (Platform::CanPickFolder()) Platform::PickFolder(AllConsoles()[selected()].id);
            else startEditing();
            return;
        case BUTTON_X:
            if (Platform::CanPickFolder()) startEditing();   // type the path instead
            else resetFocused();
            return;
        default: return;
    }
    reveal_ = true;
}

void RomFoldersScreen::render(SDL_Renderer* r, TTF_Font*) {
    pollPicker();
    const ThemeColors& t = Theme::getInstance().colors();
    const auto& consoles = AllConsoles();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    if ((int)L.cls != lastCls_) { reveal_ = true; lastCls_ = (int)L.cls; }
    ui::Backdrop(r, nullptr);

    int custom = 0;
    for (const auto& dir : custom_) custom += !dir.empty();
    std::string eyebrow = "Settings";
    if (custom) eyebrow += " \xC2\xB7 " + std::to_string(custom) + " custom";
    if (search_.hasText()) eyebrow += " \xC2\xB7 " + std::to_string(shown_.size()) + " of " + std::to_string(consoles.size());
    // The search field: beside the title on landscape, under it on Portrait (like Consoles).
    const int fieldH = kit.buttonH * 7 / 8;
    const int fieldW = portrait ? W - 2 * M : std::max(kit.buttonH * 5, (W - 2 * M) * 3 / 10);
    const SDL_Rect hr = ui::Header(r, eyebrow, "ROM folders", portrait ? 0 : fieldW + ui::space::s5, kTapBack);
    SDL_Rect field;
    if (portrait) field = SDL_Rect{M, hr.y + hr.h + L.gap / 2, fieldW, fieldH};
    else field = SDL_Rect{W - M - fieldW, std::max(hr.y + hr.h - fieldH, ui::kOverlayPillBottom + ui::space::s1), fieldW, fieldH};
    if (!editing_) search_.renderField(r, field, search_.focused());

    // The band: under the header, above the message line and the footer (or the keyboard).
    TTF_Font* mf = ui::Font(ui::Style::Caption);
    const int messageH = message_.empty() ? 0 : TextHeight(mf) + ui::space::s2;
    const int top = std::max(hr.y + hr.h, field.y + field.h) + L.gap;
    const int bottom = search_.typing() ? search_.keyboardTop() - L.gap : H - L.footerH - messageH;
    const SDL_Rect band{0, top, W, std::max(1, bottom - top)};

    const int rowH = kit.rowH, gap = ui::space::s3, inset = ui::space::s2;
    const int contentH = inset + (int)shown_.size() * (rowH + gap) - (shown_.empty() ? 0 : gap) + inset;
    pageRows_ = std::max(1, band.h / (rowH + gap));
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_ && !shown_.empty()) {
        scroll_ = ui::RevealScroll((float)(inset + focus_ * (rowH + gap)), (float)rowH, (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;
    const int rowW = W - 2 * M;
    const int chipW = ui::ChipWidth("Custom"), chipGap = ui::space::s3;
    const bool listFocus = !search_.typing() && !search_.focused() && !editing_;

    ui::ClipTo(r, band, band);
    for (int pos = 0; pos < (int)shown_.size(); ++pos) {
        const SDL_Rect row{M, band.y + inset + pos * (rowH + gap) - off, rowW, rowH};
        if (row.y + row.h < band.y || row.y > band.y + band.h) continue;
        const bool whole = row.y >= band.y && row.y + row.h <= band.y + band.h;
        const int idx = shown_[pos];
        const std::string& customDir = custom_[idx];
        const std::string& dir = customDir.empty() ? usual_[idx] : customDir;
        const int trailing = customDir.empty() ? 0 : chipW + chipGap;
        const SDL_Rect text = ui::ListRowTextArea(row, false, {}, trailing);
        // The end of a long path matters ("…/ROMs/GBA"): cut at the front.
        const std::string path = dir.empty() ? "Not supported here: set a folder to enable it"
                                             : SettingsField::EllipsizeFront(mf, dir, text.w);
        const SDL_Color pathColor = dir.empty() ? ui::Warning() : customDir.empty() ? SDL_Color{0, 0, 0, 0} : t.textPrimary;
        ui::ListRow(r, row, nullptr, consoles[idx].name, path, {}, -1, listFocus && pos == focus_,
                    whole && !editing_ ? pos : -1, "", trailing, pathColor);
        if (!whole && !editing_) ui::TouchIn(row, band, pos);
        if (!customDir.empty()) ui::Chip(r, row.x + row.w - ui::ListRowTextInset(row.h) - chipW, row.y + (row.h - kit.chipH) / 2, "Custom", true);
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (maxScroll_ > 0) {
        const SDL_Rect track{W - M / 2 - 4, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scroll_ / maxScroll_);
        if (!editing_) Touch::AddScrollbar(track);
    }
    if (shown_.empty()) {
        TTF_Font* hf = ui::Font(ui::Style::Heading);
        TTF_Font* bf = ui::Font(ui::Style::Body);
        const int cy = band.y + band.h / 2;
        RenderTextCentered(r, hf, "No consoles match", W / 2, cy - TextHeight(hf), Color(t.textPrimary));
        RenderTextCentered(r, bf, Ellipsize(bf, "Try another name, like \"snes\" or \"game boy\".", W - 2 * M), W / 2, cy + ui::space::s1,
                           Color(t.textSecondary));
    }

    if (search_.typing()) {
        search_.renderKeyboard(r);
        return;
    }
    if (!message_.empty())
        DrawText(r, mf, Ellipsize(mf, message_, W - 2 * M), M, H - L.footerH - messageH + ui::space::s1,
                 messageError_ ? ui::Danger() : Mix(t.textSecondary, t.textPrimary, 0.45f));

    if (editing_) {
        // The editor: the path field over the dimmed list, the keyboard under it.
        DrawScrim(r);
        Touch::Block();
        const int p = L.cls == ui::SizeClass::Compact || portrait ? ui::space::s5 : ui::space::s6;
        // Portrait: nearly the whole width, and the keyboard across it (its keys need it).
        const int pw = portrait ? W - 2 * ui::space::s2 : std::min(W - 2 * M, ui::ColumnWidth(L.cls) + 2 * ui::space::s6);
        const int kbInset = portrait ? ui::space::s2 : p;
        TTF_Font* tf = ui::Font(ui::Style::Heading);
        const int kbH = OnscreenKeyboard::Height(pw - 2 * kbInset);
        const int ph = p + TextHeight(tf) + ui::space::s1 + TextHeight(mf) + ui::space::s3 + SettingsField::Height() + ui::space::s4 + kbH + p;
        const SDL_Rect panel{(W - pw) / 2, std::max(ui::space::s2, (H - ph) / 2), pw, ph};
        DrawPanel(r, panel, ui::radius::xl);
        int y = panel.y + p;
        DrawText(r, tf, Ellipsize(tf, consoles[editIdx_].name + " folder", pw - 2 * p), panel.x + p, y, t.textPrimary);
        y += TextHeight(tf) + ui::space::s1;
        const std::string usual = "Usual: " + (usual_[editIdx_].empty() ? std::string("none on this system") : usual_[editIdx_]) +
                                  " (clear the field to use it)";
        DrawText(r, mf, Ellipsize(mf, usual, pw - 2 * p), panel.x + p, y, Mix(t.textSecondary, t.textPrimary, 0.45f));
        y += TextHeight(mf) + ui::space::s3;
        SettingsField::Draw(r, SDL_Rect{panel.x + p, y, pw - 2 * p, SettingsField::Height()}, text_, "/path/to/folder", true, true, true);
        y += SettingsField::Height() + ui::space::s4;
        keyboard_.render(r, panel.x + kbInset, y, pw - 2 * kbInset);
        ui::HintBar(r, OnscreenKeyboard::TypingHints("Save"));
        return;
    }
    if (Platform::CanPickFolder())
        ui::HintBar(r, TouchMode() ? std::vector<Hint>{{"X", "Type path"}, {"B", "Back"}}
                                   : std::vector<Hint>{{"DPAD", "Move"}, {"A", "Choose folder"}, {"X", "Type path"}, {"Y", "Search"}, {"B", "Back"}});
    else
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Change"}, {"X", "Use usual"}, {"Y", "Search"}, {"B", "Back"}});
}
