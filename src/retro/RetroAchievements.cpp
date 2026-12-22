#include "RetroAchievements.h"

#include <json-c/json.h>

#include <cctype>
#include <map>

namespace Retro {

int ConsoleFor(const std::string& c) {
    // Plunder's console ids (model/Consoles.h) -> rcheevos' rc_consoles.h.
    static const std::map<std::string, int> ids = {
        {"MD", 1}, {"N64", 2}, {"SFC", 3}, {"SATELLAVIEW", 3}, {"SUFAMI", 3}, {"GB", 4}, {"GBA", 5}, {"GBC", 6},
        {"FC", 7}, {"PCE", 8}, {"SEGACD", 9}, {"SEGA32X", 10}, {"MS", 11}, {"PS", 12}, {"LYNX", 13},
        {"NGP", 14}, {"NGC", 14}, {"GG", 15}, {"GAMECUBE", 16}, {"JAGUAR", 17}, {"NDS", 18}, {"WII", 19},
        {"PS2", 21}, {"VIDEOPAC", 23}, {"POKEMINI", 24}, {"ATARI2600", 25}, {"DOS", 26}, {"MAME", 27},
        {"CPS1", 27}, {"CPS2", 27}, {"CPS3", 27}, {"NEOGEO", 27}, {"NAOMI", 27}, {"VB", 28}, {"MSX", 29},
        {"MSX2", 29}, {"C64", 30}, {"ZX81", 31}, {"ORIC", 32}, {"SG1000", 33}, {"VIC20", 34}, {"AMIGA", 35},
        {"ATARIST", 36}, {"CPC", 37}, {"APPLE2", 38}, {"SATURN", 39}, {"DC", 40}, {"PSP", 41}, {"CDI", 42},
        {"PANASONIC", 43}, {"COLECO", 44}, {"INTELLIVISION", 45}, {"VECTREX", 46}, {"PCFX", 49},
        {"ATARI5200", 50}, {"ATARI7800", 51}, {"X68000", 52}, {"WS", 53}, {"WSC", 53}, {"SCV", 55},
        {"NEOCD", 56}, {"CHANNELF", 57}, {"ZXS", 59}, {"NGAGE", 61}, {"3DS", 62}, {"SUPERVISION", 63},
        {"THOMSON", 66}, {"PICO", 68}, {"ARCADIA", 73}, {"TURBODUO", 76}, {"SFX", 8}, {"FDS", 81},
        {"PS3", 82},
    };
    auto it = ids.find(c);
    return it == ids.end() ? 0 : it->second;
}

namespace {
json_object* field(json_object* o, const char* key) {
    json_object* v = nullptr;
    return o && json_object_object_get_ex(o, key, &v) ? v : nullptr;
}
std::string str(json_object* o, const char* key) {
    json_object* v = field(o, key);
    return v && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}
int num(json_object* o, const char* key) {
    json_object* v = field(o, key);
    return v ? json_object_get_int(v) : 0;   // numbers, and numbers sent as strings
}
float real(json_object* o, const char* key) {
    json_object* v = field(o, key);
    return v ? (float)json_object_get_double(v) : 0.0f;
}
bool success(json_object* o) {
    json_object* v = field(o, "Success");
    return v && json_object_get_boolean(v);
}
struct Json {   // owns a parsed document
    json_object* root;
    explicit Json(const std::string& s) : root(s.empty() ? nullptr : json_tokener_parse(s.c_str())) {}
    ~Json() { if (root) json_object_put(root); }
};

// An accented Latin letter (UTF-8, U+00C0..U+00FF) as its plain letter; 0 if not one.
char plainLetter(unsigned char lead, unsigned char next) {
    if (lead != 0xC3 || next < 0x80 || next > 0xBF) return 0;
    static const char* map = "AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYTs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuyty";
    const char c = map[next - 0x80];
    return std::isalpha((unsigned char)c) ? c : 0;
}
}  // namespace

std::vector<GameRef> ParseSystemGames(const std::string& json) {
    std::vector<GameRef> out;
    Json doc(json);
    json_object* list = field(doc.root, "Response");
    if (!success(doc.root) || !list || !json_object_is_type(list, json_type_array)) return out;
    for (size_t i = 0, n = json_object_array_length(list); i < n; ++i) {
        json_object* g = json_object_array_get_idx(list, i);
        GameRef r;
        r.id = num(g, "ID");
        r.title = str(g, "Title");
        r.achievements = num(g, "NumAchievements");
        r.points = num(g, "Points");
        if (r.id > 0 && !r.title.empty()) out.push_back(r);
    }
    return out;
}

std::string FoldTitle(const std::string& title) {
    // Tags out: "(USA, Europe)", "(Rev 1)", "[!]".
    std::string plain;
    int depth = 0;
    for (char c : title) {
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) plain += c;
    }
    // Words, lowercased with accents off; "the" dropped at the start and after a comma.
    std::vector<std::string> words;
    std::vector<bool> afterComma;
    std::string word;
    bool comma = false;
    auto flush = [&] {
        if (!word.empty()) { words.push_back(word); afterComma.push_back(comma); comma = false; word.clear(); }
    };
    for (size_t i = 0; i < plain.size(); ++i) {
        const unsigned char c = (unsigned char)plain[i];
        if (c >= 0x80) {
            const char p = i + 1 < plain.size() ? plainLetter(c, (unsigned char)plain[i + 1]) : 0;
            if (p) { word += (char)std::tolower((unsigned char)p); ++i; continue; }
            word += (char)c;   // another script: kept as it is
        } else if (std::isalnum(c)) {
            word += (char)std::tolower(c);
        } else if (c == '\'') {
            // "Kirby's": one word
        } else {
            flush();
            if (c == ',') comma = true;
        }
    }
    flush();
    std::string out;
    for (size_t i = 0; i < words.size(); ++i)
        if (!(words[i] == "the" && (i == 0 || afterComma[i]))) out += words[i];
    return out;
}

