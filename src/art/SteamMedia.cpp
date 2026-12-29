#include "SteamMedia.h"

#include <cctype>
#include <cstdio>
#include <cstring>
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

// What Steam puts after a game's name for a re-release ("Grand Theft Auto V Enhanced"), as Key()s.
bool editionKey(const std::string& k) {
    static const std::set<std::string> keys = {
        "enhanced", "legacy", "remastered", "remaster", "definitiveedition", "thedefinitiveedition",
        "gameoftheyearedition", "goty", "gotyedition", "completeedition", "thecompleteedition",
        "deluxeedition", "specialedition", "anniversaryedition", "enhancededition", "directorscut", "hd"};
    return keys.count(k) != 0;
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

// Steam's short descriptions carry a few HTML entities.
std::string decodeEntities(std::string s) {
    static const std::pair<const char*, const char*> kEntities[] = {
        {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}, {"&amp;", "&"}};
    for (const auto& [from, to] : kEntities)
        for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + std::strlen(to)))
            s.replace(at, std::strlen(from), to);
    return s;
}

const char* kSteamAssets = "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/";
// Version of the cache file format: files without it are fetched again.
constexpr int kCacheFormat = 6;   // 4: editions and dotted names match (misses retried); 5: no edition logos;
                                  // 6: "Name – X Edition" found as "Name" (misses retried)
}  // namespace

