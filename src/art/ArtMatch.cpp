#include "ArtMatch.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <tuple>

namespace Art {
namespace {

// UTF-8 Latin-1 Supplement letters (U+00C0..U+00FF) -> ASCII.
const char* foldLatin1(unsigned char second) {
    static const char* const table[64] = {
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",   // C0-CF
        "d", "n", "o", "o", "o", "o", "o", "", "o", "u", "u", "u", "u", "y", "th", "ss",   // D0-DF
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",   // E0-EF
        "d", "n", "o", "o", "o", "o", "o", "", "o", "u", "u", "u", "u", "y", "th", "y"};   // F0-FF
    return second >= 0x80 && second <= 0xBF ? table[second - 0x80] : "";
}

// ASCII, lower-case; accents folded, other non-ASCII dropped.
std::string asciiLower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { out += (char)std::tolower(c); continue; }
        if (c == 0xC3 && i + 1 < s.size()) { out += foldLatin1((unsigned char)s[i + 1]); ++i; continue; }
        if (c == 0xC5 && i + 1 < s.size()) {   // Latin Extended-A: the common ones
            unsigned char d = (unsigned char)s[i + 1];
            if (d == 0x8D || d == 0x8C) out += "o";        // ō Ō
            else if (d == 0x93 || d == 0x92) out += "oe";  // œ Œ
            else if (d == 0xAB || d == 0xAA) out += "u";   // ū Ū
            else if (d == 0xA1 || d == 0xA0) out += "s";   // š Š
            ++i;
            continue;
        }
        // other multi-byte characters: skip their continuation bytes
        while (i + 1 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80) ++i;
    }
    return out;
}

bool isDigits(const std::string& w, size_t from = 0) {
    if (from >= w.size()) return false;
    for (size_t i = from; i < w.size(); ++i) if (!std::isdigit((unsigned char)w[i])) return false;
    return true;
}

// "disc1", "cd2", "disc1of2"
bool isDiscWord(const std::string& w) {
    for (const char* p : {"disc", "disk", "cd"}) {
        size_t n = std::strlen(p);
        if (w.compare(0, n, p) != 0 || w.size() == n) continue;
        std::string rest = w.substr(n);
        size_t of = rest.find("of");
        if (of == std::string::npos) return isDigits(rest);
        return of > 0 && isDigits(rest.substr(0, of)) && isDigits(rest, of + 2);
    }
    return false;
}

const char* romanToNumber(const std::string& w) {
    static const char* const romans[] = {"ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x", "xi", "xii", "xiii"};
    static const char* const numbers[] = {"2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13"};
    for (size_t i = 0; i < sizeof(romans) / sizeof(romans[0]); ++i)
        if (w == romans[i]) return numbers[i];
    return nullptr;
}

bool isConsoleWord(const std::string& w) {
    static const char* const words[] = {"gba", "snes", "nes", "32x", "psx", "ps1", "genesis", "md", "sfc", "fc", "n64", "nds", "ds", "gb", "gbc"};
    for (const char* x : words) if (w == x) return true;
    return false;
}

std::vector<std::string> tagsOf(const std::string& name) {   // contents of (...) and [...]
    std::vector<std::string> tags;
    for (size_t i = 0; i < name.size(); ++i) {
        char open = name[i];
        if (open != '(' && open != '[') continue;
        size_t close = name.find(open == '(' ? ')' : ']', i + 1);
        if (close == std::string::npos) break;
        tags.push_back(asciiLower(name.substr(i + 1, close - i - 1)));
        i = close;
    }
    return tags;
}

}  // namespace

