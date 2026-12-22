#include "LutrisStore.h"

#include <map>
#include <set>

#include "Vdf.h"

#ifdef PLUNDER_HAVE_SQLITE
#include <json-c/json.h>
#include <sqlite3.h>
#endif

namespace Stores {

std::string LutrisStoreOf(const std::string& service) {
    static const std::map<std::string, std::string> stores = {
        {"steam", "steam"}, {"egs", "epic"}, {"gog", "gog"}, {"ea_app", "ea"}, {"origin", "ea"}, {"ubisoft", "ubisoft"},
        {"itchio", "itch"}, {"humblebundle", "humble"}, {"amazon", "amazon"}, {"battlenet", "battlenet"}};
    auto it = stores.find(service);
    return it == stores.end() ? "" : it->second;
}

std::vector<std::string> LutrisDataDirs(const std::string& home, const char* xdgDataHome) {
    std::vector<std::string> candidates;
    if (xdgDataHome && xdgDataHome[0] == '/') candidates.push_back(std::string(xdgDataHome) + "/lutris");
    if (!home.empty()) {
        candidates.push_back(home + "/.local/share/lutris");
        candidates.push_back(home + "/.var/app/net.lutris.Lutris/data/lutris");
    }
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& c : candidates)
        if (IsFile(c + "/pga.db") && seen.insert(c).second) out.push_back(c);
    return out;
}

#ifndef PLUNDER_HAVE_SQLITE
std::vector<StoreGame> ReadLutris(const std::string&, const std::vector<std::string>&) { return {}; }
#else
namespace {
std::string col(sqlite3_stmt* st, int i) {
    const unsigned char* t = sqlite3_column_text(st, i);
    return t ? (const char*)t : "";
}

std::set<std::string> columns(sqlite3* db, const std::string& table) {
    std::set<std::string> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, ("PRAGMA table_info(" + table + ")").c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
    while (sqlite3_step(st) == SQLITE_ROW) out.insert(col(st, 1));
    sqlite3_finalize(st);
    return out;
}

std::string httpUrl(const std::string& s) { return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0 ? s : ""; }

// The "url" in a service game's details (JSON, as the store sent it; itch.io's has one).
std::string detailsUrl(const std::string& details) {
    if (details.empty() || details[0] != '{') return "";
    json_object* o = json_tokener_parse(details.c_str());
    if (!o) return "";
    json_object* v = nullptr;
    std::string url;
    if (json_object_object_get_ex(o, "url", &v) && json_object_is_type(v, json_type_string)) url = httpUrl(json_object_get_string(v));
    json_object_put(o);
    return url;
}

// From a service game's details: a cover the store names (Epic's tall box art, else its wide
// one; GOG's tile; Ubisoft's thumbnail) and, for GOG, its page (the url is relative there).
struct DetailsArt { std::string coverUrl, storeUri; };
DetailsArt detailsArt(const std::string& service, const std::string& details) {
    DetailsArt out;
    if (details.empty() || details[0] != '{') return out;
    json_object* o = json_tokener_parse(details.c_str());
    if (!o) return out;
    auto str = [](json_object* obj, const char* key) {
        json_object* v = nullptr;
        return json_object_object_get_ex(obj, key, &v) && json_object_is_type(v, json_type_string) ? std::string(json_object_get_string(v)) : std::string();
    };
    if (service == "egs") {
        json_object* imgs = nullptr;
        if (json_object_object_get_ex(o, "keyImages", &imgs) && json_object_is_type(imgs, json_type_array)) {
            std::string tall, wide;
            for (size_t i = 0; i < json_object_array_length(imgs); ++i) {
                json_object* im = json_object_array_get_idx(imgs, i);
                const std::string type = str(im, "type"), url = httpUrl(str(im, "url"));
                if (url.empty()) continue;
                if (type == "DieselGameBoxTall" || (type == "OfferImageTall" && tall.empty())) tall = url;
                else if (type == "DieselGameBox" || (type == "OfferImageWide" && wide.empty())) wide = url;
            }
            out.coverUrl = !tall.empty() ? tall : wide;
        }
    } else if (service == "gog") {
        const std::string image = str(o, "image"), url = str(o, "url");
        if (image.rfind("//", 0) == 0) out.coverUrl = "https:" + image + "_392.jpg";
        if (url.rfind("/", 0) == 0 && url.rfind("//", 0) != 0) out.storeUri = "https://www.gog.com" + url;
    } else if (service == "ubisoft") {
        const std::string thumb = str(o, "thumbImage");
        if (!thumb.empty() && thumb.find('/') == std::string::npos)
            out.coverUrl = "https://ubistatic3-a.akamaihd.net/orbit/uplay_launcher_3_0/assets/" + thumb;
    }
    json_object_put(o);
    return out;
}

std::string coverFor(const std::vector<std::string>& dirs, const std::string& slug) {
    if (slug.empty() || slug.find('/') != std::string::npos) return "";
    for (const auto& d : dirs)
        for (const char* ext : {".jpg", ".png"})
            if (IsFile(d + "/" + slug + ext)) return d + "/" + slug + ext;
    return "";
}
}  // namespace

