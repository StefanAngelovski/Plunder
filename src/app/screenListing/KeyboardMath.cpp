#include "KeyboardMath.h"
#include <algorithm>
#include <cstdlib>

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

std::vector<std::pair<std::string, std::string>> TypingHints(bool systemKeyboard, const std::string& done,
                                                             const std::vector<std::pair<std::string, std::string>>& extra, bool dpad) {
    std::vector<std::pair<std::string, std::string>> h;
    if (systemKeyboard) {
        h.push_back({"A", "Keyboard"});
    } else {
        if (dpad) h.push_back({"DPAD", "Move"});
        h.push_back({"A", "Type"});
        h.push_back({"X", "Delete"});
    }
    h.insert(h.end(), extra.begin(), extra.end());
    h.push_back({"B", done});
    return h;
}

bool ShowKeys(bool systemKeyboard, bool desktop, bool controllerConnected) {
    return !systemKeyboard && (!desktop || controllerConnected);
}

bool TypesKeys(bool systemKeyboard, bool desktop) { return systemKeyboard || desktop; }

size_t ClampCaret(const std::string& text, size_t caret) {
    if (caret > text.size()) return text.size();
    while (caret > 0 && caret < text.size() && ((unsigned char)text[caret] & 0xC0) == 0x80) --caret;
    return caret;
}

size_t CaretLeft(const std::string& text, size_t caret) {
    caret = ClampCaret(text, caret);
    if (caret == 0) return 0;
    return ClampCaret(text, caret - 1);
}

size_t CaretRight(const std::string& text, size_t caret) {
    caret = ClampCaret(text, caret);
    if (caret >= text.size()) return text.size();
    ++caret;
    while (caret < text.size() && ((unsigned char)text[caret] & 0xC0) == 0x80) ++caret;
    return caret;
}

size_t InsertAt(std::string& text, size_t caret, const std::string& s) {
    caret = ClampCaret(text, caret);
    text.insert(caret, s);
    return caret + s.size();
}

size_t EraseBefore(std::string& text, size_t caret) {
    caret = ClampCaret(text, caret);
    const size_t from = CaretLeft(text, caret);
    text.erase(from, caret - from);
    return from;
}

int ScrollToShow(int scroll, int caretX, int textW, int viewW) {
    if (caretX < scroll) scroll = caretX;
    else if (caretX > scroll + viewW) scroll = caretX - viewW;
    return std::max(0, std::min(scroll, textW - viewW));
}

size_t NearestEdge(const std::vector<int>& edges, int x) {
    size_t best = 0;
    for (size_t i = 1; i < edges.size(); ++i)
        if (std::abs(edges[i] - x) < std::abs(edges[best] - x)) best = i;
    return best;
}

}  // namespace KeyboardMath