std::string Key(const std::string& title) {
    std::string t = asciiLower(title);
    // Drop (...) and [...]
    std::string s;
    int depth = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '(' || c == '[') { ++depth; s += ' '; continue; }
        if ((c == ')' || c == ']') && depth > 0) { --depth; s += ' '; continue; }
        if (depth != 0) continue;
        if (c != '_') { s += c; continue; }
        // libretro file names write "&" as "_": "Mario _ Luigi" is "Mario & Luigi".
        const bool alone = (i == 0 || t[i - 1] == ' ') && (i + 1 == t.size() || t[i + 1] == ' ');
        s += alone ? '&' : ' ';
    }
    // ", the" anywhere ("Legend of Zelda, The - ...")
    for (size_t p; (p = s.find(", the")) != std::string::npos;) {
        size_t end = p + 5;
        if (end < s.size() && std::isalnum((unsigned char)s[end])) { s[p] = ' '; continue; }   // ", theater"
        s.replace(p, 5, " ");
    }
    // Words ("&" is a word of its own: "and")
    std::vector<std::string> words;
    std::string w;
    auto flush = [&] { if (!w.empty()) { words.push_back(w); w.clear(); } };
    for (char c : s) {
        if (std::isalnum((unsigned char)c)) w += c;
        else { flush(); if (c == '&') words.push_back("and"); }
    }
    flush();
    // "Disc 1", "Disc #1", "CD 2 of 3", "disc1of2"
    std::vector<std::string> kept;
    for (size_t i = 0; i < words.size(); ++i) {
        const std::string& x = words[i];
        if (isDiscWord(x)) continue;
        if ((x == "disc" || x == "disk" || x == "cd") && i + 1 < words.size() && isDigits(words[i + 1])) {
            ++i;
            if (i + 2 < words.size() && words[i + 1] == "of" && isDigits(words[i + 2])) i += 2;
            continue;
        }
        kept.push_back(x);
    }
    if (!kept.empty() && kept.front() == "the" && kept.size() > 1) kept.erase(kept.begin());
    for (auto& x : kept) if (const char* n = romanToNumber(x)) x = n;
    if (kept.size() > 1 && isConsoleWord(kept.back())) kept.pop_back();
    std::string key;
    for (const auto& x : kept) key += x;
    return key;
}

std::string BeforeSubtitle(const std::string& title) {
    size_t best = std::string::npos;
    for (const char* sep : {" - ", " \xE2\x80\x93 ", " \xE2\x80\x94 ", ": "}) {
        size_t p = title.find(sep);
        if (p != std::string::npos && p > 0 && (best == std::string::npos || p < best)) best = p;
    }
    if (best == std::string::npos) return "";
    std::string left = title.substr(0, best);
    while (!left.empty() && left.back() == ' ') left.pop_back();
    return left;
}

bool IsRetail(const std::string& libretroName) {
    static const char* const bad[] = {"beta", "proto", "demo", "sample", "kiosk", "pirate", "unl", "hack",
                                      "dpad", "translat", "aftermarket", "homebrew", "patch"};
    for (const auto& tag : tagsOf(libretroName))
        for (const char* b : bad)
            if (tag.compare(0, std::strlen(b), b) == 0) return false;
    return true;
}

int RegionRank(const std::string& libretroName) {
    int best = 4;
    for (const auto& tag : tagsOf(libretroName)) {
        if (tag.find("usa") != std::string::npos) best = std::min(best, 0);
        else if (tag.find("world") != std::string::npos) best = std::min(best, 1);
        else if (tag.find("europe") != std::string::npos) best = std::min(best, 2);
        else if (tag.find("japan") != std::string::npos) best = std::min(best, 3);
    }
    return best;
}

std::map<std::string, std::string> ChooseCovers(const std::vector<std::string>& libretroNames) {
    std::map<std::string, std::string> chosen;
    for (const auto& name : libretroNames) {
        if (!IsRetail(name)) continue;
        std::string k = Key(name);
        if (k.empty()) continue;
        auto it = chosen.find(k);
        if (it == chosen.end()) { chosen[k] = name; continue; }
        const std::string& cur = it->second;
        if (std::make_tuple(RegionRank(name), name.size(), name) < std::make_tuple(RegionRank(cur), cur.size(), cur))
            it->second = name;
    }
    return chosen;
}

std::string CoverFileName(const std::string& libretroName) {
    std::string out = libretroName;
    for (char& c : out)
        if (std::strchr("/\\:*?\"<>|&", c) && c) c = '_';
    return out + ".webp";
}

bool Index::Load(const std::string& tsvPath) {
    std::ifstream in(tsvPath);
    if (!in) return false;
    files_.clear();
    keyVersion_ = 0;
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first && line.compare(0, 12, "#plunder-art") == 0) {
            size_t tab = line.rfind('\t');
            if (tab != std::string::npos) keyVersion_ = std::atoi(line.c_str() + tab + 1);
            first = false;
            continue;
        }
        first = false;
        size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0) continue;
        files_[line.substr(0, tab)] = line.substr(tab + 1);
    }
    return true;
}

std::string Index::Find(const std::string& title) const {
    const std::string k = Key(title);
    if (k.empty()) return "";
    auto it = files_.find(k);
    if (it != files_.end()) return it->second;
    const std::string before = BeforeSubtitle(title);
    if (before.empty()) return "";
    const std::string k2 = Key(before);
    if (k2.empty() || k2 == k) return "";
    it = files_.find(k2);
    return it != files_.end() ? it->second : "";
}

}  // namespace Art
