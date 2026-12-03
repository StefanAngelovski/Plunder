#include "include/OnscreenKeyboard.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/Theme.h"

OnscreenKeyboard::OnscreenKeyboard()
    : mode(Mode::Letters), caps(false), row(0), col(0) {
    rowsLetters = {
        "qwertyuiop",
        "asdfghjkl",
        std::string(1, '\x18') + "zxcvbnm" + std::string(1, '\x08'),
        std::string(1, '\x19') + "/     ." + std::string(1, '\x1a')
    };
    rowsSpecial = {
        "1234567890",
        "!@#$%^&*()",
        std::string(1, '\x18') + "-=+[]{}" + std::string(1, '\x08'),
        std::string(1, '\x19') + "_     /" + std::string(1, '\x1a')
    };
    updateRows();
}

void OnscreenKeyboard::setCaps(bool c) {
    caps = c;
    updateRows();
}

void OnscreenKeyboard::setMode(Mode m) {
    mode = m;
    updateRows();
}

OnscreenKeyboard::Mode OnscreenKeyboard::getMode() const {
    return mode;
}

void OnscreenKeyboard::resetPosition() {
    row = 0; col = 0;
}

void OnscreenKeyboard::setRows(const std::vector<std::string>& rows) {
    currentRows = rows;
}

const std::vector<std::string>& OnscreenKeyboard::getRows() const {
    return currentRows;
}

int OnscreenKeyboard::getRow() const { return row; }
int OnscreenKeyboard::getCol() const { return col; }

void OnscreenKeyboard::updateRows() {
    if (mode == Mode::Letters) {
        if (caps) {
            currentRows = {
                "QWERTYUIOP",
                "ASDFGHJKL",
                std::string(1, '\x18') + "ZXCVBNM" + std::string(1, '\x08'),
                std::string(1, '\x19') + "/     ." + std::string(1, '\x1a')
            };
        } else {
            currentRows = rowsLetters;
        }
    } else {
        currentRows = rowsSpecial;
    }
}

namespace {
// Removes the last UTF-8 character (typed text can be non-ASCII on Android).
void popUtf8(std::string& text) {
    while (!text.empty()) {
        unsigned char c = (unsigned char)text.back();
        text.pop_back();
        if ((c & 0xC0) != 0x80) break;
    }
}

bool g_panelDrawn = false;   // a system-keyboard panel was drawn this frame
bool g_started = false;      // we started text input and haven't stopped it

void closeSystemKeyboard(bool& show) {
    show = false;
    g_started = false;
    if (SDL_IsTextInputActive()) SDL_StopTextInput();
}

// Android's Back key while its keyboard is up hides the keyboard and stops
// text input without an event for the app: treat that as "done" (B), so the
// next Back leaves the screen as usual.
void sendDone() {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_B;
    ev.cbutton.state = SDL_PRESSED;
    ev.cbutton.timestamp = SDL_GetTicks();
    ev.cbutton.which = -1;   // synthetic: doesn't leave touch mode
    SDL_PushEvent(&ev);
}
}  // namespace

// Android: the system keyboard does the typing; this panel just says so, and
// tapping it brings the keyboard back if it was dismissed.
void OnscreenKeyboard::renderSystemKeyboardPanel(SDL_Renderer* renderer, int x, int y, int w) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    if (!SDL_IsTextInputActive()) {
        if (g_started) { g_started = false; sendDone(); }   // dismissed by the system (Back)
        else { SDL_StartTextInput(); g_started = true; }
    }
    g_panelDrawn = true;
    SDL_Rect panel{x - 16, y - 16, w + 32, 96};
    FillRoundedRect(renderer, panel, 18, Darken(t.cardBackground, 0.25f));
    StrokeRoundedRect(renderer, panel, 18, 1, WithAlpha(t.textPrimary, 22));
    DrawText(renderer, GetFont(18, true), "Type with the Android keyboard", panel.x + 22, panel.y + 18, t.textPrimary);
    DrawText(renderer, GetFont(15), "Keyboard hidden? Tap here to show it.", panel.x + 22, panel.y + 52, t.textSecondary);
    SDL_Rect done{panel.x + panel.w - 22 - 130, panel.y + (panel.h - 48) / 2, 130, 48};
    FillRoundedRect(renderer, done, 12, t.accentPrimary);
    RenderTextCenteredInBox(renderer, GetFont(17, true), "Done", done, Color(t.backgroundDark));
    Touch::AddButton(panel, BUTTON_A);   // show the keyboard again
    Touch::AddButton(done, BUTTON_B);    // finish
}

void OnscreenKeyboard::EndFrame() {
    if (!g_panelDrawn && SDL_IsTextInputActive()) SDL_StopTextInput();
    if (!g_panelDrawn) g_started = false;
    g_panelDrawn = false;
}

