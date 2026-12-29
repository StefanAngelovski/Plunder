#include "Sources.h"

#include <algorithm>
#include <cctype>

#include "../art/SteamMedia.h"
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
    // Other countries (GoodTools codes or names): releases in other languages.
    static const std::pair<const char*, const char*> others[] = {
        {"f", "France"}, {"france", "France"}, {"fr", "France"}, {"g", "Germany"}, {"germany", "Germany"}, {"de", "Germany"},
        {"s", "Spain"}, {"spain", "Spain"}, {"es", "Spain"}, {"i", "Italy"}, {"italy", "Italy"}, {"it", "Italy"},
        {"k", "Korea"}, {"korea", "Korea"}, {"kr", "Korea"}, {"c", "China"}, {"china", "China"}, {"ch", "China"},
        {"b", "Brazil"}, {"brazil", "Brazil"}, {"br", "Brazil"}, {"nl", "Netherlands"}, {"netherlands", "Netherlands"},
        {"sw", "Sweden"}, {"sweden", "Sweden"}, {"a", "Australia"}, {"australia", "Australia"}, {"as", "Asia"}, {"asia", "Asia"}};
    for (const auto& t : tags(title))
        for (const auto& o : others)
            if (t == o.first) return o.second;
    return "";
}

std::string MergeKey(const std::string& consoleKey, const std::string& title) {
    if (consoleKey.empty() || homeComputer(consoleKey) || !Art::IsRetail(title) || partOfGame(title) || goodToolsFlag(title)) return "";
    // Windows and modern-console uploads are named like files ("... GOG. 7z", "... v1.0.30000",
    // "[0100...][v0] NSP"): compare the game's name.
    std::string name = title;
    if (Art::UsesSteam(consoleKey)) {
        const std::string clean = Art::SteamSearchTerm(title);
        if (!clean.empty()) name = clean;
    }
    std::string key = Art::Key(name);
    if (key.empty()) return "";
    if (standaloneX(title)) key += "#x";
    return consoleKey + "\t" + key;
}

std::vector<Ranked> Rank(const std::vector<Catalog::Source>& sources, const Downloads::SiteStats& stats,
                         const std::string& preferredRegion, bool canVerify) {
    constexpr double kDefaultSpeed = 1024.0 * 1024.0;
    const std::string pref = preferredRegion.empty() ? "USA" : preferredRegion;
    auto regionRank = [&](const std::string& r) {
        if (r == pref) return 0;
        if (r.empty()) return 1;
        static const char* order[] = {"USA", "World", "Europe", "Japan"};
        int rank = 2;
        for (const char* o : order) {
            if (pref == o) continue;
            if (r == o) return rank;
            ++rank;
        }
        return rank;
    };
    struct Row { Ranked r; int check, region, unreliable; size_t index; };
    std::vector<Row> rows;
    for (size_t i = 0; i < sources.size(); ++i) {
        Row row;
        row.r.source = sources[i];
        row.r.region = RegionOf(sources[i].title);
        const double learned = stats.Speed(sources[i].site);
        row.r.speed = learned > 0 ? learned : kDefaultSpeed;
        row.check = (!canVerify && sources[i].site == "Vimm's Lair") ? 1 : 0;
        row.region = regionRank(row.r.region);
        const int failed = stats.Failures(sources[i].site), ok = stats.Successes(sources[i].site);
        row.unreliable = (failed >= 2 && failed > ok) ? 1 : 0;
        row.index = i;
        rows.push_back(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.check != b.check) return a.check < b.check;
        if (a.region != b.region) return a.region < b.region;
        if (a.unreliable != b.unreliable) return a.unreliable < b.unreliable;
        if (a.r.speed != b.r.speed) return a.r.speed > b.r.speed;
        return a.index < b.index;
    });
    std::vector<Ranked> out;
    for (const auto& row : rows) out.push_back(row.r);
    if (out.size() == 1) out[0].reason = "only source";
    else if (!rows.empty()) {
        const Row& best = rows[0];
        const Row& next = rows[1];
        if (next.check > best.check) out[0].reason = "direct download";
        else if (next.region > best.region) out[0].reason = "your region";
        else if (stats.Known(best.r.source.site) && best.r.speed > next.r.speed) out[0].reason = "fastest for you";
    }
    return out;
}

std::optional<Picked> PickUsable(const std::vector<Ranked>& ranked, const std::string& tappedUrl,
                                 const std::function<GameDetails(const Catalog::Source&)>& fetch, bool canVerify) {
    int tries = 0;
    for (size_t i = 0; i < ranked.size() && tries < 3; ++i) {
        if (ranked[i].source.url == tappedUrl) return std::nullopt;
        ++tries;
        GameDetails d = fetch(ranked[i].source);
        if (HasDownload(d, canVerify)) return Picked{i, d};
    }
    return std::nullopt;
}

GameDetails MergeDetails(const GameDetails& tapped, const GameDetails& best) {
    GameDetails m = best;
    m.title = tapped.title.empty() ? best.title : tapped.title;
    m.about = tapped.about;
    m.iconUrl = tapped.iconUrl.empty() ? best.iconUrl : tapped.iconUrl;
    m.consoleName = tapped.consoleName.empty() ? best.consoleName : tapped.consoleName;
    m.mappedFolder = tapped.mappedFolder.empty() ? best.mappedFolder : tapped.mappedFolder;
    auto fill = [](std::string& v, const std::string& from) { if (v.empty()) v = from; };
    fill(m.publisher, tapped.publisher);
    fill(m.genre, tapped.genre);
    fill(m.releaseDate, tapped.releaseDate);
    fill(m.downloads, tapped.downloads);
    fill(m.views, tapped.views);
    fill(m.language, tapped.language);
    if (m.fields.empty()) m.fields = tapped.fields;
    return m;
}

bool OneSite(const std::vector<Ranked>& ranked) {
    if (ranked.size() < 2) return false;
    for (const auto& r : ranked) if (r.source.site != ranked[0].source.site) return false;
    return true;
}

std::pair<std::string, std::string> UploadRow(const std::string& title) {
    const std::string dot = " \xC2\xB7 ";
    const size_t at = title.find(dot);
    if (at == std::string::npos) return {title, ""};
    return {title.substr(0, at), title.substr(at + dot.size())};
}

bool HasDownload(const GameDetails& d, bool canVerify) {
    return !d.downloadUrl.empty() || !d.torrentUrl.empty() || (canVerify && !d.verifyUrl.empty());
}

bool QueueStateCounts(Downloads::State state) {
    return state != Downloads::State::Failed && state != Downloads::State::Canceled;
}

bool SwitchAllowed(const std::optional<Downloads::State>& queued, bool userActed, bool checkRunning) {
    if (userActed || checkRunning) return false;
    return !queued || !QueueStateCounts(*queued);
}

}  // namespace Sources
