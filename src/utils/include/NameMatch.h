#pragma once
// Matching typed search text against names (consoles, folders), forgiving
// about case, spaces and punctuation, and knowing common short forms:
//   "game boy", "gameboy", "Gameboy adv" -> Game Boy Advance
//   "snes" -> Super Nintendo Entertainment System (initials)
//   "n64"  -> Nintendo 64 (initials, numbers kept whole)
//   "gba"  -> anything whose key/folder (passed as another name) is GBA
#include <cctype>
#include <string>
#include <vector>

namespace NameMatch {

// Lowercase letters and digits only (bytes >= 0x80 kept, so other scripts still match).
inline std::string Fold(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 0x80) out += (char)c;
        else if (std::isalnum(c)) out += (char)std::tolower(c);
    }
    return out;
}

// First letter of each word; numbers whole: "Nintendo 64" -> "n64".
inline std::string Initials(const std::string& s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && !std::isalnum((unsigned char)s[i])) ++i;
        if (i >= s.size()) break;
        if (std::isdigit((unsigned char)s[i])) {
            while (i < s.size() && std::isdigit((unsigned char)s[i])) out += s[i++];
        } else {
            out += (char)std::tolower((unsigned char)s[i]);
            while (i < s.size() && std::isalnum((unsigned char)s[i]) && !std::isdigit((unsigned char)s[i])) ++i;
        }
    }
    return out;
}

// Every word of the query is found in one of the names (folded), or the whole
// query is the start of a name's initials. Empty query matches everything.
inline bool Matches(const std::string& query, const std::vector<std::string>& names) {
    std::vector<std::string> words;
    std::string cur;
    for (char c : query + " ") {
        if (c == ' ') { if (!cur.empty()) words.push_back(Fold(cur)); cur.clear(); }
        else cur += c;
    }
    std::vector<std::string> folded;
    for (auto& n : names) folded.push_back(Fold(n));
    std::string all;
    for (auto& f : folded) all += f + '\x01';
    bool any = false, everyWord = true;
    for (auto& w : words) {
        if (w.empty()) continue;
        any = true;
        if (all.find(w) == std::string::npos) everyWord = false;
    }
    if (!any || everyWord) return true;
    const std::string q = Fold(query);
    for (auto& n : names) {
        if (Initials(n).compare(0, q.size(), q) == 0) return true;
    }
    return false;
}

}  // namespace NameMatch
