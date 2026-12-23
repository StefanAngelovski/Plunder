#include "WindowsStores.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <set>

#include <json-c/json.h>

#include "HeroicStore.h"
#include "SteamStore.h"
#include "Vdf.h"

#ifdef PLUNDER_HAVE_SQLITE
#include <sqlite3.h>
#endif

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
std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
bool safeId(const std::string& id) {   // goes into a URI: letters, digits and a few marks only
    if (id.empty() || id.size() > 200) return false;
    for (unsigned char c : id)
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.' && c != ':') return false;
    return true;
}
std::string httpUrl(const std::string& s) { return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0 ? s : ""; }
std::string baseName(std::string p) {
    while (!p.empty() && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t at = p.find_last_of("/\\");
    return at == std::string::npos ? p : p.substr(at + 1);
}
std::string join(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    const char last = dir.back();
    return (last == '/' || last == '\\') ? dir + name : dir + "/" + name;
}
int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)std::tolower((unsigned char)c);
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}
std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hexValue(s[i + 1]) >= 0 && hexValue(s[i + 2]) >= 0) {
            out += (char)(hexValue(s[i + 1]) * 16 + hexValue(s[i + 2]));
            i += 2;
        } else out += s[i];
    }
    return out;
}
}  // namespace

// ---- run: URIs ----
std::string RunUri(const std::string& exe, const std::string& args, const std::string& dir) {
    return "run:" + UriEscape(exe) + "?args=" + UriEscape(args) + "&dir=" + UriEscape(dir);
}

bool ParseRunUri(const std::string& uri, std::string& exe, std::string& args, std::string& dir) {
    if (uri.rfind("run:", 0) != 0) return false;
    const size_t q = uri.find('?');
    exe = unescape(uri.substr(4, q == std::string::npos ? std::string::npos : q - 4));
    args.clear();
    dir.clear();
    if (q != std::string::npos) {
        size_t at = q + 1;
        while (at <= uri.size()) {
            size_t amp = uri.find('&', at);
            if (amp == std::string::npos) amp = uri.size();
            const std::string part = uri.substr(at, amp - at);
            if (part.rfind("args=", 0) == 0) args = unescape(part.substr(5));
            else if (part.rfind("dir=", 0) == 0) dir = unescape(part.substr(4));
            at = amp + 1;
        }
    }
    if (exe.empty()) return false;
    for (unsigned char c : exe + args + dir) if (c < 0x20 || c == 0x7f) return false;
    return true;
}

// ---- Epic Games Launcher ----
namespace {
// Standard base64 (spaces and line breaks skipped, '=' ends it); "" if anything else is in it.
std::string decodeBase64(const std::string& in) {
    auto value = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string out;
    out.reserve(in.size() * 3 / 4);
    unsigned int bits = 0;
    int count = 0;
    for (unsigned char c : in) {
        if (c == '=') break;
        if (std::isspace(c)) continue;
        const int v = value(c);
        if (v < 0) return "";
        bits = (bits << 6) | (unsigned)v;
        count += 6;
        if (count >= 8) {
            count -= 8;
            out += (char)((bits >> count) & 0xFF);
        }
    }
    return out;
}
}  // namespace

std::map<std::string, std::string> EpicCatalogCovers(const std::string& catcacheText) {
    std::map<std::string, std::string> out;
    const std::string json = decodeBase64(catcacheText);
    if (json.empty()) return out;
    json_object* items = json_tokener_parse(json.c_str());
    if (!items) return out;
    if (json_object_is_type(items, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(items); ++i) {
            json_object* item = json_object_array_get_idx(items, i);
            const std::string id = str(item, "id");
            json_object* imgs = get(item, "keyImages");
            if (id.empty() || !imgs || !json_object_is_type(imgs, json_type_array)) continue;
            std::string tall, wide;   // as Lutris's copy of the same catalog (LutrisStore)
            for (size_t k = 0; k < json_object_array_length(imgs); ++k) {
                json_object* im = json_object_array_get_idx(imgs, k);
                const std::string type = str(im, "type"), url = httpUrl(str(im, "url"));
                if (url.empty()) continue;
                if (type == "DieselGameBoxTall" || (type == "OfferImageTall" && tall.empty())) tall = url;
                else if (type == "DieselGameBox" || (type == "OfferImageWide" && wide.empty())) wide = url;
            }
            if (!tall.empty() || !wide.empty()) out[id] = EpicListCover(!tall.empty() ? tall : wide);
        }
    }
    json_object_put(items);
    return out;
}

