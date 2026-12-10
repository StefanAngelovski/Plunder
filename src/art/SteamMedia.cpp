#include "SteamMedia.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <vector>

#include <json-c/json.h>

#include "ArtMatch.h"

namespace Art {
namespace {
constexpr long long kWeek = 7LL * 24 * 3600;
constexpr size_t kMaxShots = 4;

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s, const char* chars = " \t") {
    const size_t a = s.find_first_not_of(chars);
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(chars) - a + 1);
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// Words uploaders put after a name: release groups, stores, packaging, file types.
bool noiseWord(const std::string& w) {
    static const std::set<std::string> words = {
        "gog", "steam", "pc", "iso", "repack", "portable", "dump", "rip", "setup", "installer",
        "windows", "win", "win32", "win64", "x64", "x86", "32bit", "64bit", "nsp", "xci", "nsz",
        "xcz", "7z", "zip", "rar", "exe", "multi", "eng", "english", "update", "dlc", "full"};
    return words.count(w) != 0;
}

bool versionWord(const std::string& w) {   // v1.0.30, v.2, 1.0.3
    size_t i = 0;
    if (!w.empty() && w[0] == 'v') i = (w.size() > 1 && w[1] == '.') ? 2 : 1;
    if (i >= w.size() || !std::isdigit((unsigned char)w[i])) return false;
    bool dot = i > 0;
    for (size_t j = i; j < w.size(); ++j) {
        if (w[j] == '.') dot = true;
        else if (!std::isdigit((unsigned char)w[j])) return false;
    }
    return dot;   // a bare number ("FIFA 13") is part of the name
}

bool allDigits(const std::string& w) {
    if (w.empty()) return false;
    for (char c : w) if (!std::isdigit((unsigned char)c)) return false;
    return true;
}

json_object* get(json_object* o, const char* key) {
    json_object* v = nullptr;
    return (o && json_object_object_get_ex(o, key, &v)) ? v : nullptr;
}

std::string str(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return v && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}
}  // namespace

bool UsesSteam(const std::string& folderKey) {
    static const std::set<std::string> keys = {"PC", "SWITCH", "PS3", "PS4", "WIIU", "XBOX360"};
    return keys.count(folderKey) != 0;
}

std::string SteamSearchTerm(const std::string& siteTitle) {
    std::string t = siteTitle;
    const size_t bar = t.find(" | ");
    if (bar != std::string::npos) t.erase(bar);
    // (...) and [...] go
    std::string s;
    int depth = 0;
    for (char c : t) {
        if (c == '(' || c == '[') { ++depth; s += ' '; continue; }
        if ((c == ')' || c == ']') && depth > 0) { --depth; s += ' '; continue; }
        if (depth == 0) s += c;
    }
    // "Name.nsp": a file extension stuck to the name
    {
        const size_t dot = s.find_last_of('.');
        if (dot != std::string::npos && dot + 1 < s.size() && noiseWord(lower(trim(s.substr(dot + 1)))) &&
            s.find(' ', dot) == std::string::npos)
            s[dot] = ' ';
    }
    std::vector<std::string> words;
    {
        std::istringstream in(s);
        for (std::string w; in >> w;) words.push_back(w);
    }
    // Drop trailing noise, versions and "Build 123".
    while (!words.empty()) {
        const std::string w = lower(trim(words.back(), " .,-_:"));
        if (w.empty() || noiseWord(w) || versionWord(w)) { words.pop_back(); continue; }
        if (allDigits(w) && words.size() >= 2 && lower(words[words.size() - 2]) == "build") {
            words.resize(words.size() - 2);
            continue;
        }
        break;
    }
    std::string out;
    for (const auto& w : words) out += (out.empty() ? "" : " ") + w;
    return trim(out, " .,-_:");
}

