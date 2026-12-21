#include "include/OnscreenKeyboard.h"
#include "../../platform/Platform.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/Theme.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "KeyboardMath.h"
#include "../../ui/InlineTrailerMath.h"
#include <cmath>
#include "../ControllerButtons.h"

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
bool g_panelDrawn = false;   // a system-keyboard panel was drawn this frame
bool g_started = false;      // we started text input and haven't stopped it
// Android's native text box (one at a time): open, its keyboard's owner, drawn this frame, where it is.
bool g_nativeOpen = false, g_nativeDrawn = false;
OnscreenKeyboard* g_nativeOwner = nullptr;
struct NativeSpot { int x, y, w, h, px; unsigned color; } g_nativeAt{0, 0, 0, 0, 0, 0};

unsigned argb(SDL_Color c) { return (unsigned)c.a << 24 | (unsigned)c.r << 16 | (unsigned)c.g << 8 | c.b; }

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
    // The native box (a search field) has its own keyboard and reports Back itself.
    if (!g_nativeOpen && !SDL_IsTextInputActive()) {
        if (g_started) { g_started = false; sendDone(); }   // dismissed by the system (Back)
        else { SDL_StartTextInput(); g_started = true; }
    }
    g_panelDrawn = true;
    // The two lines at the left, Done at the right (the lines ellipsized to leave it room).
    TTF_Font* tf = ui::Font(ui::Style::Body, Weight::SemiBold);
    TTF_Font* cf = ui::Font(ui::Style::Caption);
    const int pad = ui::space::s5, bh = ui::Kit().buttonH;
    const int textH = TextHeight(tf) + ui::space::s1 + TextHeight(cf);
    const SDL_Rect panel{x, y, w, 2 * pad + std::max(textH, bh)};
    FillRoundedRect(renderer, panel, ui::radius::lg, Darken(t.cardBackground, 0.25f));
    StrokeRoundedRect(renderer, panel, ui::radius::lg, 1, ui::PanelBorder());
    const int doneW = std::max(bh * 2, ui::ButtonWidth(ui::ButtonKind::Primary, 0, "Done"));
    const SDL_Rect done{panel.x + panel.w - pad - doneW, panel.y + (panel.h - bh) / 2, doneW, bh};
    const int tx = panel.x + pad, textW = std::max(0, done.x - ui::space::s4 - tx);
    const int ty = panel.y + (panel.h - textH) / 2;
    DrawText(renderer, tf, Ellipsize(tf, "Type with the Android keyboard", textW), tx, ty, t.textPrimary);
    DrawText(renderer, cf, Ellipsize(cf, "Keyboard hidden? Tap here to show it.", textW), tx, ty + TextHeight(tf) + ui::space::s1,
             t.textSecondary);
    ui::Button(renderer, done.x, done.y, ui::ButtonKind::Primary, 0, "Done", false, -1, -1, doneW);
    Touch::AddButton(panel, BUTTON_A);   // show the keyboard again
    Touch::AddButton(done, BUTTON_B);    // finish
}

namespace {
OnscreenKeyboard* g_drawing = nullptr;   // the keyboard drawn this frame
OnscreenKeyboard* g_shown = nullptr;     // the one drawn last frame: its keys are on screen
OnscreenKeyboard* g_text = nullptr;      // the one whose field's text was drawn with a caret (drawText)

// The space docked keyboards get: the content width, nearly the whole width on Portrait.
int dockedWidth() {
    const ui::LayoutInfo& L = ui::Layout();
    return L.cls == ui::SizeClass::Portrait ? UiUtils::SCREEN_W - 2 * ui::space::s2 : UiUtils::SCREEN_W - 2 * L.marginX;
}
}  // namespace

OnscreenKeyboard::~OnscreenKeyboard() {
    if (g_nativeOwner == this) { Platform::HideNativeTextField(); g_nativeOpen = false; g_nativeOwner = nullptr; }
    if (g_drawing == this) g_drawing = nullptr;
    if (g_shown == this) g_shown = nullptr;
    if (g_text == this) g_text = nullptr;
}