std::vector<StoreGame> ReadEpicManifests(const std::string& dir, const std::string& catalogCache) {
    std::map<std::string, std::string> covers;
    if (std::string cache; !catalogCache.empty() && ReadWholeFile(catalogCache, cache)) covers = EpicCatalogCovers(cache);
    std::vector<StoreGame> out;
    std::vector<std::string> names = ListDir(dir);
    std::sort(names.begin(), names.end());
    for (const auto& n : names) {
        if (n.size() < 6 || lower(n.substr(n.size() - 5)) != ".item") continue;
        std::string text;
        if (!ReadWholeFile(join(dir, n), text) || text.empty()) continue;
        json_object* m = json_tokener_parse(text.c_str());
        if (!m) continue;
        const std::string app = str(m, "AppName"), title = str(m, "DisplayName"), main = str(m, "MainGameAppName");
        json_object* incomplete = get(m, "bIsIncompleteInstall");
        bool game = true;
        if (json_object* cats = get(m, "AppCategories"); cats && json_object_is_type(cats, json_type_array)) {
            game = false;
            for (size_t i = 0; i < json_object_array_length(cats); ++i) {
                json_object* c = json_object_array_get_idx(cats, i);
                if (json_object_is_type(c, json_type_string) && std::string(json_object_get_string(c)) == "games") game = true;
            }
        }
        const bool skip = !safeId(app) || title.empty() || !game || (!main.empty() && main != app) ||
                          app.rfind("UE_", 0) == 0 || app.find("QuixelBridge") != std::string::npos ||
                          (incomplete && json_object_get_boolean(incomplete));
        if (!skip) {
            StoreGame g;
            g.store = "epic";
            g.id = app;
            g.title = title;
            g.installed = true;
            g.via = "Epic Games Launcher";
            if (json_object* size = get(m, "InstallSize"); size && json_object_is_type(size, json_type_int))
                g.sizeBytes = json_object_get_int64(size);
            g.playUri = "com.epicgames.launcher://apps/" + UriEscape(app) + "?action=launch&silent=true";
            if (auto cover = covers.find(str(m, "CatalogItemId")); cover != covers.end()) g.coverUrl = cover->second;
            out.push_back(std::move(g));
        }
        json_object_put(m);
    }
    return out;
}

// ---- The new Epic Games Launcher (com.epicgames.eglv2) ----
namespace {
json_object* parseFile(const std::string& path) {
    std::string text;
    if (!ReadWholeFile(path, text) || text.empty()) return nullptr;
    return json_tokener_parse(text.c_str());
}
// Box art from a catalog item's keyImages: tall where there is one, else wide.
std::string epicBoxArt(json_object* imgs) {
    if (!imgs || !json_object_is_type(imgs, json_type_array)) return "";
    std::string tall, wide;
    for (size_t k = 0; k < json_object_array_length(imgs); ++k) {
        json_object* im = json_object_array_get_idx(imgs, k);
        const std::string type = str(im, "type"), url = httpUrl(str(im, "url"));
        if (url.empty()) continue;
        if (type == "DieselGameBoxTall" || (type == "OfferImageTall" && tall.empty())) tall = url;
        else if (type == "DieselGameBox" || (type == "OfferImageWide" && wide.empty())) wide = url;
    }
    return EpicListCover(!tall.empty() ? tall : wide);
}
struct EpicItem {
    std::string title, cover;
    bool game = false;   // in "games", and not another game's add-on
};
std::string epicLink(const std::string& ns, const std::string& item, const std::string& app, const char* action) {
    return "com.epicgames.launcher://apps/" + UriEscape(ns) + "%3A" + UriEscape(item) + "%3A" + UriEscape(app) + "?action=" + action +
           "&silent=true";
}
bool epicTool(const std::string& app) {
    return app.rfind("UE_", 0) == 0 || app.find("QuixelBridge") != std::string::npos || app.find("Editor") != std::string::npos;
}
}  // namespace