long long SteamPickApp(const std::string& searchJson, const std::string& term) {
    const std::string want = Key(term);
    if (want.empty()) return 0;
    json_object* root = json_tokener_parse(searchJson.c_str());
    if (!root) return 0;
    long long id = 0;
    json_object* items = get(root, "items");
    if (items && json_object_is_type(items, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(items) && id == 0; ++i) {
            json_object* it = json_object_array_get_idx(items, i);
            if (str(it, "type") != "app" || Key(str(it, "name")) != want) continue;
            json_object* v = get(it, "id");
            if (v) id = json_object_get_int64(v);
        }
    }
    json_object_put(root);
    return id;
}

std::optional<Media> SteamParseDetails(const std::string& json, long long appId) {
    json_object* root = json_tokener_parse(json.c_str());
    if (!root) return std::nullopt;
    Media m;
    json_object* app = get(root, std::to_string(appId).c_str());
    json_object* ok = get(app, "success");
    json_object* data = get(app, "data");
    if (ok && json_object_get_boolean(ok) && data) {
        json_object* shots = get(data, "screenshots");
        if (shots && json_object_is_type(shots, json_type_array))
            for (size_t i = 0; i < json_object_array_length(shots) && m.shots.size() < kMaxShots; ++i) {
                const std::string url = str(json_object_array_get_idx(shots, i), "path_thumbnail");
                if (!url.empty()) m.shots.push_back(url);
            }
        json_object* movies = get(data, "movies");
        if (movies && json_object_is_type(movies, json_type_array))
            for (size_t i = 0; i < json_object_array_length(movies); ++i) {
                json_object* mv = json_object_array_get_idx(movies, i);
                const std::string url = str(mv, "hls_h264");
                if (url.empty()) continue;
                json_object* hl = get(mv, "highlight");
                const bool highlight = hl && json_object_get_boolean(hl);
                if (m.trailer.empty() || highlight) m.trailer = url;
                if (highlight) break;
            }
    }
    json_object_put(root);
    if (m.shots.empty() && m.trailer.empty()) return std::nullopt;
    return m;
}

SteamMedia::SteamMedia(std::string dir, Fetch fetch, std::function<long long()> now)
    : dir_(std::move(dir)), fetch_(std::move(fetch)), now_(std::move(now)) {
    mkdir(dir_.c_str(), 0755);
}

// Cache file per game: "<fetched at>\t<app id or 0>", then "s\t<url>" / "t\t<url>" lines.
std::optional<Media> SteamMedia::Find(const std::string& siteTitle) {
    const std::string term = SteamSearchTerm(siteTitle);
    const std::string key = Key(term);
    if (key.empty()) return std::nullopt;
    const std::string path = dir_ + "/steam-" + key + ".txt";
    {
        std::ifstream in(path);
        long long at = 0, id = 0;
        if (in >> at >> id && now_() - at < kWeek) {
            Media m;
            std::string line;
            std::getline(in, line);
            while (std::getline(in, line)) {
                if (line.size() < 3 || line[1] != '\t') continue;
                if (line[0] == 's') m.shots.push_back(line.substr(2));
                else if (line[0] == 't') m.trailer = line.substr(2);
            }
            if (m.shots.empty() && m.trailer.empty()) return std::nullopt;
            return m;
        }
    }
    auto found = fetch_("https://store.steampowered.com/api/storesearch/?term=" + urlEncode(term) + "&l=english&cc=US");
    if (!found) return std::nullopt;
    const long long id = SteamPickApp(*found, term);
    std::optional<Media> m;
    if (id != 0) {
        auto details = fetch_("https://store.steampowered.com/api/appdetails?appids=" + std::to_string(id) +
                              "&filters=screenshots,movies&l=english&cc=US");
        if (!details) return std::nullopt;
        m = SteamParseDetails(*details, id);
    }
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << now_() << '\t' << id << '\n';
        if (m) {
            for (const auto& s : m->shots) out << "s\t" << s << '\n';
            if (!m->trailer.empty()) out << "t\t" << m->trailer << '\n';
        }
    }
    std::rename(tmp.c_str(), path.c_str());
    return m;
}

}  // namespace Art
