#pragma once
// The on-screen keyboard's pure parts: its keys' touch ids and the cursor's moves along a row.
#include <string>
#include <utility>
#include <vector>

namespace KeyboardMath {

// Touch ids from kTapKeys up are keys: kTapKeys + row * kMaxCols + col (rows < kMaxRows).
constexpr int kTapKeys = 0x7F000000;
constexpr int kMaxCols = 32, kMaxRows = 8;
// kTapText: the text of the field being typed into (a tap there moves the caret).
constexpr int kTapText = kTapKeys - 1;
int TapId(int row, int col);
// The key a touch id is: false when it isn't one.
bool FromTapId(int id, int& row, int& col);

// The cursor's column after Left (delta < 0) or Right (delta > 0) along a row of keys. A run of
// spaces is one wide key: Right from it goes past its end, Left onto it lands at its start and
// Left from it goes past its start. At either end of the row it stays.
int MoveAcross(const std::string& keys, int col, int delta);

// A text field's caret: a byte offset into the text, always at the start of a UTF-8 character
// (npos: the end). ClampCaret puts any offset on such a boundary within the text.
size_t ClampCaret(const std::string& text, size_t caret);
size_t CaretLeft(const std::string& text, size_t caret);    // one character back (stays at 0)
size_t CaretRight(const std::string& text, size_t caret);   // one character on (stays at the end)
// Types `s` at the caret: the caret after it.
size_t InsertAt(std::string& text, size_t caret, const std::string& s);
// Deletes the character before the caret (Backspace): the caret after it.
size_t EraseBefore(std::string& text, size_t caret);
// A field `viewW` wide showing a text `textW` wide from `scroll`: the scroll that keeps the caret
// (at caretX in the text) in view, moving as little as it can, between 0 and textW - viewW.
int ScrollToShow(int scroll, int caretX, int textW, int viewW);
// The caret position whose x (edges, ascending, one per position) is nearest x.
size_t NearestEdge(const std::vector<int>& edges, int x);

// Whether the on-screen keys show: not with a system keyboard (Android), and on a PC
// (desktop) only while a controller is connected; elsewhere always.
bool ShowKeys(bool systemKeyboard, bool desktop, bool controllerConnected);
// Whether a real keyboard's keys type into the field (a system keyboard, or a PC's own).
bool TypesKeys(bool systemKeyboard, bool desktop);

// The footer's hints (button, label) while a field is typed into. The on-screen keys: DPAD Move
// (with `dpad`), A Type, X Delete, `extra`, B `done`. The system keyboard (Android) types itself:
// A brings it back ("Keyboard"), `extra`, B `done`.
std::vector<std::pair<std::string, std::string>> TypingHints(bool systemKeyboard, const std::string& done,
                                                             const std::vector<std::pair<std::string, std::string>>& extra = {},
                                                             bool dpad = true);

}  // namespace KeyboardMath