void OnscreenKeyboard::EndFrame() {
    // The field stopped typing (or its screen closed): the native box goes.
    if (g_nativeOpen && !g_nativeDrawn) { Platform::HideNativeTextField(); g_nativeOpen = false; g_nativeOwner = nullptr; }
    g_nativeDrawn = false;
    if (!g_panelDrawn && SDL_IsTextInputActive()) SDL_StopTextInput();
    if (!g_panelDrawn) g_started = false;
    g_panelDrawn = false;
    g_shown = g_drawing;
    g_drawing = nullptr;
}

int OnscreenKeyboard::Height(int w) { return ui::KeyboardFor(ui::Layout().cls, w).height; }

bool OnscreenKeyboard::KeysShown() {
    return KeyboardMath::ShowKeys(Platform::UseSystemKeyboard(), Platform::IsDesktopWindow(), FirstController() != nullptr);
}

SDL_Rect OnscreenKeyboard::Docked() {
    const int w = dockedWidth();
    const int h = Platform::IsDesktopWindow() && !KeysShown() ? 0 : Height(w);
    return SDL_Rect{(UiUtils::SCREEN_W - w) / 2, UiUtils::SCREEN_H - ui::Layout().footerH - h - ui::space::s2, w, h};
}

bool OnscreenKeyboard::HandleTap(int id) {
    if (id == KeyboardMath::kTapText) {   // the field being typed into: the caret goes where it was tapped
        if (g_text) g_text->placeCaret(Touch::LastTap().x);
        if (Platform::UseSystemKeyboard() && !g_nativeOpen && !SDL_IsTextInputActive()) { SDL_StartTextInput(); g_started = true; }
        return true;
    }
    int r = 0, c = 0;
    if (!KeyboardMath::FromTapId(id, r, c)) return false;
    OnscreenKeyboard* k = g_shown;
    if (!k) return true;
    if (r >= (int)k->currentRows.size() || c >= (int)k->currentRows[r].size()) return true;
    k->row = r;
    k->col = c;
    // Then A, as from the controller (synthetic: it doesn't leave touch mode).
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    ev.cbutton.button = BUTTON_A;
    ev.cbutton.state = SDL_PRESSED;
    ev.cbutton.timestamp = SDL_GetTicks();
    ev.cbutton.which = -1;
    SDL_PushEvent(&ev);
    return true;
}

std::vector<UiUtils::Hint> OnscreenKeyboard::TypingHints(const std::string& done, const std::vector<UiUtils::Hint>& extra, bool dpad) {
    std::vector<std::pair<std::string, std::string>> more;
    for (const auto& h : extra) more.push_back({h.button, h.label});
    std::vector<UiUtils::Hint> hints;
    if (Platform::IsDesktopWindow() && !KeysShown()) {   // typed on the PC's keyboard: only how to finish
        hints = extra;
        hints.push_back({"B", done});
        return hints;
    }
    for (const auto& h : KeyboardMath::TypingHints(Platform::UseSystemKeyboard(), done, more, dpad)) hints.push_back({h.first, h.second});
    return hints;
}

