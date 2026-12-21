#include "SteamStore.h"

#include <climits>
#include <cstdlib>
#include <map>
#include <set>

#include "SteamAppInfo.h"
#include "Vdf.h"

namespace Stores {
namespace {
constexpr unsigned long long kSteamId64Base = 76561197960265728ULL;
const char* kSteamAssets = "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/";

bool allDigits(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}

std::string realPath(const std::string& p) {
    char buf[PATH_MAX];
    return realpath(p.c_str(), buf) ? std::string(buf) : p;
}

// Steam's runtimes and Proton have app manifests like games; they aren't games.
bool steamTool(const std::string& name) {
    static const char* prefixes[] = {"Proton ", "Proton-", "Steam Linux Runtime", "Steamworks Common Redistributables",
                                     "Steamworks Shared", "SteamVR", "Proton Experimental", "Proton Hotfix", "Proton EasyAntiCheat",
                                     "Proton BattlEye"};
    for (const char* p : prefixes) if (name.rfind(p, 0) == 0) return true;
    return name == "Proton";
}

// The libraries' folders: the root itself plus libraryfolders.vdf's ("path", or the old
// "1" "/path" form).
std::vector<std::string> libraries(const std::string& root) {
    std::vector<std::string> libs{root};
    VdfNode lf = ReadVdf(root + "/steamapps/libraryfolders.vdf");
    if (lf.children.empty()) lf = ReadVdf(root + "/config/libraryfolders.vdf");
    const VdfNode* list = lf.get("libraryfolders");
    if (!list) list = lf.get("LibraryFolders");
    if (list) {
        for (const auto& kv : list->children) {
            if (!allDigits(kv.first)) continue;
            const std::string path = kv.second.section ? kv.second.str("path") : kv.second.value;
            if (!path.empty()) libs.push_back(path);
        }
    }
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& l : libs) {
        const std::string r = realPath(l);
        if (seen.insert(r).second && IsDir(l + "/steamapps")) out.push_back(l);
    }
    return out;
}

// The Steam user whose games to list: loginusers.vdf's MostRecent, else the only one in userdata/.
std::string accountId(const std::string& root) {
    const VdfNode lu = ReadVdf(root + "/config/loginusers.vdf");
    if (const VdfNode* users = lu.get("users")) {
        std::string first;
        for (const auto& kv : users->children) {
            if (!allDigits(kv.first)) continue;
            const unsigned long long id64 = std::strtoull(kv.first.c_str(), nullptr, 10);
            if (id64 <= kSteamId64Base) continue;
            const std::string acct = std::to_string(id64 - kSteamId64Base);
            if (first.empty()) first = acct;
            if (kv.second.str("MostRecent") == "1" || kv.second.str("mostrecent") == "1") return acct;
        }
        if (!first.empty()) return first;
    }
    std::vector<std::string> ids;
    for (const auto& n : ListDir(root + "/userdata")) if (allDigits(n) && n != "0") ids.push_back(n);
    return ids.size() == 1 ? ids.front() : "";
}

// Library art Steam keeps for a game: old flat names ("<id>_library_600x900.jpg") or the
// 2024+ per-game folder (art directly in it or in one level of hashed folders).
std::string localCover(const std::string& cacheDir, const std::string& id) {
    for (const char* name : {"_library_600x900.jpg", "_library_600x900_2x.jpg"}) {
        const std::string p = cacheDir + "/" + id + name;
        if (IsFile(p)) return p;
    }
    const std::string dir = cacheDir + "/" + id;
    if (!IsDir(dir)) return "";
    for (const char* name : {"library_600x900.jpg", "library_600x900_2x.jpg", "library_capsule.jpg"}) {
        if (IsFile(dir + "/" + name)) return dir + "/" + name;
    }
    for (const auto& sub : ListDir(dir)) {
        if (!IsDir(dir + "/" + sub)) continue;
        for (const char* name : {"library_600x900.jpg", "library_600x900_2x.jpg", "library_capsule.jpg"})
            if (IsFile(dir + "/" + sub + "/" + name)) return dir + "/" + sub + "/" + name;
    }
    return "";
}
}  // namespace

