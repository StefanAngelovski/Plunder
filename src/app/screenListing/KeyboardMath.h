#pragma once
// The on-screen keyboard's pure parts: its keys' touch ids and the cursor's moves along a row.
#include <string>
#include <utility>
#include <vector>

namespace KeyboardMath {

// Touch ids from kTapKeys up are keys: kTapKeys + row * kMaxCols + col (rows < kMaxRows).
constexpr int kTapKeys = 0x7F000000;
constexpr int kMaxCols = 32, kMaxRows = 8;
int TapId(int row, int col);
// The key a touch id is: false when it isn't one.
bool FromTapId(int id, int& row, int& col);

// The cursor's column after Left (delta < 0) or Right (delta > 0) along a row of keys. A run of
// spaces is one wide key: Right from it goes past its end, Left onto it lands at its start and
// Left from it goes past its start. At either end of the row it stays.
int MoveAcross(const std::string& keys, int col, int delta);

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
