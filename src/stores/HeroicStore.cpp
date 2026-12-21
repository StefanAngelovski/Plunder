#include "HeroicStore.h"

#include <cctype>
#include <cstdlib>
#include <map>
#include <set>

#include <json-c/json.h>

#include "Vdf.h"

namespace Stores {
namespace {
json_object* get(json_object* o, const char* key) {
    json_object* v = nullptr;
    return (o && json_object_is_type(o, json_type_object) && json_object_object_get_ex(o, key, &v)) ? v : nullptr;
}
std::string str(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return (v && json_object_is_type(v, json_type_string)) ? json_object_get_string(v) : "";
}
bool truthy(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return v && json_object_is_type(v, json_type_boolean) && json_object_get_boolean(v);
}
long long bytes(json_object* v) {   // a number of bytes (Legendary) or a string of digits
    if (!v) return -1;
    if (json_object_is_type(v, json_type_int)) return json_object_get_int64(v);
    if (json_object_is_type(v, json_type_string)) {
        const std::string s = json_object_get_string(v);
        if (!s.empty() && s.find_first_not_of("0123456789") == std::string::npos) return std::strtoll(s.c_str(), nullptr, 10);
    }
    return -1;
}

json_object* readJson(const std::string& path) {
    std::string text;
    if (!ReadWholeFile(path, text) || text.empty()) return nullptr;
    return json_tokener_parse(text.c_str());
}

// A library cache's games: a list at the top, or under "library" / "games".
json_object* gameList(json_object* root) {
    if (!root) return nullptr;
    if (json_object_is_type(root, json_type_array)) return root;
    for (const char* k : {"library", "games"}) {
        json_object* v = get(root, k);
        if (v && json_object_is_type(v, json_type_array)) return v;
    }
    return nullptr;
}

struct Installed { long long size = -1; };

// Installed games by id. Legendary: an object keyed by app name; Heroic's GOG list:
// {"installed": [{"appName": ...}]}; Nile: a list of {"id": ...}.
std::map<std::string, Installed> readInstalled(const std::string& path) {
    std::map<std::string, Installed> out;
    json_object* root = readJson(path);
    if (!root) return out;
    json_object* list = json_object_is_type(root, json_type_array) ? root : get(root, "installed");
    if (list && json_object_is_type(list, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(list); ++i) {
            json_object* g = json_object_array_get_idx(list, i);
            std::string id = str(g, "appName");
            if (id.empty()) id = str(g, "app_name");
            if (id.empty()) id = str(g, "id");
            if (id.empty()) continue;
            Installed in;
            in.size = bytes(get(g, "install_size"));
            if (in.size < 0) in.size = bytes(get(g, "size"));
            out[id] = in;
        }
    } else if (json_object_is_type(root, json_type_object)) {
        json_object_object_foreach(root, key, val) {
            if (!json_object_is_type(val, json_type_object)) continue;
            Installed in;
            in.size = bytes(get(val, "install_size"));
            out[key] = in;
        }
    }
    json_object_put(root);
    return out;
}

struct Runner {
    const char* store;     // ours
    const char* runner;    // Heroic's
    const char* library;   // under store_cache/
    std::vector<std::string> installed;   // relative to the config folder
};

std::string httpUrl(const std::string& s) { return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0 ? s : ""; }
}  // namespace

std::string UriEscape(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

std::vector<std::string> HeroicConfigDirs(const std::string& home, const char* xdgConfigHome) {
    std::vector<std::string> candidates;
    if (xdgConfigHome && xdgConfigHome[0] == '/') candidates.push_back(std::string(xdgConfigHome) + "/heroic");
    if (!home.empty()) {
        candidates.push_back(home + "/.config/heroic");
        candidates.push_back(home + "/.var/app/com.heroicgameslauncher.hgl/config/heroic");
    }
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& c : candidates)
        if (IsDir(c + "/store_cache") && seen.insert(c).second) out.push_back(c);
    return out;
}

std::vector<StoreGame> ReadHeroic(const std::string& dir) {
    const std::vector<Runner> runners = {
        {"epic", "legendary", "legendary_library.json", {"legendaryConfig/legendary/installed.json", "../legendary/installed.json"}},
        {"gog", "gog", "gog_library.json", {"gog_store/installed.json"}},
        {"amazon", "nile", "nile_library.json", {"nile_config/nile/installed.json"}},
    };
    std::vector<StoreGame> games;
    for (const auto& r : runners) {
        std::map<std::string, Installed> installed;
        for (const auto& rel : r.installed) {
            installed = readInstalled(dir + "/" + rel);
            if (!installed.empty()) break;
        }
        json_object* root = readJson(dir + "/store_cache/" + r.library);
        if (!root && std::string(r.store) == "gog") root = readJson(dir + "/gog_store/library.json");
        json_object* list = gameList(root);
        std::set<std::string> listed;
        for (size_t i = 0; list && i < json_object_array_length(list); ++i) {
            json_object* o = json_object_array_get_idx(list, i);
            const std::string id = str(o, "app_name");
            const std::string title = str(o, "title");
            if (id.empty() || title.empty() || !listed.insert(id).second) continue;
            json_object* inst = get(o, "install");
            if (truthy(o, "is_dlc") || truthy(inst, "is_dlc")) continue;
            StoreGame g;
            g.store = r.store;
            g.id = id;
            g.title = title;
            g.via = "Heroic";
            const auto in = installed.find(id);
            g.installed = in != installed.end();
            if (g.installed) g.sizeBytes = in->second.size;
            g.playUri = "heroic://launch?appName=" + UriEscape(id) + "&runner=" + r.runner;
            g.storeUri = httpUrl(str(o, "store_url"));
            g.coverUrl = httpUrl(str(o, "art_square"));
            if (g.coverUrl.empty()) g.coverUrl = httpUrl(str(o, "art_cover"));
            games.push_back(std::move(g));
        }
        if (root) json_object_put(root);
    }
    return games;
}

}  // namespace Stores