std::vector<StoreGame> ReadEpicV2(const std::string& dir) {
    std::vector<StoreGame> out;
    if (dir.empty() || !IsDir(dir)) return out;
    // The catalog: titles, art, and what is a game.
    std::map<std::string, EpicItem> catalog;
    if (json_object* root = parseFile(join(dir, "cache/prod/catalog-cache.json"))) {
        if (json_object* items = get(root, "items"); items && json_object_is_type(items, json_type_object)) {
            json_object_object_foreach(items, id, entry) {
                json_object* item = get(entry, "item");
                if (!item) continue;
                EpicItem e;
                e.title = str(item, "title");
                e.cover = epicBoxArt(get(item, "keyImages"));
                if (json_object* cats = get(item, "categories"); cats && json_object_is_type(cats, json_type_array))
                    for (size_t i = 0; i < json_object_array_length(cats); ++i)
                        if (str(json_object_array_get_idx(cats, i), "path") == "games") e.game = true;
                json_object* main = get(item, "mainGameItem");
                if (main && !json_object_is_type(main, json_type_null)) e.game = false;
                catalog[id] = e;
            }
        }
        json_object_put(root);
    }
    std::map<std::string, long long> sizes;   // "<ns>:<item>:<app>" -> bytes on disk
    if (json_object* root = parseFile(join(dir, "cache/prod/whole-build-size-cache.json"))) {
        if (json_object* entries = get(root, "entries"); entries && json_object_is_type(entries, json_type_object)) {
            json_object_object_foreach(entries, key, e) {
                json_object* size = get(e, "installSize");
                if (size && (json_object_is_type(size, json_type_double) || json_object_is_type(size, json_type_int)))
                    sizes[key] = (long long)json_object_get_double(size);
            }
        }
        json_object_put(root);
    }
    auto add = [&](const std::string& ns, const std::string& item, const std::string& app, std::string title, bool installed) {
        if (!safeId(ns) || !safeId(item) || !safeId(app) || epicTool(app)) return;
        const auto it = catalog.find(item);
        if (it != catalog.end()) {
            if (!it->second.game) return;
            if (!it->second.title.empty()) title = it->second.title;
        }
        if (title.empty()) return;
        for (auto& g : out)
            if (g.id == app) { g.installed = g.installed || installed; return; }
        StoreGame g;
        g.store = "epic";
        g.id = app;
        g.title = title;
        g.installed = installed;
        g.via = "Epic Games Launcher";
        g.playUri = epicLink(ns, item, app, "launch");
        g.installUri = epicLink(ns, item, app, "install");
        if (it != catalog.end()) g.coverUrl = it->second.cover;
        if (auto s = sizes.find(ns + ":" + item + ":" + app); s != sizes.end() && installed) g.sizeBytes = s->second;
        out.push_back(std::move(g));
    };
    // The installs: a game's own (an extra part names its parent), with a version on disk.
    std::string text;
    if (ReadWholeFile(join(dir, "installations.jsonl"), text)) {
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            json_object* e = json_tokener_parse(line.c_str());
            if (!e) continue;
            json_object* done = get(e, "complete");
            const bool onDisk = !str(e, "version").empty() || (done && json_object_get_boolean(done));
            const std::string platform = str(e, "platform");
            if (!str(e, "installationId").empty() && str(e, "parentInstallationId").empty() && onDisk &&
                (platform.empty() || platform == "Windows" || platform == "Win32"))
                add(str(e, "namespace"), str(e, "itemId"), str(e, "artifactId"), "", true);
            json_object_put(e);
        }
    }
    // The account's games (owned, not installed).
    for (const auto& acct : ListDir(join(dir, "cache/prod/account"))) {
        json_object* root = parseFile(join(dir, "cache/prod/account/" + acct + "/library-cache.json"));
        if (!root) continue;
        if (json_object* items = get(root, "items"); items && json_object_is_type(items, json_type_array))
            for (size_t i = 0; i < json_object_array_length(items); ++i) {
                json_object* r = json_object_array_get_idx(items, i);
                json_object* owned = get(r, "owned");
                if (str(r, "recordType") != "APPLICATION" || (owned && !json_object_get_boolean(owned))) continue;
                json_object* app = get(r, "appId");
                add(str(app, "namespaceId"), str(app, "itemId"), str(app, "appName"), str(r, "title"), false);
            }
        json_object_put(root);
    }
    std::sort(out.begin(), out.end(), [](const StoreGame& a, const StoreGame& b) { return a.title < b.title; });
    return out;
}

