#include "StoreLibrary.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <map>
#include <mutex>
#include <thread>

#include <json-c/json.h>

#if defined(PLUNDER_PLATFORM_LINUX)
#include <gio/gio.h>
#include <sys/wait.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

#include "HeroicStore.h"
#include "LutrisStore.h"
#include "SteamStore.h"
#include "Vdf.h"
#include "WindowsStores.h"

namespace Stores {

std::string StoreName(const std::string& store) {
    static const std::map<std::string, std::string> names = {
        {"steam", "Steam"}, {"epic", "Epic Games"}, {"gog", "GOG"}, {"amazon", "Amazon Games"}, {"ea", "EA"},
        {"ubisoft", "Ubisoft"}, {"itch", "itch.io"}, {"humble", "Humble"}, {"battlenet", "Battle.net"}, {"lutris", "Lutris"}};
    auto it = names.find(store);
    return it == names.end() ? store : it->second;
}

int StoreOrder(const std::string& store) {
    static const char* order[] = {"steam", "epic", "gog", "ea", "ubisoft", "itch", "amazon", "humble", "battlenet", "lutris"};
    for (int i = 0; i < (int)(sizeof order / sizeof *order); ++i) if (store == order[i]) return i;
    return 100;
}

bool Supported() {
#if defined(PLUNDER_PLATFORM_LINUX) || defined(_WIN32)
    return true;
#else
    return false;
#endif
}

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
}  // namespace

std::vector<StoreGame> Merge(const std::vector<std::vector<StoreGame>>& sources) {
    std::vector<StoreGame> out;
    std::map<std::string, size_t> at;   // key -> index in out
    for (const auto& src : sources) {
        for (const auto& g : src) {
            auto it = at.find(g.key());
            if (it == at.end()) { at[g.key()] = out.size(); out.push_back(g); continue; }
            StoreGame& have = out[it->second];
            if (g.installed && !have.installed) {   // the copy that is installed starts the game
                have.installed = true;
                have.playUri = g.playUri;
                have.sizeBytes = g.sizeBytes;
                have.via = g.via;
            }
            if (have.playUri.empty()) have.playUri = g.playUri;
            if (have.installUri.empty()) have.installUri = g.installUri;
            if (have.storeUri.empty()) have.storeUri = g.storeUri;
            if (have.coverPath.empty()) have.coverPath = g.coverPath;
            if (have.coverUrl.empty() && have.coverPath.empty()) have.coverUrl = g.coverUrl;
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const StoreGame& a, const StoreGame& b) {
        const int oa = StoreOrder(a.store), ob = StoreOrder(b.store);
        if (oa != ob) return oa < ob;
        if (a.store != b.store) return a.store < b.store;
        return lower(a.title) < lower(b.title);
    });
    return out;
}

std::vector<StoreGame> ReadAll(const std::string& home, const char* xdgConfigHome, const char* xdgDataHome) {
    std::vector<std::vector<StoreGame>> sources;
    for (const auto& root : SteamRoots(home)) sources.push_back(ReadSteam(root));
    for (const auto& dir : HeroicConfigDirs(home, xdgConfigHome)) sources.push_back(ReadHeroic(dir));
    std::vector<std::string> covers;
    for (const auto& dir : LutrisDataDirs(home, xdgDataHome)) covers.push_back(dir + "/coverart");
    if (!home.empty()) {
        covers.push_back(home + "/.cache/lutris/coverart");
        covers.push_back(home + "/.var/app/net.lutris.Lutris/cache/lutris/coverart");
        // The art Lutris caches for the stores' libraries it syncs (by the store's slug): Epic's
        // tall box art, Ubisoft's covers, GOG's banners.
        for (const char* cache : {"/.cache/lutris", "/.var/app/net.lutris.Lutris/cache/lutris"})
            for (const char* sub : {"/egs/game_box_tall", "/ubisoft/covers", "/gog/banners/large"})
                covers.push_back(home + cache + sub);
    }
    for (const auto& dir : LutrisDataDirs(home, xdgDataHome)) sources.push_back(ReadLutris(dir, covers));
    return Merge(sources);
}

// ---- The app's list ----
namespace {
struct State {
    std::mutex m;
    std::vector<StoreGame> games;
    std::atomic<unsigned> version{0};
    std::atomic<bool> loading{false};
    bool fixture = false;
};
State& state() {
    static State s;
    return s;
}
}  // namespace

void Refresh() {
    State& s = state();
    if (!Supported() || s.fixture) return;
    bool expected = false;
    if (!s.loading.compare_exchange_strong(expected, true)) return;   // a read is running
    std::thread([&s]() {
#if defined(_WIN32)
        auto env = [](const char* name) { const char* v = std::getenv(name); return std::string(v ? v : ""); };
        WindowsDirs dirs;
        dirs.programData = env("ProgramData");
        dirs.appData = env("APPDATA");
        dirs.localAppData = env("LOCALAPPDATA");
        dirs.programFilesX86 = env("ProgramFiles(x86)");
        std::vector<StoreGame> games = Merge(ReadWindowsSources(dirs, ReadWindowsRegistry()));
#else
        const char* home = std::getenv("HOME");
        std::vector<StoreGame> games = ReadAll(home ? home : "", std::getenv("XDG_CONFIG_HOME"), std::getenv("XDG_DATA_HOME"));
#endif
        {
            std::lock_guard<std::mutex> l(s.m);
            s.games = std::move(games);
        }
        ++s.version;
        s.loading = false;
    }).detach();
}

std::vector<StoreGame> Games() {
    State& s = state();
    std::lock_guard<std::mutex> l(s.m);
    return s.games;
}