void OnscreenKeyboard::render(SDL_Renderer* renderer, int x, int y, int w) {
    if (Platform::UseSystemKeyboard()) { renderSystemKeyboardPanel(renderer, x, y, w); return; }
    if (KeyboardMath::TypesKeys(false, Platform::IsDesktopWindow())) {   // a PC: its keyboard types while this is up
        if (!SDL_IsTextInputActive()) SDL_StartTextInput();
        g_panelDrawn = true;
        if (!KeysShown()) return;
    }
    using namespace UiUtils;
    g_drawing = this;
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::KeyboardMetrics k = ui::KeyboardFor(ui::Layout().cls, w);
    const SDL_Rect panel{x + std::max(0, (w - k.width) / 2), y, k.width, k.height};
    DrawShadow(renderer, panel, ui::radius::lg, 28, 160, 10);
    FillRoundedRect(renderer, panel, ui::radius::lg, Darken(t.cardBackground, 0.25f));
    StrokeRoundedRect(renderer, panel, ui::radius::lg, 1, ui::PanelBorder());
    TTF_Font* keyFont = ui::Font(ui::Style::Subheading, Weight::SemiBold);
    TTF_Font* specialFont = ui::Font(ui::Style::Label);
    const int rad = std::min(ui::radius::sm, k.keyH / 4);
    const int icon = k.keyH * 11 / 20;
    const bool cursor = !TouchMode();   // a finger needs no cursor
    for (int r = 0; r < (int)currentRows.size(); ++r) {
        const std::string& keys = currentRows[r];
        const int numKeys = (int)keys.size();
        const int rowWidth = numKeys * k.keyW + (numKeys - 1) * k.gap;
        const int rowStartX = panel.x + k.pad + (k.width - 2 * k.pad - rowWidth) / 2;
        const int rowY = panel.y + k.pad + r * (k.keyH + k.gap);
        for (int c = 0; c < numKeys; ++c) {
            const unsigned char code = keys[c];
            // A run of spaces is one wide key (the cursor on any of them lights it).
            int last = c;
            if (code == ' ') while (last + 1 < numKeys && keys[last + 1] == ' ') ++last;
            const SDL_Rect key{rowStartX + c * (k.keyW + k.gap), rowY, (last - c + 1) * (k.keyW + k.gap) - k.gap, k.keyH};
            const bool sel = cursor && r == row && col >= c && col <= last;
            const bool special = code == 0x08 || code == 0x1a || code == 0x18 || code == 0x19;
            const SDL_Color fill = sel ? t.accentPrimary : (special ? Lighten(t.cardBackground, 0.02f) : Lighten(t.cardBackground, 0.10f));
            if (sel) DrawShadow(renderer, key, rad, 12, 140, 4);
            FillRoundedRect(renderer, key, rad, fill);
            const SDL_Color fg = sel ? t.backgroundDark : (special ? t.textSecondary : t.textPrimary);
            const int cx = key.x + key.w / 2, cy = key.y + key.h / 2;
            if (code == ' ') DrawIcon(renderer, 0xe256, cx, cy, icon, sel ? t.backgroundDark : t.textSecondary);   // space_bar
            else if (code == 0x08) DrawIcon(renderer, 0xe14a, cx, cy, icon, fg);                                  // backspace
            else if (code == 0x1a) DrawIcon(renderer, Icon::Check, cx, cy, icon, sel ? t.backgroundDark : t.accentPrimary);
            else if (code == 0x18 && mode == Mode::Letters)                                                        // shift
                DrawIcon(renderer, 0xe5d8, cx, cy, icon, caps && !sel ? t.accentPrimary : fg);
            else if (special) RenderTextCentered(renderer, specialFont, code == 0x18 || mode == Mode::Special ? "ABC" : "?123", cx, cy, Color(fg));
            else RenderTextCentered(renderer, keyFont, std::string(1, keys[c]), cx, cy, Color(fg));
            Touch::AddItem(key, KeyboardMath::TapId(r, c));
            c = last;
        }
    }
}

void OnscreenKeyboard::type(std::string& text, const std::string& s) {
    caret_ = KeyboardMath::InsertAt(text, caret_, s);
}

void OnscreenKeyboard::erase(std::string& text) { caret_ = KeyboardMath::EraseBefore(text, caret_); }

void OnscreenKeyboard::moveCaret(const std::string& text, SDL_Keycode key) {
    if (!caretMoves_) return;   // a field that doesn't draw the caret where it is: it stays at the end
    caret_ = KeyboardMath::ClampCaret(text, caret_);
    if (key == SDLK_LEFT) caret_ = KeyboardMath::CaretLeft(text, caret_);
    else if (key == SDLK_RIGHT) caret_ = KeyboardMath::CaretRight(text, caret_);
    else if (key == SDLK_HOME) caret_ = 0;
    else caret_ = text.size();
}