std::vector<std::string> SteamRoots(const std::string& home) {
    std::vector<std::string> out;
    if (home.empty()) return out;
    std::set<std::string> seen;
    for (const char* rel : {"/.local/share/Steam", "/.steam/steam", "/.steam/root", "/.steam/debian-installation",
                            "/.var/app/com.valvesoftware.Steam/.local/share/Steam", "/snap/steam/common/.local/share/Steam"}) {
        const std::string p = home + rel;
        if (!IsDir(p + "/steamapps") && !IsFile(p + "/config/loginusers.vdf")) continue;
        if (seen.insert(realPath(p)).second) out.push_back(p);
    }
    return out;
}

std::vector<StoreGame> ReadSteam(const std::string& root) {
    // Installed: every library's app manifests.
    struct Installed { std::string name; bool done = false; long long size = -1; };
    std::map<unsigned, Installed> installed;
    for (const auto& lib : libraries(root)) {
        const std::string dir = lib + "/steamapps";
        for (const auto& n : ListDir(dir)) {
            if (n.rfind("appmanifest_", 0) != 0 || n.size() < 17 || n.compare(n.size() - 4, 4, ".acf") != 0) continue;
            const VdfNode m = ReadVdf(dir + "/" + n);
            const VdfNode* st = m.get("AppState");
            if (!st) continue;
            const std::string id = st->str("appid");
            if (!allDigits(id)) continue;
            Installed in;
            in.name = st->str("name");
            const long flags = std::strtol(st->str("StateFlags").c_str(), nullptr, 10);
            in.done = (flags & 4) != 0;   // StateFlags 4: fully installed
            const std::string size = st->str("SizeOnDisk");
            if (allDigits(size)) in.size = std::strtoll(size.c_str(), nullptr, 10);
            installed[(unsigned)std::strtoul(id.c_str(), nullptr, 10)] = in;
        }
    }

    // Owned: what the user's local config and Steam's library art know of.
    std::set<unsigned> owned;
    const std::string acct = accountId(root);
    if (!acct.empty()) {
        const VdfNode lc = ReadVdf(root + "/userdata/" + acct + "/config/localconfig.vdf");
        const VdfNode* n = lc.get("UserLocalConfigStore");
        for (const char* k : {"Software", "Valve", "Steam"}) n = n ? n->get(k) : nullptr;
        const VdfNode* apps = n ? n->get("apps") : nullptr;
        if (apps) for (const auto& kv : apps->children) if (allDigits(kv.first)) owned.insert((unsigned)std::strtoul(kv.first.c_str(), nullptr, 10));
    }
    const std::string cacheDir = root + "/appcache/librarycache";
    for (const auto& n : ListDir(cacheDir)) {
        const size_t us = n.find('_');
        const std::string id = us == std::string::npos ? n : n.substr(0, us);
        if (allDigits(id)) owned.insert((unsigned)std::strtoul(id.c_str(), nullptr, 10));
    }

    std::map<uint32_t, bool> wanted;
    for (unsigned id : owned) wanted[id] = true;
    for (const auto& kv : installed) wanted[kv.first] = true;
    const std::map<uint32_t, SteamAppInfo> info = wanted.empty() ? std::map<uint32_t, SteamAppInfo>{}
                                                                  : ReadSteamAppInfo(root + "/appcache/appinfo.vdf", &wanted);

    std::vector<StoreGame> games;
    for (const auto& kv : wanted) {
        const unsigned id = kv.first;
        const auto inst = installed.find(id);
        const auto ai = info.find(id);
        const std::string type = ai != info.end() ? ai->second.type : "";
        std::string name = ai != info.end() ? ai->second.name : "";
        if (inst != installed.end()) {
            if (name.empty()) name = inst->second.name;
            // An installed app: a game unless appinfo says otherwise or it is one of Steam's tools.
            if (!type.empty() && type != "game" && type != "demo" && type != "application") continue;
        } else if (type != "game") {
            continue;   // owned but not installed: only what appinfo calls a game (no DLC, tools, videos)
        }
        if (name.empty() || steamTool(name)) continue;
        StoreGame g;
        g.store = "steam";
        g.id = std::to_string(id);
        g.title = name;
        g.via = "Steam";
        g.installed = inst != installed.end() && inst->second.done;
        if (g.installed) g.sizeBytes = inst->second.size;
        g.playUri = "steam://rungameid/" + g.id;
        g.installUri = "steam://install/" + g.id;
        g.storeUri = "steam://store/" + g.id;
        g.coverPath = localCover(cacheDir, g.id);
        if (g.coverPath.empty()) g.coverUrl = std::string(kSteamAssets) + g.id + "/library_600x900.jpg";
        games.push_back(std::move(g));
    }
    return games;
}

}  // namespace Stores