// ---- SQLite helpers ----
#ifdef PLUNDER_HAVE_SQLITE
namespace {
struct Db {
    sqlite3* db = nullptr;
    explicit Db(const std::string& path) {
        if (path.empty() || !IsFile(path)) return;
        // Read-only and immutable: the launcher may have it open; never lock or change it.
        const std::string uri = "file:" + path + "?mode=ro&immutable=1";
        if (sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr) != SQLITE_OK) {
            sqlite3_close(db);
            db = nullptr;
        }
    }
    ~Db() { if (db) sqlite3_close(db); }
    // Runs `sql`, calling `row` for each result row. False if it can't be prepared (no such table...).
    template <class F> bool each(const char* sql, F row) {
        if (!db) return false;
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return false;
        while (sqlite3_step(st) == SQLITE_ROW) row(st);
        sqlite3_finalize(st);
        return true;
    }
};
std::string col(sqlite3_stmt* st, int i) {
    const unsigned char* t = sqlite3_column_text(st, i);
    return t ? (const char*)t : "";
}
}  // namespace
#endif

// ---- GOG ----
std::vector<StoreGame> ReadGog(const std::string& galaxyDb, const std::vector<GogInstall>& registry, const std::string& galaxyExe) {
    struct Entry { std::string title, path; bool installed = false; const GogInstall* reg = nullptr; };
    std::map<std::string, Entry> games;
#ifdef PLUNDER_HAVE_SQLITE
    Db db(galaxyDb);
    // Owned: the library's GOG releases ("gog_<product id>"); titles from LimitedDetails.
    db.each("SELECT substr(r.releaseKey, 5), COALESCE(d.title, '') FROM LibraryReleases r "
            "LEFT JOIN LimitedDetails d ON d.productId = CAST(substr(r.releaseKey, 5) AS INTEGER) "
            "WHERE r.releaseKey LIKE 'gog\\_%' ESCAPE '\\'",
            [&](sqlite3_stmt* st) {
                Entry& e = games[col(st, 0)];
                if (e.title.empty()) e.title = col(st, 1);
            });
    db.each("SELECT CAST(i.productId AS TEXT), i.installationPath, COALESCE(d.title, '') FROM InstalledBaseProducts i "
            "LEFT JOIN LimitedDetails d ON d.productId = i.productId",
            [&](sqlite3_stmt* st) {
                Entry& e = games[col(st, 0)];
                e.installed = true;
                e.path = col(st, 1);
                if (e.title.empty()) e.title = col(st, 2);
            });
#else
    (void)galaxyDb;
#endif
    for (const auto& r : registry) {
        Entry& e = games[r.id];
        e.installed = true;
        e.reg = &r;
        if (e.path.empty()) e.path = r.path;
        if (e.title.empty()) e.title = r.title;
    }
    std::vector<StoreGame> out;
    for (const auto& [id, e] : games) {
        if (!safeId(id) || e.title.empty()) continue;
        StoreGame g;
        g.store = "gog";
        g.id = id;
        g.title = e.title;
        g.installed = e.installed;
        g.via = galaxyExe.empty() ? "GOG" : "GOG Galaxy";
        if (!galaxyExe.empty()) {
            std::string args = "/command=runGame /gameId=" + id;
            if (!e.path.empty() && e.path.find('"') == std::string::npos) args += " /path=\"" + e.path + "\"";
            g.playUri = RunUri(galaxyExe, args, "");
            g.installUri = RunUri(galaxyExe, "/command=installGame /gameId=" + id, "");
        } else if (e.reg && !e.reg->exe.empty()) {
            g.playUri = RunUri(e.reg->exe, e.reg->args, e.reg->workingDir.empty() ? e.reg->path : e.reg->workingDir);
        }
        if (g.installed && g.playUri.empty()) continue;   // nothing could start it
        out.push_back(std::move(g));
    }
    return out;
}