int OnscreenKeyboard::drawText(SDL_Renderer* r, TTF_Font* font, const std::string& text, SDL_Rect area, SDL_Color color,
                               bool editing, const std::string& hint, SDL_Color hintColor) {
    using namespace UiUtils;
    if (editing && Platform::HasNativeTextField() && drawNativeField(r, font, text, area, color, hint, hintColor))
        return std::min(TextWidth(font, text), area.w);
    caretMoves_ = true;
    caret_ = KeyboardMath::ClampCaret(text, caret_);
    // Each caret position's x in the text: for the scroll, and for taps.
    edges_.assign(1, 0);
    offsets_.assign(1, 0);
    size_t ci = 0;
    for (size_t i = 0; i < text.size();) {
        i = KeyboardMath::CaretRight(text, i);
        edges_.push_back(TextWidth(font, text.substr(0, i)));
        offsets_.push_back(i);
        if (i == caret_) ci = offsets_.size() - 1;
    }
    const int textW = edges_.back(), caretX = edges_[ci];
    const int viewW = std::max(1, area.w - 4);   // room for the caret at the very end
    scroll_ = editing ? KeyboardMath::ScrollToShow(scroll_, caretX, textW, viewW) : 0;
    textArea_ = area;
    const int ty = area.y + (area.h - TextHeight(font)) / 2;
    if (editing || textW <= area.w) {
        SDL_Rect clip{area.x, area.y, area.w, area.h};
        SDL_RenderSetClipRect(r, &clip);
        DrawText(r, font, text, area.x - scroll_, ty, color);
        SDL_RenderSetClipRect(r, nullptr);
    } else {
        DrawText(r, font, Ellipsize(font, text, area.w), area.x, ty, color);   // not typing: "Long title…"
    }
    if (editing) {
        if ((SDL_GetTicks() / 500) % 2 == 0)
            FillRoundedRect(r, SDL_Rect{area.x + caretX - scroll_ + 1, area.y + area.h / 5, 2, area.h - 2 * (area.h / 5)}, 0,
                            Theme::getInstance().colors().accentPrimary);
        g_text = this;
        Touch::AddItem(area, KeyboardMath::kTapText);   // a tap puts the caret there
    }
    return std::min(textW, area.w);
}

bool OnscreenKeyboard::NativeHint(bool editing) { return editing && Platform::HasNativeTextField(); }

bool OnscreenKeyboard::drawNativeField(SDL_Renderer* r, TTF_Font* font, const std::string& text, SDL_Rect area, SDL_Color color,
                                       const std::string& hint, SDL_Color hintColor) {
    int outW = 0, outH = 0, logW = 0, logH = 0;
    if (SDL_GetRendererOutputSize(r, &outW, &outH) != 0) return false;
    SDL_RenderGetLogicalSize(r, &logW, &logH);
    if (logW <= 0 || logH <= 0) { logW = outW; logH = outH; }
    // The field in real pixels (screens draw below the desktop top bar, 0 on Android), and the
    // text's size: the font's line height is about 1.3 em.
    const ui::PxRect px = ui::UnitRectToPixels({area.x, area.y + ui::Layout().topBarH, area.w, area.h}, outW, outH, logW, logH);
    const int textPx = (int)std::lround(UiUtils::TextHeight(font) * ui::UnitScale(outW, outH, logW, logH) / 1.3f);
    const bool opening = !g_nativeOpen || g_nativeOwner != this;
    const bool setText = opening || text != nativeText_;   // ours changed it (X deletes, a screen clears it)
    const NativeSpot at{px.x, px.y, px.w, px.h, textPx, argb(color)};
    const bool moved = at.x != g_nativeAt.x || at.y != g_nativeAt.y || at.w != g_nativeAt.w || at.h != g_nativeAt.h ||
                       at.px != g_nativeAt.px || at.color != g_nativeAt.color;
    if (opening || setText || moved) {
        if (opening && SDL_IsTextInputActive()) SDL_StopTextInput();   // the box brings its own keyboard
        g_started = false;
        Platform::ShowNativeTextField(px.x, px.y, px.w, px.h, text, setText, textPx, argb(color),
                                      argb(Theme::getInstance().colors().accentPrimary), hint, argb(hintColor));
        g_nativeAt = at;
        if (setText) nativeText_ = text;
    }
    g_nativeOpen = true;
    g_nativeOwner = this;
    g_nativeDrawn = true;
    textArea_ = area;
    caret_ = std::string::npos;
    return true;
}

void OnscreenKeyboard::placeCaret(int x) {
    if (edges_.empty()) return;
    caret_ = offsets_[KeyboardMath::NearestEdge(edges_, x - textArea_.x + scroll_)];
}