unsigned Version() { return state().version; }
bool Loading() { return state().loading; }

bool LoadFixture(const std::string& path, const std::string& dir) {
    std::string text;
    if (!ReadWholeFile(path, text)) return false;
    json_object* root = json_tokener_parse(text.c_str());
    if (!root || !json_object_is_type(root, json_type_array)) { if (root) json_object_put(root); return false; }
    auto str = [](json_object* o, const char* k) {
        json_object* v = nullptr;
        return json_object_object_get_ex(o, k, &v) && json_object_is_type(v, json_type_string) ? std::string(json_object_get_string(v)) : "";
    };
    std::vector<StoreGame> games;
    for (size_t i = 0; i < json_object_array_length(root); ++i) {
        json_object* o = json_object_array_get_idx(root, i);
        StoreGame g;
        g.store = str(o, "store");
        g.id = str(o, "id");
        g.title = str(o, "title");
        g.via = str(o, "via");
        g.coverPath = str(o, "cover");
        if (g.coverPath.rfind("@DIR@", 0) == 0) g.coverPath = dir + g.coverPath.substr(5);
        json_object* v = nullptr;
        g.installed = json_object_object_get_ex(o, "installed", &v) && json_object_get_boolean(v);
        if (json_object_object_get_ex(o, "size", &v)) g.sizeBytes = json_object_get_int64(v);
        g.playUri = str(o, "play");
        g.installUri = str(o, "install");
        g.storeUri = str(o, "storePage");
        games.push_back(std::move(g));
    }
    json_object_put(root);
    State& s = state();
    {
        std::lock_guard<std::mutex> l(s.m);
        s.games = Merge({games});
        s.fixture = true;
    }
    ++s.version;
    return true;
}

bool LaunchableUri(const std::string& uri) {
#if defined(_WIN32)
    if (uri.rfind("run:", 0) == 0) {
        std::string exe, args, dir;
        return ParseRunUri(uri, exe, args, dir);
    }
    static const char* schemes[] = {"steam://", "heroic://", "https://", "http://", "com.epicgames.launcher://",
                                    "itch://", "uplay://", "origin2://"};
#else
    static const char* schemes[] = {"steam://", "heroic://", "lutris:", "https://", "http://"};
#endif
    for (const char* scheme : schemes)
        if (uri.rfind(scheme, 0) == 0 && uri.size() > std::string(scheme).size()) {
            // One argument to xdg-open, nothing a shell or a handler could read as an option.
            for (unsigned char c : uri) if (c < 0x20 || c == 0x7f) return false;
            return true;
        }
    return false;
}

std::string LauncherScheme(const std::string& uri) {
    for (const char* scheme : {"steam", "heroic", "lutris"}) {
        const std::string s = scheme;
        if (uri.compare(0, s.size() + 1, s + ":") == 0) return s;
    }
    return "";
}

std::string MissingLauncherError(const std::string& uri) {
    const std::string s = LauncherScheme(uri);
    const std::string name = s == "steam" ? "Steam" : s == "heroic" ? "Heroic" : s == "lutris" ? "Lutris" : "The launcher";
    return name + " isn't installed, so it can't start this game.";
}

bool Launch(const std::string& uri, std::string& error) {
    if (!LaunchableUri(uri)) { error = "Plunder can't open that link."; return false; }
#if defined(PLUNDER_PLATFORM_LINUX)
    // Nothing opens the launcher's links (it isn't installed, or was removed and left its files):
    // say so, as xdg-open would fail without a word. In the Flatpak the portal decides, with the
    // host's handlers, which the sandbox can't see.
    const std::string scheme = LauncherScheme(uri);
    if (!scheme.empty() && access("/.flatpak-info", F_OK) != 0) {
        GAppInfo* handler = g_app_info_get_default_for_uri_scheme(scheme.c_str());
        if (!handler) { error = MissingLauncherError(uri); return false; }
        g_object_unref(handler);
    }
    // xdg-open, detached: a child that starts it in its own session and leaves at once, so the
    // launcher outlives nothing of Plunder's and leaves no zombie.
    const pid_t pid = fork();
    if (pid < 0) { error = "Couldn't start the launcher."; return false; }
    if (pid == 0) {
        setsid();
        if (fork() == 0) {
            execlp("xdg-open", "xdg-open", uri.c_str(), (char*)nullptr);
            _exit(127);
        }
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return true;
#elif defined(_WIN32)
    auto wide = [](const std::string& t) {
        if (t.empty()) return std::wstring();
        const int n = MultiByteToWideChar(CP_UTF8, 0, t.c_str(), (int)t.size(), nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, t.c_str(), (int)t.size(), &w[0], n);
        return w;
    };
    std::string file = uri, args, dir;
    if (uri.rfind("run:", 0) == 0) ParseRunUri(uri, file, args, dir);
    // ShellExecute hands a URI to its registered launcher, or starts a launcher's program.
    const std::wstring wfile = wide(file), wargs = wide(args), wdir = wide(dir);
    const HINSTANCE r = ShellExecuteW(nullptr, L"open", wfile.c_str(), wargs.empty() ? nullptr : wargs.c_str(),
                                      wdir.empty() ? nullptr : wdir.c_str(), SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        error = (INT_PTR)r == SE_ERR_NOASSOC ? "The launcher for this game isn't installed." : "Couldn't start the launcher.";
        return false;
    }
    return true;
#else
    (void)uri;
    error = "Starting store games works on Linux and Windows for now.";
    return false;
#endif
}

}  // namespace Stores