namespace {
// "pokemonemeraldversion" -> "pokemonemerald": sites often leave the word out.
std::string withoutVersion(const std::string& folded) {
    const std::string v = "version";
    return folded.size() > v.size() && folded.compare(folded.size() - v.size(), v.size(), v) == 0
               ? folded.substr(0, folded.size() - v.size()) : folded;
}
}  // namespace

std::optional<GameRef> MatchByName(const std::string& title, const std::vector<GameRef>& games) {
    const std::string want = withoutVersion(FoldTitle(title));
    if (want.empty()) return std::nullopt;
    const bool special = !title.empty() && title[0] == '~';
    for (const GameRef& g : games) {
        if (g.achievements <= 0 || g.title.empty() || (g.title[0] == '~') != special) continue;
        // "Rockman X | Mega Man X": either name.
        size_t start = 0;
        while (start <= g.title.size()) {
            size_t bar = g.title.find(" | ", start);
            const std::string name = g.title.substr(start, bar == std::string::npos ? std::string::npos : bar - start);
            if (withoutVersion(FoldTitle(name)) == want) return g;
            if (bar == std::string::npos) break;
            start = bar + 3;
        }
    }
    return std::nullopt;
}

bool IsBadToken(const std::string& json) {
    Json doc(json);
    return doc.root && (str(doc.root, "Code") == "invalid_credentials" || num(doc.root, "Status") == 401);
}

bool ParsePatch(const std::string& json, GameSet& out, std::string& error, bool& badToken) {
    badToken = false;
    Json doc(json);
    if (!doc.root) { error = "RetroAchievements didn't answer. Check your connection."; return false; }
    if (!success(doc.root)) {
        badToken = str(doc.root, "Code") == "invalid_credentials" || num(doc.root, "Status") == 401;
        error = str(doc.root, "Error");
        if (error.empty()) error = "RetroAchievements couldn't load this game.";
        return false;
    }
    json_object* p = field(doc.root, "PatchData");
    out = GameSet{};
    out.id = num(p, "ID");
    out.title = str(p, "Title");
    json_object* list = field(p, "Achievements");
    if (list && json_object_is_type(list, json_type_array)) {
        for (size_t i = 0, n = json_object_array_length(list); i < n; ++i) {
            json_object* a = json_object_array_get_idx(list, i);
            if (num(a, "Flags") != 3) continue;   // 3 = official; 5 = unofficial (not earnable)
            Achievement x;
            x.id = num(a, "ID");
            x.title = str(a, "Title");
            x.description = str(a, "Description");
            x.badge = str(a, "BadgeName");
            x.points = num(a, "Points");
            x.rarity = real(a, "Rarity");
            x.rarityHardcore = real(a, "RarityHardcore");
            out.achievements.push_back(x);
        }
    }
    return out.id > 0;
}

bool ParseLogin(const std::string& json, std::string& user, std::string& token, int& score, std::string& error) {
    Json doc(json);
    if (!doc.root) { error = "RetroAchievements didn't answer. Check your connection."; return false; }
    if (!success(doc.root)) {
        error = str(doc.root, "Error");
        if (error.empty()) error = "RetroAchievements didn't accept the sign-in.";
        return false;
    }
    user = str(doc.root, "User");
    token = str(doc.root, "Token");
    score = num(doc.root, "Score");
    if (user.empty() || token.empty()) { error = "RetroAchievements didn't accept the sign-in."; return false; }
    return true;
}

std::vector<int> ParseUnlocks(const std::string& json) {
    std::vector<int> out;
    Json doc(json);
    json_object* list = field(doc.root, "UserUnlocks");
    if (!success(doc.root) || !list || !json_object_is_type(list, json_type_array)) return out;
    for (size_t i = 0, n = json_object_array_length(list); i < n; ++i)
        out.push_back(json_object_get_int(json_object_array_get_idx(list, i)));
    return out;
}

int ParseGameId(const std::string& json) {
    Json doc(json);
    return success(doc.root) ? num(doc.root, "GameID") : 0;
}

std::string BadgeUrl(const std::string& badge, bool locked) {
    return "https://media.retroachievements.org/Badge/" + badge + (locked ? "_lock.png" : ".png");
}
std::string AchievementUrl(int id) { return "https://retroachievements.org/achievement/" + std::to_string(id); }
std::string GameUrl(int id) { return "https://retroachievements.org/game/" + std::to_string(id); }

int TotalPoints(const GameSet& set) {
    int n = 0;
    for (const auto& a : set.achievements) n += a.points;
    return n;
}

}  // namespace Retro