void OnscreenKeyboard::moveAcross(int delta) { col = KeyboardMath::MoveAcross(currentRows[row], col, delta); }

bool OnscreenKeyboard::handleInput(const SDL_Event& e, std::string& text, bool& showOnscreenKeyboard) {
    if (Platform::UseSystemKeyboard()) {
        const unsigned nativeEvent = Platform::NativeTextEvent();
        if (nativeEvent != 0 && e.type == nativeEvent) {   // the native box: its text changed, or it's done
            if (g_nativeOwner != this) return true;
            if (e.user.code == Platform::kNativeTextChanged) {
                text = nativeText_ = Platform::TakeNativeText();
                caret_ = std::string::npos;
            } else {
                closeSystemKeyboard(showOnscreenKeyboard);
            }
            return true;
        }
        switch (e.type) {
            case SDL_TEXTINPUT:
                type(text, e.text.text);
                return true;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                    case SDLK_BACKSPACE: erase(text); return true;
                    case SDLK_LEFT: case SDLK_RIGHT: case SDLK_HOME: case SDLK_END: moveCaret(text, e.key.keysym.sym); return true;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_ESCAPE: case SDLK_AC_BACK:
                        closeSystemKeyboard(showOnscreenKeyboard);
                        return true;
                    default: return true;
                }
            case SDL_CONTROLLERBUTTONDOWN:
                if (e.cbutton.button == BUTTON_B) closeSystemKeyboard(showOnscreenKeyboard);
                else if (e.cbutton.button == BUTTON_A) {   // show it again
                    if (g_nativeOpen) Platform::FocusNativeTextField();
                    else { SDL_StopTextInput(); SDL_StartTextInput(); g_started = true; }
                }
                else if (e.cbutton.button == BUTTON_X) erase(text);
                else if (e.cbutton.button == BUTTON_DPAD_LEFT) moveCaret(text, SDLK_LEFT);    // a swipe on the screen
                else if (e.cbutton.button == BUTTON_DPAD_RIGHT) moveCaret(text, SDLK_RIGHT);
                return true;
            default:
                return false;
        }
    }
    if (KeyboardMath::TypesKeys(false, Platform::IsDesktopWindow())) {
        // A PC's keyboard: letters arrive as text, Backspace deletes, Enter / Esc finish, Ctrl+V pastes.
        switch (e.type) {
            case SDL_TEXTINPUT:
                type(text, e.text.text);
                return true;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                    case SDLK_BACKSPACE: erase(text); return true;
                    case SDLK_LEFT: case SDLK_RIGHT: case SDLK_HOME: case SDLK_END: moveCaret(text, e.key.keysym.sym); return true;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_ESCAPE:
                        showOnscreenKeyboard = false;
                        resetPosition();
                        return true;
                    case SDLK_v:
                        if ((e.key.keysym.mod & KMOD_CTRL) && SDL_HasClipboardText()) {
                            if (char* clip = SDL_GetClipboardText()) {
                                std::string pasted;
                                for (const char* c = clip; *c; ++c) if (*c != '\n' && *c != '\r') pasted += *c;
                                type(text, pasted);
                                SDL_free(clip);
                            }
                        }
                        return true;
                    default: return true;
                }
            case SDL_KEYUP: return true;
            default: break;
        }
        if (!KeysShown()) {   // no keys on screen: a controller's B still finishes
            if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == BUTTON_B) {
                showOnscreenKeyboard = false;
                resetPosition();
            }
            return e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP;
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
            moveAcross(-1);
            return true;
        }
        if (e.cbutton.button == BUTTON_DPAD_RIGHT) {
            moveAcross(1);
            return true;
        }
        if (e.cbutton.button == BUTTON_X) {
            erase(text);
            return true;
        }
        // Open keyboard
        if (e.cbutton.button == BUTTON_A) {
            std::string key(1, oskRows[row][col]);
            if (key.size() == 1) {
                unsigned char code = key[0];
                if (code == 0x08) {
                    erase(text);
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
            type(text, key);
            return true;
        }
    }
    return false;
}