std::vector<StoreGame> ReadLutris(const std::string& dataDir, const std::vector<std::string>& coverDirs) {
    std::vector<StoreGame> out;
    sqlite3* db = nullptr;
    if (sqlite3_open_v2((dataDir + "/pga.db").c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return out;
    }
    sqlite3_busy_timeout(db, 500);   // Lutris may be writing

    // What Lutris has added, by (store, store id) and the rest (installed by hand).
    struct LGame { int id = 0; std::string name, slug, service, serviceId, runner; bool installed = false; };
    std::vector<LGame> lgames;
    const std::set<std::string> gc = columns(db, "games");
    if (gc.count("id") && gc.count("name") && gc.count("installed")) {
        std::string q = "SELECT id, name, " + std::string(gc.count("slug") ? "slug" : "''") + ", installed, " +
                        (gc.count("service") ? "service" : "''") + ", " + (gc.count("service_id") ? "service_id" : "''") + ", " +
                        (gc.count("runner") ? "runner" : "''") + " FROM games";
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                LGame g;
                g.id = sqlite3_column_int(st, 0);
                g.name = col(st, 1);
                g.slug = col(st, 2);
                g.installed = sqlite3_column_int(st, 3) != 0;
                g.service = col(st, 4);
                g.serviceId = col(st, 5);
                g.runner = col(st, 6);
                lgames.push_back(g);
            }
            sqlite3_finalize(st);
        }
    }
    std::map<std::pair<std::string, std::string>, const LGame*> byService;
    for (const auto& g : lgames)
        if (!g.service.empty() && !g.serviceId.empty()) {
            auto& slot = byService[{g.service, g.serviceId}];
            if (!slot || (g.installed && !slot->installed)) slot = &g;
        }

    // Owned: each store's library as Lutris last synced it.
    std::set<std::pair<std::string, std::string>> listed;
    const std::set<std::string> sc = columns(db, "service_games");
    if (sc.count("service") && sc.count("appid") && sc.count("name")) {
        std::string q = "SELECT service, appid, name, " + std::string(sc.count("slug") ? "slug" : "''") + ", " +
                        (sc.count("lutris_slug") ? "lutris_slug" : "''") + ", " + (sc.count("url") ? "url" : "''") + ", " +
                        (sc.count("details") ? "details" : "''") + " FROM service_games";
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const std::string service = col(st, 0), appid = col(st, 1), name = col(st, 2);
                const std::string store = LutrisStoreOf(service);
                if (store.empty() || appid.empty() || name.empty() || !listed.insert({service, appid}).second) continue;
                StoreGame g;
                g.store = store;
                g.id = appid;
                g.title = name;
                g.via = "Lutris";
                g.storeUri = httpUrl(col(st, 5));
                if (g.storeUri.empty()) g.storeUri = detailsUrl(col(st, 6));
                auto it = byService.find({service, appid});
                const LGame* lg = it == byService.end() ? nullptr : it->second;
                if (lg) {
                    g.installed = lg->installed;
                    g.playUri = "lutris:rungameid/" + std::to_string(lg->id);
                }
                std::string slug = lg ? lg->slug : col(st, 4);
                if (slug.empty()) slug = col(st, 3);
                g.coverPath = coverFor(coverDirs, slug);
                if (g.coverPath.empty() && col(st, 3) != slug) g.coverPath = coverFor(coverDirs, col(st, 3));
                const DetailsArt art = detailsArt(service, col(st, 6));
                if (g.coverPath.empty()) g.coverUrl = art.coverUrl;
                if (g.storeUri.empty()) g.storeUri = art.storeUri;
                out.push_back(std::move(g));
            }
            sqlite3_finalize(st);
        }
    }

    // Installed through Lutris but not from a store's library (an installer script, a setup.exe):
    // listed under Lutris. Emulated consoles are left out (Plunder lists those itself).
    for (const auto& g : lgames) {
        if (!g.installed) continue;
        if (!g.service.empty() && listed.count({g.service, g.serviceId})) continue;
        const std::string store = LutrisStoreOf(g.service);
        if (store.empty() && g.runner != "wine" && g.runner != "linux" && g.runner != "steam" && g.runner != "dosbox") continue;
        StoreGame s;
        s.store = store.empty() ? "lutris" : store;
        s.id = store.empty() ? std::to_string(g.id) : g.serviceId;
        s.title = g.name;
        s.via = "Lutris";
        s.installed = true;
        s.playUri = "lutris:rungameid/" + std::to_string(g.id);
        s.coverPath = coverFor(coverDirs, g.slug);
        if (!s.title.empty()) out.push_back(std::move(s));
    }
    sqlite3_close(db);
    return out;
}
#endif

}  // namespace Stores