// ---- itch app ----
std::vector<StoreGame> ReadItchApp(const std::string& butlerDb) {
    std::vector<StoreGame> out;
#ifdef PLUNDER_HAVE_SQLITE
    Db db(butlerDb);
    struct Entry { std::string title, url, cover, kind; bool installed = false; long long size = -1; };
    std::map<long long, Entry> games;
    auto fill = [](Entry& e, sqlite3_stmt* st, int from) {
        if (e.title.empty()) e.title = col(st, from);
        if (e.url.empty()) e.url = httpUrl(col(st, from + 1));
        if (e.cover.empty()) e.cover = httpUrl(col(st, from + 2));
        if (e.kind.empty()) e.kind = col(st, from + 3);
    };
    db.each("SELECT k.game_id, g.title, g.url, g.cover_url, g.classification FROM download_keys k JOIN games g ON g.id = k.game_id",
            [&](sqlite3_stmt* st) { fill(games[sqlite3_column_int64(st, 0)], st, 1); });
    db.each("SELECT c.game_id, g.title, g.url, g.cover_url, g.classification, c.installed_size FROM caves c "
            "JOIN games g ON g.id = c.game_id",
            [&](sqlite3_stmt* st) {
                Entry& e = games[sqlite3_column_int64(st, 0)];
                fill(e, st, 1);
                e.installed = true;
                if (sqlite3_column_type(st, 5) == SQLITE_INTEGER && sqlite3_column_int64(st, 5) > 0) e.size = sqlite3_column_int64(st, 5);
            });
    for (const auto& [id, e] : games) {
        if (id <= 0 || e.title.empty()) continue;
        if (!e.kind.empty() && e.kind != "game") continue;   // tools, assets, comics, soundtracks...
        StoreGame g;
        g.store = "itch";
        g.id = std::to_string(id);
        g.title = e.title;
        g.installed = e.installed;
        g.sizeBytes = e.size;
        g.via = "itch app";
        // itch://install?game_id=N&launch starts the installed copy (the app asks first), or installs.
        g.playUri = "itch://install?game_id=" + g.id + "&launch";
        g.installUri = "itch://install?game_id=" + g.id;
        g.storeUri = e.url;
        g.coverUrl = e.cover;
        out.push_back(std::move(g));
    }
#else
    (void)butlerDb;
#endif
    return out;
}