bool UsesSteam(const std::string& folderKey) {
    static const std::set<std::string> keys = {"PC", "SWITCH", "PS3", "PS4", "WIIU", "XBOX360"};
    if (keys.count(folderKey)) return true;
    // Sites' own console names, filed as "@name" (a catalog's "Windows" games).
    static const std::set<std::string> windows = {"@windows", "@pc", "@win", "@microsoftwindows", "@pcgames"};
    return windows.count(lower(folderKey)) != 0;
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
    // "Grand. Theft. Auto. V.v 1.0.3179", "Some.Game.v1.2": dots between words. A dot
    // after a letter becomes a space (one dot, as in "Dr. Mario", stays).
    {
        int letterDots = 0;
        for (size_t i = 1; i < s.size(); ++i)
            if (s[i] == '.' && std::isalpha((unsigned char)s[i - 1])) ++letterDots;
        if (letterDots >= 2)
            for (size_t i = 1; i < s.size(); ++i)
                if (s[i] == '.' && std::isalpha((unsigned char)s[i - 1])) s[i] = ' ';
    }
    std::vector<std::string> words;
    {
        std::istringstream in(s);
        for (std::string w; in >> w;) words.push_back(w);
    }
    // Drop trailing noise, versions and "Build 123".
    bool afterVersion = false;
    while (!words.empty()) {
        const std::string w = lower(trim(words.back(), " .,-_:"));
        if (w.empty() || noiseWord(w)) { words.pop_back(); continue; }
        if (versionWord(w)) { words.pop_back(); afterVersion = true; continue; }
        if (afterVersion && w == "v" && words.size() >= 2) { words.pop_back(); afterVersion = false; continue; }   // "v 1.0.3"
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

std::string SteamBaseName(const std::string& term) {
    auto isEdition = [](const std::string& part) {
        const std::string l = " " + lower(part) + " ";
        return l.find(" edition ") != std::string::npos || l.find(" goty ") != std::string::npos;
    };
    // "Name – X Edition", "Name - X Edition", "Name: X Edition": the part after the last separator.
    size_t cut = std::string::npos, after = 0;
    for (const char* sep : {" \xE2\x80\x93 ", " \xE2\x80\x94 ", " - ", ": "}) {
        const size_t at = term.rfind(sep);
        if (at != std::string::npos && (cut == std::string::npos || at > cut)) { cut = at; after = at + std::strlen(sep); }
    }
    if (cut != std::string::npos && cut > 0 && isEdition(term.substr(after))) return trim(term.substr(0, cut), " .,-_:");
    // "Name Ultimate Edition": the last two words.
    std::vector<std::string> words;
    {
        std::istringstream in(term);
        for (std::string w; in >> w;) words.push_back(w);
    }
    if (words.size() >= 3 && lower(words.back()) == "edition") {
        std::string out;
        for (size_t i = 0; i + 2 < words.size(); ++i) out += (out.empty() ? "" : " ") + words[i];
        return trim(out, " .,-_:");
    }
    return "";
}

long long SteamPickApp(const std::string& searchJson, const std::string& term, bool* edition) {
    if (edition) *edition = false;
    const std::string want = Key(term);
    if (want.empty()) return 0;
    json_object* root = json_tokener_parse(searchJson.c_str());
    if (!root) return 0;
    // The exact name; else the name + an edition ("... Enhanced", "... The Definitive Edition").
    long long id = 0, editionId = 0;
    json_object* items = get(root, "items");
    if (items && json_object_is_type(items, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(items) && id == 0; ++i) {
            json_object* it = json_object_array_get_idx(items, i);
            if (str(it, "type") != "app") continue;
            const std::string k = Key(str(it, "name"));
            json_object* v = get(it, "id");
            if (!v) continue;
            if (k == want) id = json_object_get_int64(v);
            else if (!editionId && k.size() > want.size() && k.compare(0, want.size(), want) == 0 &&
                     editionKey(k.substr(want.size())))
                editionId = json_object_get_int64(v);
        }
    }
    if (!id && editionId) {
        id = editionId;
        if (edition) *edition = true;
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
        const std::string assets = kSteamAssets + std::to_string(appId) + "/";
        m.heroUrls.push_back(assets + "library_hero.jpg");
        m.logoUrl = assets + "logo.png";
        m.summary = decodeEntities(str(data, "short_description"));
        json_object* genres = get(data, "genres");
        if (genres && json_object_is_type(genres, json_type_array))
            for (size_t i = 0; i < json_object_array_length(genres); ++i) {
                const std::string g = str(json_object_array_get_idx(genres, i), "description");
                if (!g.empty()) m.genres += (m.genres.empty() ? "" : ", ") + g;
            }
        json_object* devs = get(data, "developers");
        if (devs && json_object_is_type(devs, json_type_array) && json_object_array_length(devs) > 0) {
            json_object* d0 = json_object_array_get_idx(devs, 0);
            if (json_object_is_type(d0, json_type_string)) m.developer = json_object_get_string(d0);
        }
        json_object* shots = get(data, "screenshots");
        if (shots && json_object_is_type(shots, json_type_array))
            for (size_t i = 0; i < json_object_array_length(shots) && m.shots.size() < kMaxShots; ++i) {
                // Full size (1920x1080): they're shown full screen.
                json_object* shot = json_object_array_get_idx(shots, i);
                const std::string full = str(shot, "path_full");
                const std::string url = full.empty() ? str(shot, "path_thumbnail") : full;
                if (!url.empty()) m.shots.push_back(url);
                if (!full.empty() && m.heroUrls.size() < 2) m.heroUrls.push_back(full);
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

// Cache file per game: "<fetched at>\t<app id or 0>\t<format>", then one line per field:
// "s\t" screenshot, "t\t" trailer, "h\t" hero art, "l\t" logo, "d\t" summary, "g\t" genres, "v\t" developer.
std::optional<Media> SteamMedia::Find(const std::string& siteTitle) {
    const std::string term = SteamSearchTerm(siteTitle);
    const std::string key = Key(term);
    if (key.empty()) return std::nullopt;
    const std::string path = dir_ + "/steam-" + key + ".txt";
    {
        std::ifstream in(path);
        long long at = 0, id = 0;
        int format = 0;
        std::string head;
        if (std::getline(in, head)) {
            std::istringstream h(head);
            h >> at >> id >> format;
        }
        if (at != 0 && format == kCacheFormat && now_() - at < kWeek) {
            Media m;
            std::string line;
            while (std::getline(in, line)) {
                if (line.size() < 3 || line[1] != '\t') continue;
                const std::string v = line.substr(2);
                switch (line[0]) {
                    case 's': m.shots.push_back(v); break;
                    case 't': m.trailer = v; break;
                    case 'h': m.heroUrls.push_back(v); break;
                    case 'l': m.logoUrl = v; break;
                    case 'd': m.summary = v; break;
                    case 'g': m.genres = v; break;
                    case 'v': m.developer = v; break;
                }
            }
            if (m.shots.empty() && m.trailer.empty()) return std::nullopt;
            m.steamAppId = id;
            return m;
        }
    }
    auto search = [&](const std::string& t) {
        return fetch_("https://store.steampowered.com/api/storesearch/?term=" + urlEncode(t) + "&l=english&cc=US");
    };
    auto found = search(term);
    if (!found) return std::nullopt;
    bool edition = false;
    long long id = SteamPickApp(*found, term, &edition);
    // "Name – Voidfarer Edition" not on Steam under that name: the game itself ("Name").
    const std::string base = id == 0 ? SteamBaseName(term) : "";
    if (!base.empty()) {
        auto again = search(base);
        if (!again) return std::nullopt;
        id = SteamPickApp(*again, base);
        edition = true;   // its logo names the game, not the site's edition
    }
    std::optional<Media> m;
    if (id != 0) {
        auto details = fetch_("https://store.steampowered.com/api/appdetails?appids=" + std::to_string(id) +
                              "&filters=basic,screenshots,movies,genres,developers&l=english&cc=US");
        if (!details) return std::nullopt;
        m = SteamParseDetails(*details, id);
        if (m) m->steamAppId = id;
        if (m && edition) m->logoUrl.clear();   // it names the other edition: the page shows the game's own title
    }
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << now_() << '\t' << id << '\t' << kCacheFormat << '\n';
        auto one = [](std::string v) {   // one line per field
            for (char& c : v) if (c == '\n' || c == '\r') c = ' ';
            return v;
        };
        if (m) {
            for (const auto& s : m->shots) out << "s\t" << s << '\n';
            if (!m->trailer.empty()) out << "t\t" << m->trailer << '\n';
            for (const auto& h : m->heroUrls) out << "h\t" << h << '\n';
            if (!m->logoUrl.empty()) out << "l\t" << m->logoUrl << '\n';
            if (!m->summary.empty()) out << "d\t" << one(m->summary) << '\n';
            if (!m->genres.empty()) out << "g\t" << one(m->genres) << '\n';
            if (!m->developer.empty()) out << "v\t" << one(m->developer) << '\n';
        }
    }
    std::rename(tmp.c_str(), path.c_str());
    return m;
}

}  // namespace Art
std::string Art::SteamParseCover(const std::string& json) {
    json_object* root = json_tokener_parse(json.c_str());
    if (!root) return "";
    std::string url;
    json_object* items = get(get(root, "response"), "store_items");
    if (items && json_object_is_type(items, json_type_array) && json_object_array_length(items) > 0) {
        json_object* assets = get(json_object_array_get_idx(items, 0), "assets");
        const std::string format = str(assets, "asset_url_format");
        std::string file = str(assets, "library_capsule_2x");
        if (file.empty()) file = str(assets, "library_capsule");
        const std::string slot = "${FILENAME}";
        const size_t at = format.find(slot);
        if (!file.empty() && at != std::string::npos)
            url = "https://shared.akamai.steamstatic.com/store_item_assets/" + format.substr(0, at) + file + format.substr(at + slot.size());
    }
    json_object_put(root);
    return url;
}

std::string Art::SteamMedia::Cover(long long appId) {
    if (appId <= 0) return "";
    const std::string path = dir_ + "/steam-cover-" + std::to_string(appId) + ".txt";
    {
        std::ifstream in(path);
        long long at = 0;
        std::string url;
        if (in >> at && now_() - at < kWeek) {
            std::getline(in, url);
            const size_t tab = url.find('\t');
            return tab == std::string::npos ? "" : url.substr(tab + 1);
        }
    }
    const std::string ask = "{\"ids\":[{\"appid\":" + std::to_string(appId) +
                            "}],\"context\":{\"language\":\"english\",\"country_code\":\"US\"},\"data_request\":{\"include_assets\":true}}";
    auto reply = fetch_("https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=" + urlEncode(ask));
    if (!reply) return "";   // a failure isn't cached
    const std::string url = SteamParseCover(*reply);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << now_() << '\t' << url << '\n';
    }
    std::rename(tmp.c_str(), path.c_str());
    return url;
}