void OnscreenKeyboard::render(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w, int h) {
    (void)font; (void)h;
    // Center the keys in the space given.
    {
        const int kw = std::max(36, std::min(64, (w - 9 * 8) / 10));
        x += std::max(0, (w - (10 * kw + 9 * 8)) / 2);
    }
    if (Platform::UseSystemKeyboard()) { renderSystemKeyboardPanel(renderer, x, y, w); return; }
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    const int spacing = 8, keyH = 50;
    const int keyW = std::max(36, std::min(64, (w - 9 * spacing) / 10));   // fits narrow screens
    const int kbRows = (int)currentRows.size();
    const int kbCols = 10;
    const int kbW = kbCols * keyW + (kbCols - 1) * spacing;
    const int kbH = kbRows * keyH + (kbRows - 1) * spacing;
    SDL_Rect panel{x - 16, y - 16, kbW + 32, kbH + 32};
    DrawShadow(renderer, panel, 20, 28, 160, 10);
    FillRoundedRect(renderer, panel, 20, Darken(t.cardBackground, 0.25f));
    StrokeRoundedRect(renderer, panel, 20, 1, WithAlpha(t.textPrimary, 22));
    TTF_Font* keyFont = GetFont(20, true);
    TTF_Font* specialFont = GetFont(14, true);
    for (int r = 0; r < kbRows; ++r) {
        const std::string& keys = currentRows[r];
        int numKeys = (int)keys.size();
        int rowWidth = numKeys * keyW + (numKeys - 1) * spacing;
        int rowStartX = x + (kbW - rowWidth) / 2;
        int rowY = y + r * (keyH + spacing);
        for (int c = 0; c < numKeys; ++c) {
            SDL_Rect key{rowStartX + c * (keyW + spacing), rowY, keyW, keyH};
            bool sel = (r == row && c == col);
            unsigned char code = keys[c];
            bool special = code == 0x08 || code == 0x1a || code == 0x18 || code == 0x19;
            std::string label;
            if (code == 0x08) label = "Delete";
            else if (code == 0x1a) label = "Done";
            else if (code == 0x18) label = (mode == Mode::Letters ? "Shift" : "ABC");
            else if (code == 0x19) label = (mode == Mode::Letters ? "?123" : "ABC");
            else label = std::string(1, keys[c]);
            SDL_Color fill = sel ? t.accentPrimary : (special ? Lighten(t.cardBackground, 0.02f) : Lighten(t.cardBackground, 0.10f));
            if (sel) DrawShadow(renderer, key, 10, 12, 140, 4);
            FillRoundedRect(renderer, key, 10, fill);
            SDL_Color fg = sel ? t.backgroundDark : (special ? t.textSecondary : t.textPrimary);
            if (code == ' ') {
                // space bar glyph
                SDL_Color g = sel ? t.backgroundDark : t.textSecondary;
                FillRoundedRect(renderer, SDL_Rect{key.x + keyW / 2 - 12, key.y + keyH / 2 + 4, 24, 3}, 1, g);
                FillRoundedRect(renderer, SDL_Rect{key.x + keyW / 2 - 12, key.y + keyH / 2 - 3, 3, 8}, 1, g);
                FillRoundedRect(renderer, SDL_Rect{key.x + keyW / 2 + 9, key.y + keyH / 2 - 3, 3, 8}, 1, g);
            } else {
                RenderTextCentered(renderer, special ? specialFont : keyFont, label, key.x + keyW / 2, key.y + keyH / 2, Color(fg));
            }
        }
    }
}

bool OnscreenKeyboard::handleInput(const SDL_Event& e, std::string& text, bool& showOnscreenKeyboard) {
    if (Platform::UseSystemKeyboard()) {
        switch (e.type) {
            case SDL_TEXTINPUT:
                text += e.text.text;
                return true;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                    case SDLK_BACKSPACE: popUtf8(text); return true;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_ESCAPE: case SDLK_AC_BACK:
                        closeSystemKeyboard(showOnscreenKeyboard);
                        return true;
                    default: return true;
                }
            case SDL_CONTROLLERBUTTONDOWN:
                if (e.cbutton.button == BUTTON_B) closeSystemKeyboard(showOnscreenKeyboard);
                else if (e.cbutton.button == BUTTON_A) { SDL_StopTextInput(); SDL_StartTextInput(); g_started = true; }   // show it again
                else if (e.cbutton.button == BUTTON_X) popUtf8(text);
                return true;
            default:
                return false;
        }
    }
    const auto& oskRows = currentRows;
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        // Close keyboard
        if (e.cbutton.button == BUTTON_B) {
            showOnscreenKeyboard = false;
            resetPosition();
            return true;
        }
        if (e.cbutton.button == BUTTON_DPAD_DOWN) {
            row = std::min(row + 1, (int)oskRows.size() - 1);
            int newNum = oskRows[row].size();
            if (col >= newNum) col = newNum - 1;
            return true;
        }
        if (e.cbutton.button == BUTTON_DPAD_UP) {
            row = std::max(row - 1, 0);
            int newNum = oskRows[row].size();
            if (col >= newNum) col = newNum - 1;
            return true;
        }
        if (e.cbutton.button == BUTTON_DPAD_LEFT) {
            col = std::max(col - 1, 0);
            return true;
        }
        if (e.cbutton.button == BUTTON_DPAD_RIGHT) {
            col = std::min(col + 1, (int)oskRows[row].size() - 1);
            return true;
        }
        if (e.cbutton.button == BUTTON_X) {
            if (!text.empty()) {
                text.pop_back();
            }
            return true;
        }
        // Open keyboard
        if (e.cbutton.button == BUTTON_A) {
            std::string key(1, oskRows[row][col]);
            if (key.size() == 1) {
                unsigned char code = key[0];
                if (code == 0x08) {
                    if (!text.empty()) {
                        text.pop_back();
                    }
                    return true;
                } // Backspace
                if (code == 0x1a) {
                    // Enter pressed: close keyboard, but allow reopening
                    showOnscreenKeyboard = false;
                    resetPosition();
                    return true;
                }
                if (code == 0x18) {
                    if (mode == Mode::Letters) {
                        setCaps(!caps);
                    } else {
                        setMode(Mode::Letters);
                    }
                    resetPosition();
                    return true;
                }
                if (code == 0x19) {
                    setMode(mode == Mode::Letters ? Mode::Special : Mode::Letters);
                    resetPosition();
                    return true;
                }
            }
            text += key;
            return true;
        }
    }
    return false;
}