#include "KeyboardMath.h"
#include <algorithm>

namespace KeyboardMath {

int TapId(int row, int col) { return kTapKeys + row * kMaxCols + col; }

bool FromTapId(int id, int& row, int& col) {
    if (id < kTapKeys) return false;
    const int t = id - kTapKeys;
    if (t / kMaxCols >= kMaxRows) return false;
    row = t / kMaxCols;
    col = t % kMaxCols;
    return true;
}

int MoveAcross(const std::string& keys, int col, int delta) {
    const int n = (int)keys.size();
    if (n == 0 || delta == 0) return col;
    col = std::max(0, std::min(col, n - 1));
    if (delta > 0) {
        int c = col;
        while (keys[c] == ' ' && c + 1 < n && keys[c + 1] == ' ') ++c;   // to the end of the space bar
        return std::min(c + 1, n - 1);
    }
    int c = std::max(col - 1, 0);
    while (c > 0 && keys[c] == ' ' && keys[c - 1] == ' ') --c;           // to the start of the space bar
    if (keys[col] == ' ' && keys[c] == ' ')                              // was on it: past it
        while (c > 0 && keys[c] == ' ') --c;
    return c;
}

}  // namespace KeyboardMath
