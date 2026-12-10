#include "Sources.h"

#include <cctype>

#include "../art/ArtMatch.h"

namespace Sources {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// The words inside (...) and [...] groups, split at commas.
std::vector<std::string> tags(const std::string& title) {
    std::vector<std::string> out;
    std::string cur;
    int depth = 0;
    for (char c : title) {
        if (c == '(' || c == '[') { if (depth++ == 0) cur.clear(); continue; }
        if ((c == ')' || c == ']') && depth > 0) {
            if (--depth == 0) { out.push_back(cur); cur.clear(); }
            continue;
        }
        if (depth == 0) continue;
        if (c == ',') { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    for (auto& t : out) {
        size_t a = t.find_first_not_of(' '), b = t.find_last_not_of(' ');
        t = a == std::string::npos ? "" : lower(t.substr(a, b - a + 1));
    }
    return out;
}

// "Disc 1", "Disc #2", "CD2", "Disk 1 of 2", "Side B", "Tape 1", "Part 2": one piece of a game.
bool partOfGame(const std::string& title) {
    const std::string t = lower(title);
    static const char* words[] = {"disc", "disk", "cd", "side", "tape", "part"};
    for (const char* w : words) {
        const size_t n = std::string(w).size();
        for (size_t p = t.find(w); p != std::string::npos; p = t.find(w, p + 1)) {
            if (p > 0 && std::isalnum((unsigned char)t[p - 1])) continue;   // "discovery", "Hard Drivin'"
            size_t q = p + n;
            while (q < t.size() && (t[q] == ' ' || t[q] == '#' || t[q] == '-' || t[q] == '_')) ++q;
            if (q >= t.size()) continue;
            const char c = t[q];
            const bool numberOrSide = std::isdigit((unsigned char)c) ||
                                      ((c == 'a' || c == 'b' || c == 'c' || c == 'd') && (q + 1 == t.size() || !std::isalnum((unsigned char)t[q + 1])));
            if (numberOrSide && (std::string(w) != "part" || std::isdigit((unsigned char)c))) return true;
        }
    }
    return false;
}

// GoodTools flags in [...]: [T+Fre] / [T-Spa] translations, [h1] hacks, [b1] bad dumps,
// [o1] overdumps, [p1] pirates, [f1] fixes, [t1] trainers. ([!] and [a1] are fine.)
bool goodToolsFlag(const std::string& title) {
    for (size_t p = title.find('['); p != std::string::npos; p = title.find('[', p + 1)) {
        if (p + 1 >= title.size()) break;
        const char c = (char)std::tolower((unsigned char)title[p + 1]);
        const char n = p + 2 < title.size() ? title[p + 2] : ']';
        if (c == 't' && (n == '+' || n == '-' || std::isdigit((unsigned char)n))) return true;
        if ((c == 'h' || c == 'b' || c == 'o' || c == 'p' || c == 'f') && (std::isdigit((unsigned char)n) || n == ']')) return true;
    }
    return false;
}

// Home computers: TOSEC-style lists have many different games with one name.
bool homeComputer(const std::string& consoleKey) {
    static const char* keys[] = {"ZXS", "ZX81", "C64", "VIC20", "PLUS4", "CPET", "CPC", "AMIGA", "ATARIST", "ATARI800",
                                 "MSX", "MSX2", "DOS", "PC", "X68000", "BBC", "ELECTRON", "ATOM", "ORIC", "APPLE2",
                                 "APPLE2GS", "TI99", "COCO", "THOMSON", "SAMCOUPE", "ENTERPRISE", "FM7", "LASER310",
                                 "CAMPLYNX", "ARCHIMEDES", "SCUMMVM"};
    for (const char* k : keys) if (consoleKey == k) return true;
    return false;
}

bool standaloneX(const std::string& title) {
    const std::string t = lower(title);
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] != 'x') continue;
        const bool before = i == 0 || !std::isalnum((unsigned char)t[i - 1]);
        const bool after = i + 1 == t.size() || !std::isalnum((unsigned char)t[i + 1]);
        if (before && after) return true;
    }
    return false;
}
}  // namespace

std::string RegionOf(const std::string& title) {
    for (const auto& t : tags(title)) {
        if (t == "usa" || t == "us" || t == "u") return "USA";
        if (t == "world" || t == "w") return "World";
        if (t == "europe" || t == "eu" || t == "e" || t == "uk" || t == "eur") return "Europe";
        if (t == "japan" || t == "jp" || t == "j" || t == "jpn") return "Japan";
    }
    return "";
}

std::string MergeKey(const std::string& consoleKey, const std::string& title) {
    if (consoleKey.empty() || homeComputer(consoleKey) || !Art::IsRetail(title) || partOfGame(title) || goodToolsFlag(title)) return "";
    std::string key = Art::Key(title);
    if (key.empty()) return "";
    if (standaloneX(title)) key += "#x";
    return consoleKey + "\t" + key;
}

}  // namespace Sources