// ---- Ubisoft Connect ----
std::vector<StoreGame> UbisoftGames(const std::vector<UbisoftInstall>& installs) {
    std::vector<StoreGame> out;
    for (const auto& in : installs) {
        if (in.id.empty() || in.id.find_first_not_of("0123456789") != std::string::npos) continue;
        StoreGame g;
        g.store = "ubisoft";
        g.id = in.id;
        g.title = !in.title.empty() ? in.title : baseName(in.dir);
        if (g.title.empty()) continue;
        g.installed = true;
        g.via = "Ubisoft Connect";
        g.playUri = "uplay://launch/" + in.id + "/0";
        out.push_back(std::move(g));
    }
    return out;
}

// ---- EA app ----
std::string EaOfferId(const std::string& xml) {
    size_t at = 0;
    while ((at = xml.find("<contentID>", at)) != std::string::npos) {
        at += 11;
        const size_t end = xml.find("</contentID>", at);
        if (end == std::string::npos) break;
        std::string id = xml.substr(at, end - at);
        id.erase(0, id.find_first_not_of(" \t\r\n"));
        id.erase(id.find_last_not_of(" \t\r\n") + 1);
        if (safeId(id)) return id;
        at = end;
    }
    return "";
}

std::vector<StoreGame> EaGames(const std::vector<EaInstall>& installs) {
    std::vector<StoreGame> out;
    for (const auto& in : installs) {
        const std::string offer = EaOfferId(in.installerXml);
        if (offer.empty()) continue;   // the EA app couldn't be asked to start it
        StoreGame g;
        g.store = "ea";
        g.id = offer;
        g.title = !in.title.empty() ? in.title : baseName(in.dir);
        if (g.title.empty()) continue;
        g.installed = true;
        g.via = "EA app";
        g.playUri = "origin2://game/launch?offerIds=" + UriEscape(offer) + "&autoDownload=1";
        out.push_back(std::move(g));
    }
    return out;
}

// ---- All of them ----
std::vector<std::vector<StoreGame>> ReadWindowsSources(const WindowsDirs& dirs, const WindowsRegistry& reg) {
    std::vector<std::vector<StoreGame>> sources;
    std::set<std::string> steamSeen;
    std::vector<std::string> steamRoots;
    if (!reg.steamPath.empty()) steamRoots.push_back(reg.steamPath);
    if (!dirs.programFilesX86.empty()) steamRoots.push_back(join(dirs.programFilesX86, "Steam"));
    for (const auto& root : steamRoots) {
        std::string key = lower(root);
        std::replace(key.begin(), key.end(), '\\', '/');
        while (!key.empty() && key.back() == '/') key.pop_back();
        if (!IsDir(join(root, "steamapps")) && !IsFile(join(root, "config/loginusers.vdf"))) continue;
        if (!steamSeen.insert(key).second) continue;   // Windows paths: any case, either slash
        sources.push_back(ReadSteam(root));
    }
    if (!dirs.programData.empty()) {
        sources.push_back(ReadEpicManifests(join(dirs.programData, "Epic/EpicGamesLauncher/Data/Manifests"),
                                            join(dirs.programData, "Epic/EpicGamesLauncher/Data/Catalog/catcache.bin")));
        sources.push_back(ReadGog(join(dirs.programData, "GOG.com/Galaxy/storage/galaxy-2.0.db"), reg.gog, reg.galaxyExe));
    } else {
        sources.push_back(ReadGog("", reg.gog, reg.galaxyExe));
    }
    if (!dirs.localAppData.empty()) sources.push_back(ReadEpicV2(join(dirs.localAppData, "com.epicgames.eglv2")));
    if (!dirs.appData.empty()) {
        // Heroic's Windows build keeps the same files as on Linux.
        const std::string heroic = join(dirs.appData, "heroic");
        if (IsDir(join(heroic, "store_cache"))) sources.push_back(ReadHeroic(heroic));
        sources.push_back(ReadItchApp(join(dirs.appData, "itch/db/butler.db")));
    }
    sources.push_back(UbisoftGames(reg.ubisoft));
    sources.push_back(EaGames(reg.ea));
    return sources;
}

}  // namespace Stores
