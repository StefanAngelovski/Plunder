#include <atomic>
#include "Platform.h"

#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

#include <SDL2/SDL.h>
#include <json-c/json.h>

#include "../scraper/engine/Blacklist.h"

// Every console is listed (Knulli, Android, Linux and Windows desktops), and with ES-DE's folder
// names (Android, Linux, Windows: what ES-DE and EmuDeck use).
#if defined(PLUNDER_PLATFORM_KNULLI) || defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || \
    defined(PLUNDER_PLATFORM_WINDOWS)
#define PLUNDER_ALL_CONSOLES 1
#endif
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
#define PLUNDER_ESDE_FOLDERS 1
#endif

#if defined(PLUNDER_PLATFORM_WINDOWS)
#include <windows.h>
#include <commdlg.h>
#include <mutex>
#include <thread>
#include <dirent.h>
#include <fstream>
#include "../net/Http.h"
#include "Desktop.h"
#include <memory>
#include "WebPages.h"
#include "WinWeb.h"
#endif

#if defined(PLUNDER_PLATFORM_LINUX)
#include <dirent.h>
#include <fstream>
#include "../net/Http.h"
#include "Desktop.h"
#include <memory>
#include <mutex>
#include "LinuxWeb.h"
#include "WebPages.h"
#endif

#if defined(PLUNDER_PLATFORM_ANDROID)
#include <SDL2/SDL_system.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>
#include <mutex>
#include <thread>
#include <json-c/json.h>
#include <fstream>
#include "../net/Http.h"
#endif

namespace Platform {
namespace {

bool isDir(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

#if defined(PLUNDER_ALL_CONSOLES)

// Trimui folder name -> Knulli (Batocera) system folder. Consoles Knulli has no
// system for (3DO, PC-FX, Enterprise) are left out.
const std::unordered_map<std::string, std::string> kFolders = {
    {"AMIGA", "amiga500"},        {"ATARI2600", "atari2600"},     {"ATARI5200", "atari5200"},
    {"ATARI7800", "atari7800"},   {"ATARI800", "atari800"},       {"ATARIST", "atarist"},
    {"C64", "c64"},               {"CHANNELF", "channelf"},       {"COLECO", "colecovision"},
    {"CPC", "amstradcpc"},        {"CPET", "pet"},                {"CPS1", "fbneo"},
    {"CPS2", "fbneo"},            {"CPS3", "fbneo"},              {"DC", "dreamcast"},
    {"DOS", "dos"},               {"FC", "nes"},                  {"FDS", "fds"},
    {"GB", "gb"},                 {"GBA", "gba"},                 {"GBC", "gbc"},
    {"GG", "gamegear"},           {"INTELLIVISION", "intellivision"}, {"LYNX", "lynx"},
    {"MAME", "mame"},             {"MD", "megadrive"},            {"MS", "mastersystem"},
    {"MSX", "msx1"},              {"MSX2", "msx2"},               {"N64", "n64"},
    {"NAOMI", "naomi"},           {"NDS", "nds"},                 {"NEOGEO", "neogeo"},
    {"NGC", "ngpc"},              {"NGP", "ngp"},                 {"PCE", "pcengine"},
    {"POKEMINI", "pokemini"},     {"PS", "psx"},                  {"PSP", "psp"},
    {"SAMCOUPE", "samcoupe"},     {"SATELLAVIEW", "satellaview"}, {"SATURN", "saturn"},
    {"SCUMMVM", "scummvm"},       {"SEGA32X", "sega32x"},         {"SEGACD", "segacd"},
    {"SFC", "snes"},              {"SFX", "supergrafx"},          {"SG1000", "sg1000"},
    {"SUFAMI", "sufami"},         {"SUPERVISION", "supervision"}, {"TURBODUO", "pcenginecd"},
    {"VB", "virtualboy"},         {"VECTREX", "vectrex"},         {"VIC20", "c20"},
    {"VIDEOPAC", "o2em"},         {"WS", "wswan"},                {"WSC", "wswanc"},
    {"X68000", "x68000"},         {"ZXS", "zxspectrum"},
    // Listed only on Knulli / Android (full access)
    {"PS2", "ps2"}, {"PS3", "ps3"}, {"PS4", "ps4"}, {"PSV", "psvita"}, {"GAMECUBE", "gamecube"}, {"WII", "wii"},
    {"WIIU", "wiiu"}, {"SWITCH", "switch"}, {"3DS", "3ds"}, {"XBOX", "xbox"}, {"XBOX360", "xbox360"}, {"PC", "windows"},
    {"JAGUAR", "jaguar"}, {"NEOCD", "neogeocd"}, {"APPLE2", "apple2"}, {"APPLE2GS", "apple2gs"},
    {"ARCHIMEDES", "archimedes"}, {"ELECTRON", "electron"}, {"ATOM", "atom"}, {"BBC", "bbc"}, {"GX4000", "gx4000"},
    {"ASTROCADE", "astrocde"}, {"CAMPLYNX", "camplynx"}, {"PV1000", "pv1000"}, {"CDI", "cdi"}, {"ADAM", "adam"},
    {"PLUS4", "cplus4"}, {"ARCADIA", "arcadia"}, {"SCV", "scv"}, {"FM7", "fm7"}, {"SUPERACAN", "supracan"},
    {"GAMATE", "gamate"}, {"GAMECOM", "gamecom"}, {"GMASTER", "gmaster"}, {"GP32", "gp32"}, {"NGAGE", "ngage"},
    {"PICO", "pico"}, {"ZX81", "zx81"}, {"COCO", "coco"}, {"ORIC", "oric"}, {"THOMSON", "thomson"}, {"TI99", "ti99"},
    {"CREATIVISION", "crvision"}, {"LASER310", "laser310"}, {"VSMILE", "vsmile"}, {"ADVISION", "advision"},
};


#endif

#if defined(PLUNDER_PLATFORM_KNULLI)

const char* kName = "Knulli";
const char* kDefaultAppDir = "/userdata/roms/ports/Plunder";
const char* kReleaseAsset = "Plunder_Knulli.zip";
const std::vector<std::string> kRomRoots = {"/userdata/roms"};

#elif defined(PLUNDER_PLATFORM_ANDROID)

const char* kName = "Android";
const char* kDefaultAppDir = "/data/local/tmp/plunder";   // only if SDL can't tell
const char* kReleaseAsset = "Plunder.apk";
const char* kDefaultRomRoot = "/storage/emulated/0/ROMs";

#elif defined(PLUNDER_PLATFORM_LINUX)

const char* kName = "Linux";
const char* kReleaseAsset = "";   // updated by the package manager / Flatpak, not the app

#elif defined(PLUNDER_PLATFORM_WINDOWS)

const char* kName = "Windows";
const char* kReleaseAsset = "Plunder_Windows.zip";

#else  // Trimui stock OS / CrossMix

const char* kName = "Trimui";
const char* kDefaultAppDir = "/mnt/SDCARD/Apps/Plunder";
const char* kReleaseAsset = "Plunder.zip";
const std::vector<std::string> kRomRoots = {"/mnt/SDCARD/Roms", "/mnt/SDCARD/ROMS", "Roms", "ROMS", "../Roms", "../ROMS"};

#endif

#if defined(PLUNDER_ESDE_FOLDERS)
// ES-DE (the usual Android frontend, and EmuDeck's) names, where they differ from Knulli's.
const std::unordered_map<std::string, std::string> kAndroidFolders = {
    {"AMIGA", "amiga"}, {"SG1000", "sg-1000"}, {"VIC20", "vic20"}, {"VIDEOPAC", "odyssey2"},
    {"WS", "wonderswan"}, {"WSC", "wonderswancolor"},
    {"GAMECUBE", "gc"}, {"3DS", "n3ds"}, {"JAGUAR", "atarijaguar"}, {"BBC", "bbcmicro"}, {"CDI", "cdimono1"},
    {"PLUS4", "plus4"}, {"PICO", "segapico"},
};
#endif

}  // namespace

const char* Name() { return kName; }

bool UseSystemKeyboard() {
#if defined(PLUNDER_PLATFORM_ANDROID)
    return true;
#else
    // The screenshot harness: PLUNDER_SYSTEM_KEYBOARD=1 draws Android's panel instead of the keys.
    static const bool forced = std::getenv("PLUNDER_SYSTEM_KEYBOARD") != nullptr;
    return forced;
#endif
}

unsigned WindowFlags() {
#if defined(PLUNDER_PLATFORM_ANDROID)
    return SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN;
#elif defined(PLUNDER_PLATFORM_WINDOWS)
    return SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;   // a window (F11: fullscreen)
#elif defined(PLUNDER_PLATFORM_LINUX)
    // A window on a desktop (F11: fullscreen); fullscreen on a Steam Deck.
    return SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | (HasBuiltInGamepad() ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#else
    return SDL_WINDOW_SHOWN;
#endif
}
const char* ReleaseAsset() { return kReleaseAsset; }

bool SelfUpdates() {
#if defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // Windows: not yet (the running .exe and its DLLs can't be replaced in place); the
    // update check still tells about a new release.
    return false;
#else
    return true;
#endif
}

namespace {
void makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0775);
}

// The folder holding the running binary ("" if unknown).
std::string exeDir() {
#if defined(PLUNDER_PLATFORM_WINDOWS)
    char buf[MAX_PATH * 4];   // UTF-8 (the manifest's code page)
    const DWORD n = GetModuleFileNameA(nullptr, buf, sizeof(buf));
    if (n == 0 || n >= sizeof(buf)) return "";
    const std::string exe = Desktop::ForwardSlashes(std::string(buf, n));
    const size_t slash = exe.find_last_of('/');
    return slash != std::string::npos && slash > 0 ? exe.substr(0, slash) : "";
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return "";
    std::string exe(buf, (size_t)n);
    size_t slash = exe.find_last_of('/');
    return slash != std::string::npos && slash > 0 ? exe.substr(0, slash) : "";
#endif
}
}  // namespace

const std::string& AppDir() {
    static const std::string dir = [] {
#if defined(PLUNDER_PLATFORM_ANDROID)
        const char* internal = SDL_AndroidGetInternalStoragePath();
        return std::string(internal ? internal : kDefaultAppDir);
#elif defined(PLUNDER_PLATFORM_LINUX)
        // ~/.local/share/Plunder (XDG); the binary's folder if there's no usable home.
        std::string data = Desktop::DataDir(std::getenv("XDG_DATA_HOME"), std::getenv("HOME"));
        if (!data.empty()) {
            makeDirs(data);
            if (isDir(data)) return data;
        }
        const std::string exe = exeDir();
        return exe.empty() ? std::string(".") : exe;
#elif defined(PLUNDER_PLATFORM_WINDOWS)
        // %LOCALAPPDATA%\Plunder; the exe's folder if there's none.
        std::string data = Desktop::WindowsDataDir(std::getenv("LOCALAPPDATA"));
        if (!data.empty()) {
            makeDirs(data);
            if (isDir(data)) return data;
        }
        const std::string exe = exeDir();
        return exe.empty() ? std::string(".") : exe;
#else
        const std::string exe = exeDir();
        return exe.empty() ? std::string(kDefaultAppDir) : exe;
#endif
    }();
    return dir;
}

std::string AppPath(const std::string& relative) { return AppDir() + "/" + relative; }

std::string RomFolder(const std::string& consoleId) {
    // "@name": a console with no known id, listed on Knulli / Android only.
    if (!consoleId.empty() && consoleId[0] == '@') {
#if defined(PLUNDER_ALL_CONSOLES)
        return consoleId.substr(1);
#else
        return "";
#endif
    }
#if defined(PLUNDER_ESDE_FOLDERS)
    auto custom = kAndroidFolders.find(consoleId);
    if (custom != kAndroidFolders.end()) return custom->second;
#endif
#if defined(PLUNDER_ALL_CONSOLES)
    auto it = kFolders.find(consoleId);
    return it == kFolders.end() ? "" : it->second;
#else
    return consoleId;
#endif
}

namespace {
std::string trimSlashes(std::string path) {
#if defined(PLUNDER_PLATFORM_WINDOWS)
    path = Desktop::ForwardSlashes(path);   // a folder typed into config.json as D:\ROMs\gba
#endif
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

#if defined(PLUNDER_PLATFORM_ANDROID)
// ROM root: "rom_folder" in config.json, else /storage/emulated/0/ROMs.
std::string romRoot() {
    std::string root = kDefaultRomRoot;
    if (json_object* cfg = json_object_from_file(AppPath("config.json").c_str())) {
        json_object* v = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folder", &v) && json_object_get_string_len(v) > 0)
            root = json_object_get_string(v);
        json_object_put(cfg);
    }
    return trimSlashes(root);
}
#elif defined(PLUNDER_PLATFORM_LINUX)
// ROM root: "rom_folder" in config.json, else ~/Emulation/roms (EmuDeck's).
std::string romRoot() {
    std::string configured;
    if (json_object* cfg = json_object_from_file(AppPath("config.json").c_str())) {
        json_object* v = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folder", &v) && json_object_get_string_len(v) > 0)
            configured = json_object_get_string(v);
        json_object_put(cfg);
    }
    return Desktop::RomRoot(configured, std::getenv("HOME"));
}
#elif defined(PLUNDER_PLATFORM_WINDOWS)
// ROM root: "rom_folder" in config.json, else %USERPROFILE%\Emulation\roms (EmuDeck's layout).
std::string romRoot() {
    std::string configured;
    if (json_object* cfg = json_object_from_file(AppPath("config.json").c_str())) {
        json_object* v = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folder", &v) && json_object_get_string_len(v) > 0)
            configured = json_object_get_string(v);
        json_object_put(cfg);
    }
    const char* profile = std::getenv("USERPROFILE");
    const std::string home = profile ? Desktop::ForwardSlashes(profile) : "";
    return Desktop::RomRoot(Desktop::ForwardSlashes(configured), home.empty() ? nullptr : home.c_str());
}
#endif
}  // namespace

std::string DefaultRomDir(const std::string& consoleId) {
    std::string folder = RomFolder(consoleId);
    if (folder.empty()) return "";
#if defined(PLUNDER_ESDE_FOLDERS)
    const std::string root = romRoot();
    return root.empty() ? "" : root + "/" + folder;
#else
    for (const auto& root : kRomRoots) {
        std::string dir = root + "/" + folder;
        if (isDir(dir)) return dir;
    }
    return kRomRoots.front() + "/" + folder;
#endif
}

namespace {
std::string storedRomDir(const std::string& consoleId) {
    std::string path;
    if (json_object* cfg = json_object_from_file(AppPath("config.json").c_str())) {
        json_object *folders = nullptr, *v = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folders", &folders) && json_object_is_type(folders, json_type_object) &&
            json_object_object_get_ex(folders, consoleId.c_str(), &v))
            path = json_object_get_string(v);
        json_object_put(cfg);
    }
    return trimSlashes(path);
}
}  // namespace

std::string CustomRomDir(const std::string& consoleId) {
    std::string path = storedRomDir(consoleId);
#if defined(PLUNDER_ALL_CONSOLES)
    // A console filed under its own name ("@windows", from FitGirl) has no row in ROM
    // Folders; it uses the custom folder of the known console whose usual folder has that
    // name (PC -> "windows").
    if (path.empty() && consoleId.size() > 1 && consoleId[0] == '@') {
        auto lower = [](std::string t) {
            for (char& c : t) c = (char)std::tolower((unsigned char)c);
            return t;
        };
        const std::string folder = lower(consoleId.substr(1));
        for (const auto& known : kFolders) {
            if (lower(RomFolder(known.first)) != folder) continue;
            path = storedRomDir(known.first);
            if (!path.empty()) break;
        }
    }
#endif
    return path;
}

bool SetCustomRomDir(const std::string& consoleId, const std::string& path) {
    json_object* cfg = json_object_from_file(AppPath("config.json").c_str());
    if (!cfg || !json_object_is_type(cfg, json_type_object)) {
        if (cfg) json_object_put(cfg);
        cfg = json_object_new_object();
    }
    json_object* folders = nullptr;
    if (!json_object_object_get_ex(cfg, "rom_folders", &folders) || !json_object_is_type(folders, json_type_object)) {
        folders = json_object_new_object();
        json_object_object_add(cfg, "rom_folders", folders);
    }
    std::string clean = trimSlashes(path);
    if (clean.empty()) json_object_object_del(folders, consoleId.c_str());
    else json_object_object_add(folders, consoleId.c_str(), json_object_new_string(clean.c_str()));
    bool ok = json_object_to_file_ext(AppPath("config.json").c_str(), cfg, JSON_C_TO_STRING_PRETTY) == 0;
    json_object_put(cfg);
    return ok;
}

std::string RomDir(const std::string& consoleId) {
    std::string custom = CustomRomDir(consoleId);
    if (!custom.empty()) {
        makeDirs(custom);
        return isDir(custom) ? custom : "";
    }
#if defined(PLUNDER_ESDE_FOLDERS)
    // No preinstalled folders on Android and desktops: create the console's folder on first use.
    std::string dir = DefaultRomDir(consoleId);
    if (dir.empty()) return "";
    makeDirs(dir);
    return isDir(dir) ? dir : "";
#else
    std::string folder = RomFolder(consoleId);
    if (folder.empty()) return "";
    for (const auto& root : kRomRoots) {
        std::string dir = root + "/" + folder;
        if (isDir(dir)) return dir;
    }
#if defined(PLUNDER_PLATFORM_KNULLI)
    // Every console is listed on Knulli: create a missing system folder
    // (devices that can't run a console simply have no folder for it yet).
    std::string dir = kRomRoots.front() + "/" + folder;
    makeDirs(dir);
    if (isDir(dir)) return dir;
#endif
    return "";
#endif
}

void RomsChanged() {
#if defined(PLUNDER_PLATFORM_KNULLI)
    // ports/Plunder.sh asks EmulationStation to reload its game lists once the
    // app exits (reloading while Plunder is on screen could take the display back).
    if (FILE* f = std::fopen(AppPath(".roms_changed").c_str(), "w")) std::fclose(f);
#endif
}

#if defined(PLUNDER_PLATFORM_ANDROID)

namespace {
// The APK's assets, read through Android's asset manager. (SDL_RWFromFile is no
// good here: for a relative path it prefers the app folder, i.e. the very
// copy being replaced.)
AAssetManager* assetManager() {
    static AAssetManager* manager = [] () -> AAssetManager* {
        JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
        jobject activity = (jobject)SDL_AndroidGetActivity();
        if (!env || !activity) return nullptr;
        jclass cls = env->GetObjectClass(activity);
        jmethodID getAssets = env->GetMethodID(cls, "getAssets", "()Landroid/content/res/AssetManager;");
        jobject assets = getAssets ? env->CallObjectMethod(activity, getAssets) : nullptr;
        AAssetManager* m = nullptr;
        if (assets) {
            jobject global = env->NewGlobalRef(assets);   // keeps the manager alive for the process
            m = AAssetManager_fromJava(env, global);
            env->DeleteLocalRef(assets);
        }
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return m;
    }();
    return manager;
}

bool readAsset(const std::string& name, std::string& out) {
    AAssetManager* m = assetManager();
    AAsset* asset = m ? AAssetManager_open(m, name.c_str(), AASSET_MODE_STREAMING) : nullptr;
    if (!asset) return false;
    out.clear();
    char buf[65536];
    int n;
    while ((n = AAsset_read(asset, buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
    bool ok = n == 0 && (off_t)out.size() == AAsset_getLength(asset);
    AAsset_close(asset);
    return ok;
}

// Copies one file out of the APK's assets into the app folder (via a temp file,
// so an interrupted copy never leaves a broken file behind).
bool extractAsset(const std::string& name) {
    std::string data;
    if (!readAsset(name, data)) return false;
    std::string out = AppPath(name);
    size_t slash = out.find_last_of('/');
    if (slash != std::string::npos) makeDirs(out.substr(0, slash));
    std::string tmp = out + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) ok = std::rename(tmp.c_str(), out.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

// Calls a static method of PlunderActivity (android/app/src/main/java).
bool callActivity(const char* method, const char* signature, const std::string& arg) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity) return false;
    jclass cls = env->GetObjectClass(activity);
    jmethodID id = env->GetStaticMethodID(cls, method, signature);
    bool ok = false;
    if (id) {
        jstring jarg = env->NewStringUTF(arg.c_str());
        ok = env->CallStaticBooleanMethod(cls, id, jarg);
        env->DeleteLocalRef(jarg);
    }
    if (env->ExceptionCheck()) { env->ExceptionClear(); ok = false; }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return ok;
}

// Android drops stdout/stderr: forward them to logcat (tag "Plunder") so the
// app's [Http]/[Download]/... messages can be read with `adb logcat -s Plunder`.
void redirectOutputToLogcat() {
    static int pipeFds[2];
    if (pipe(pipeFds) != 0) return;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    dup2(pipeFds[1], STDOUT_FILENO);
    dup2(pipeFds[1], STDERR_FILENO);
    std::thread([] {
        char buf[1024];
        std::string line;
        ssize_t n;
        while ((n = read(pipeFds[0], buf, sizeof(buf))) > 0) {
            line.append(buf, (size_t)n);
            size_t nl;
            while ((nl = line.find('\n')) != std::string::npos) {
                __android_log_write(ANDROID_LOG_INFO, "Plunder", line.substr(0, nl).c_str());
                line.erase(0, nl + 1);
            }
        }
    }).detach();
}
}  // namespace

void Init() {
    redirectOutputToLogcat();
    Blacklist::SetEnabled(false);   // every console is listed on Android
    Blacklist::SetAndroidOnlyShown(true);   // and the Android-only ones (Windows games, ...)
    // assets.list (written by android/build.sh): first line identifies the
    // build, then one file per line. Unpack again whenever the build changes.
    std::string index;
    if (!readAsset("assets.list", index)) SDL_Log("[Platform] assets.list missing from the APK");
    std::string stamp = index.substr(0, index.find('\n'));
    std::string stampPath = AppPath(".assets_build");
    std::string current;
    std::getline(std::ifstream(stampPath), current);
    if (!index.empty() && current != stamp) {
        size_t start = index.find('\n');
        bool ok = true;
        int unpacked = 0;
        while (start != std::string::npos && start + 1 < index.size()) {
            size_t end = index.find('\n', start + 1);
            std::string name = index.substr(start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
            if (!name.empty() && !extractAsset(name)) { SDL_Log("[Platform] couldn't unpack %s", name.c_str()); ok = false; }
            else if (!name.empty()) ++unpacked;
            start = end;
        }
        if (ok) std::ofstream(stampPath) << stamp << "\n";
        SDL_Log("[Platform] unpacked %d files for %s%s", unpacked, stamp.c_str(), ok ? "" : " (some failed, will retry)");
    }
    if (chdir(AppDir().c_str()) != 0) SDL_Log("[Platform] chdir %s failed", AppDir().c_str());
    Http::SetCaBundle(AppPath("res/cacert.pem"));
}

namespace {
std::mutex g_pickMutex;
bool g_pickReady = false, g_pickCanceled = false;
std::string g_pickKey, g_pickPath;

std::string fromJava(JNIEnv* env, jstring s) {
    if (!s) return "";
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(s, chars);
    return out;
}
}  // namespace

bool CanPickFolder() { return true; }

void PickFolder(const std::string& key) {
    if (!callActivity("pickFolder", "(Ljava/lang/String;)Z", key)) {
        std::lock_guard<std::mutex> lock(g_pickMutex);
        g_pickReady = true;
        g_pickCanceled = false;
        g_pickKey = key;
        g_pickPath.clear();
    }
}

bool TakePickedFolder(std::string& key, std::string& path, bool& canceled) {
    std::lock_guard<std::mutex> lock(g_pickMutex);
    if (!g_pickReady) return false;
    g_pickReady = false;
    key = g_pickKey;
    path = g_pickPath;
    canceled = g_pickCanceled;
    return true;
}

std::mutex g_verifyMutex;
bool g_verifyReady = false;
std::string g_verifySession;

bool CanVerifyInBrowser() { return true; }

void VerifyInBrowser(const std::string& url) {
    if (!callActivity("verifyInBrowser", "(Ljava/lang/String;)Z", url)) {
        std::lock_guard<std::mutex> lock(g_verifyMutex);
        g_verifyReady = true;
        g_verifySession.clear();
    }
}

bool TakeVerifyResult(std::string& session) {
    std::lock_guard<std::mutex> lock(g_verifyMutex);
    if (!g_verifyReady) return false;
    g_verifyReady = false;
    session = g_verifySession;
    g_verifySession.clear();
    return true;
}

std::mutex g_hostCheckMutex;
bool g_hostCheckReady = false;
bool g_hostCheckPassed = false;
std::string g_hostCheckCookies;
std::string g_hostCheckAgent;

void PassHostCheck(const std::string& url) {
    {   // a new check starts clean: drop any result nobody took
        std::lock_guard<std::mutex> lock(g_hostCheckMutex);
        g_hostCheckReady = false;
        g_hostCheckPassed = false;
        g_hostCheckCookies.clear();
        g_hostCheckAgent.clear();
    }
    if (!callActivity("passHostCheck", "(Ljava/lang/String;)Z", url)) {
        std::lock_guard<std::mutex> lock(g_hostCheckMutex);
        g_hostCheckReady = true;
        g_hostCheckPassed = false;
        g_hostCheckCookies.clear();
        g_hostCheckAgent.clear();
    }
}

bool TakeHostCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    std::lock_guard<std::mutex> lock(g_hostCheckMutex);
    if (!g_hostCheckReady) return false;
    g_hostCheckReady = false;
    cookies = g_hostCheckCookies;
    userAgent = g_hostCheckAgent;
    passed = g_hostCheckPassed;
    g_hostCheckCookies.clear();
    g_hostCheckAgent.clear();
    return true;
}

// A whole site's check (1337x): the same web view, its own result (nativeSiteChecked).
std::mutex g_siteCheckMutex;
bool g_siteCheckReady = false;
bool g_siteCheckPassed = false;
std::string g_siteCheckCookies;
std::string g_siteCheckAgent;

void PassSiteCheck(const std::string& url, const std::string& barTitle) {
    {
        std::lock_guard<std::mutex> lock(g_siteCheckMutex);
        g_siteCheckReady = false;
        g_siteCheckPassed = false;
        g_siteCheckCookies.clear();
        g_siteCheckAgent.clear();
    }
    bool shown = false;
    if (JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())) {
        jclass cls = env->FindClass("io/github/stefanangelovski/plunder/PlunderActivity");
        jmethodID m = cls ? env->GetStaticMethodID(cls, "passSiteCheck", "(Ljava/lang/String;Ljava/lang/String;)Z") : nullptr;
        if (m) {
            jstring ju = env->NewStringUTF(url.c_str()), jt = env->NewStringUTF(barTitle.c_str());
            shown = env->CallStaticBooleanMethod(cls, m, ju, jt);
            env->DeleteLocalRef(ju);
            env->DeleteLocalRef(jt);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (cls) env->DeleteLocalRef(cls);
    }
    if (!shown) {   // no web view: closed, not passed
        std::lock_guard<std::mutex> lock(g_siteCheckMutex);
        g_siteCheckReady = true;
    }
}

bool TakeSiteCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    std::lock_guard<std::mutex> lock(g_siteCheckMutex);
    if (!g_siteCheckReady) return false;
    g_siteCheckReady = false;
    cookies = g_siteCheckCookies;
    userAgent = g_siteCheckAgent;
    passed = g_siteCheckPassed;
    g_siteCheckCookies.clear();
    g_siteCheckAgent.clear();
    return true;
}

std::atomic<bool> g_openDownloads{false};
std::atomic<bool> g_guide{false};

void DownloadsChanged(int active, int percent, const std::string& text) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();   // attaches this thread if needed
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID id = env->GetStaticMethodID(cls, "downloadsChanged", "(IILjava/lang/String;)Z");
    if (id) {
        jstring jtext = env->NewStringUTF(text.c_str());
        env->CallStaticBooleanMethod(cls, id, (jint)active, (jint)percent, jtext);
        env->DeleteLocalRef(jtext);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

bool TakeOpenDownloadsRequest() { return g_openDownloads.exchange(false); }
bool TakeGuideRequest() { return g_guide.exchange(false); }

void Quit() {
    std::fflush(nullptr);
    std::_Exit(0);   // no static destructors: background threads may still be running
}

void InstallUpdate(const std::string& path) {
    if (!callActivity("installApk", "(Ljava/lang/String;)Z", path)) SDL_Log("[Platform] installApk failed for %s", path.c_str());
}

#else

#if defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
namespace {
// Copies the installed read-only files (fonts, images, sounds, CA bundle: <prefix>/share/plunder)
// into the data folder when the installed build changed (its build-id differs from the one last
// copied), like the Android build unpacks its APK's assets. Other files there are left alone.
bool copyFile(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    if (!in) return false;
    const size_t slash = to.find_last_of('/');
    if (slash != std::string::npos) makeDirs(to.substr(0, slash));
    const std::string tmp = to + ".tmp";
    bool ok;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << in.rdbuf();
        ok = (bool)out;
    }
    if (ok) ok = std::rename(tmp.c_str(), to.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

// `top`: the resource folder itself, where the program's own files (Desktop::IsProgramFile) are
// left out.
bool copyTree(const std::string& from, const std::string& to, int& copied, bool top = false) {
    DIR* d = opendir(from.c_str());
    if (!d) return false;
    bool ok = true;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        const std::string src = from + "/" + name, dst = to + "/" + name;
        if (top && !isDir(src) && Desktop::IsProgramFile(name)) continue;
        if (isDir(src)) ok = copyTree(src, dst, copied) && ok;
        else if (copyFile(src, dst)) ++copied;
        else { SDL_Log("[Platform] couldn't copy %s", src.c_str()); ok = false; }
    }
    closedir(d);
    return ok;
}

void installResources() {
    const std::string exe = exeDir();
    if (exe.empty()) return;
    const std::string res = Desktop::ResourceDir(exe + "/plunder");
    if (res == AppDir()) return;   // running from its own folder: nothing to copy
    std::string build, copied;
    std::getline(std::ifstream(res + "/build-id"), build);
    std::getline(std::ifstream(AppPath(".assets_build")), copied);
    if (build.empty() || build == copied) return;
    int n = 0;
    const bool ok = copyTree(res, AppDir(), n, true);
    // Copies of the program an earlier version made here (Plunder.exe, the DLLs): never used.
    if (DIR* d = opendir(AppDir().c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string name = e->d_name, path = AppPath(name);
            if (name != "." && name != ".." && !isDir(path) && Desktop::IsProgramFile(name)) std::remove(path.c_str());
        }
        closedir(d);
    }
    if (ok) std::ofstream(AppPath(".assets_build")) << build << "\n";
    SDL_Log("[Platform] copied %d files from %s%s", n, res.c_str(), ok ? "" : " (some failed, will retry)");
}
}  // namespace

void Init() {
    Blacklist::SetEnabled(false);           // a PC runs every console
    Blacklist::SetAndroidOnlyShown(true);   // including the ones only Android lists (Windows games, ...)
    installResources();
    if (chdir(AppDir().c_str()) != 0) SDL_Log("[Platform] chdir %s failed", AppDir().c_str());
    Http::SetCaBundle(AppPath("res/cacert.pem"));
}
#else
void Init() {
    // Only the Trimui stock / CrossMix build hides consoles it can't play.
#if defined(PLUNDER_PLATFORM_KNULLI)
    Blacklist::SetEnabled(false);
#else
    Blacklist::SetEnabled(true);
#endif
}
#endif   // PLUNDER_PLATFORM_LINUX || PLUNDER_PLATFORM_WINDOWS

// Like Android's: no static destructors. Detached workers (art and media lookups, the catalog
// refresh, search, the update check, curl) may still be running and would use them as they go.
// main() calls this after the app saved everything (queue, config, recent games) and closed SDL.
void Quit() {
    std::fflush(nullptr);
    std::_Exit(0);
}

bool CanPickFolder() { return false; }
void PickFolder(const std::string&) {}
bool TakePickedFolder(std::string&, std::string&, bool&) { return false; }

#if defined(PLUNDER_PLATFORM_LINUX)
// The checks in the built-in browser (LinuxWeb), as Android's web view does them
// (PlunderActivity.showVerify): the page opens over the app; once it shows it's past the check
// (WebPages::kVimmPassedJs / kHostPassedJs), its cookies come back and it closes. Closed first:
// an empty result. Main thread (the screens' update).
namespace {
struct CheckResult { bool ready = false, passed = false; std::string cookies, userAgent; };
CheckResult g_verify, g_hostCheck, g_siteCheck;

// Each check keeps its own "already reported" flag: a check that replaces an open one reports
// the old one closed (as Android does) without that touching the new one. A late result closes
// only its own page.
void openCheck(const std::string& url, const std::string& title, const char* passedJs, CheckResult& result) {
    result = CheckResult{};
    CheckResult* out = &result;
    auto done = std::make_shared<bool>(false);
    LinuxWeb::OpenUrl(url, WebPointer::Mode::Page, title,
        [out, passedJs, done] {
            const int page = LinuxWeb::PageId();
            LinuxWeb::RunJs(passedJs, [out, done, page](const std::string& r) {
                if (r != "true" || *done) return;
                *done = true;
                const std::string ua = LinuxWeb::UserAgent();
                LinuxWeb::Cookies([out, ua, page](const std::string& cookies) {
                    *out = CheckResult{true, true, cookies, ua};
                    if (LinuxWeb::PageId() == page) LinuxWeb::Close();
                });
            });
        },
        [out, done] {
            if (*done) return;
            *done = true;
            *out = CheckResult{true, false, "", ""};
        });
}
}  // namespace

bool CanVerifyInBrowser() { return LinuxWeb::Available(); }
void VerifyInBrowser(const std::string& url) {
    openCheck(url, "Pass the check, then Plunder continues on its own", WebPages::kVimmPassedJs, g_verify);
}
bool TakeVerifyResult(std::string& session) {
    if (!g_verify.ready) return false;
    session = g_verify.cookies;
    g_verify = CheckResult{};
    return true;
}

void PassHostCheck(const std::string& url) {
    openCheck(url, "Checking FuckingFast \u2014 this usually passes by itself", WebPages::kHostPassedJs, g_hostCheck);
}
bool TakeHostCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    if (!g_hostCheck.ready) return false;
    cookies = g_hostCheck.cookies;   // in memory only (FuckingFast::SetSession)
    userAgent = g_hostCheck.userAgent;
    passed = g_hostCheck.passed;
    g_hostCheck = CheckResult{};
    return true;
}

void PassSiteCheck(const std::string& url, const std::string& barTitle) {
    openCheck(url, barTitle, WebPages::kHostPassedJs, g_siteCheck);
}
bool TakeSiteCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    if (!g_siteCheck.ready) return false;
    cookies = g_siteCheck.cookies;   // in memory only (SiteCheck's session)
    userAgent = g_siteCheck.userAgent;
    passed = g_siteCheck.passed;
    g_siteCheck = CheckResult{};
    return true;
}
#elif defined(PLUNDER_PLATFORM_WINDOWS)
// FuckingFast's check in the built-in browser (WinWeb), as on Linux: the page opens over the
// app; once it shows it's past the check (WebPages::kHostPassedJs), its cookies come back and it
// hides, kept loaded so FuckingFast::Resolve can ask it for the file links (Cloudflare lets only
// that browser through). Closed first, or no WebView2: an empty result. Main thread.
namespace {
struct HostCheck { bool ready = false, passed = false; std::string cookies, userAgent; };
HostCheck g_hostCheck, g_siteCheck;

// The check's page over the app; once past the check its cookies come back and it hides, kept
// loaded: FuckingFast's file links and 1337x's pages are fetched by that page (Cloudflare lets
// only that browser through). Closed first, or no WebView2: an empty result.
void openHostCheck(const std::string& url, const std::string& barTitle, HostCheck& result) {
    result = HostCheck{};
    HostCheck* out = &result;
    auto done = std::make_shared<bool>(false);
    WinWeb::OpenUrl(url, barTitle,
        [out, done] {
            const int page = WinWeb::PageId();
            WinWeb::RunJs(WebPages::kHostPassedJs, [out, done, page](const std::string& r) {
                if (r != "true" || *done || WinWeb::PageId() != page) return;
                *done = true;
                const std::string ua = WinWeb::UserAgent();
                WinWeb::Cookies([out, ua, page](const std::string& cookies) {
                    *out = HostCheck{true, true, cookies, ua};
                    if (WinWeb::PageId() == page) WinWeb::Close(true);   // kept for the fetches
                });
            });
        },
        [out, done] {
            if (*done) return;
            *done = true;
            *out = HostCheck{true, false, "", ""};
        });
}

bool takeHostCheck(HostCheck& result, std::string& cookies, std::string& userAgent, bool& passed) {
    if (!result.ready) return false;
    cookies = result.cookies;   // in memory only
    userAgent = result.userAgent;
    passed = result.passed;
    result = HostCheck{};
    return true;
}
}  // namespace

bool CanVerifyInBrowser() { return false; }   // Vimm's check: not on Windows yet
void VerifyInBrowser(const std::string&) {}
bool TakeVerifyResult(std::string&) { return false; }

void PassHostCheck(const std::string& url) {
    openHostCheck(url, "Checking FuckingFast \u2014 this usually passes by itself", g_hostCheck);
}
bool TakeHostCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    return takeHostCheck(g_hostCheck, cookies, userAgent, passed);
}
void PassSiteCheck(const std::string& url, const std::string& barTitle) { openHostCheck(url, barTitle, g_siteCheck); }
bool TakeSiteCheckResult(std::string& cookies, std::string& userAgent, bool& passed) {
    return takeHostCheck(g_siteCheck, cookies, userAgent, passed);
}
#else
bool CanVerifyInBrowser() { return false; }
void VerifyInBrowser(const std::string&) {}
bool TakeVerifyResult(std::string&) { return false; }

void PassHostCheck(const std::string&) {}
bool TakeHostCheckResult(std::string&, std::string&, bool&) { return false; }
void PassSiteCheck(const std::string&, const std::string&) {}
bool TakeSiteCheckResult(std::string&, std::string&, bool&) { return false; }
#endif

void DownloadsChanged(int, int, const std::string&) {}
bool TakeOpenDownloadsRequest() { return false; }
bool TakeGuideRequest() { return false; }

void InstallUpdate(const std::string&) {
    // launch.sh unpacks the staged zip (see UpdateChecker::writeUpdateMarker) on the next start.
    Quit();
}

#endif

// ---- Opening a .torrent file ----
#if defined(PLUNDER_PLATFORM_LINUX)
namespace {
std::mutex g_pickMutex;
bool g_picking = false, g_pickReady = false, g_pickCanceled = false;
std::string g_pickPath;
}  // namespace

bool CanPickFile() { return LinuxWeb::Available(); }
void PickTorrentFile() {
    {
        std::lock_guard<std::mutex> l(g_pickMutex);
        if (g_picking) return;
        g_picking = true;
    }
    LinuxWeb::PickFile("Open a .torrent file", "Torrent files", "*.torrent", [](const std::string& path) {
        std::lock_guard<std::mutex> l(g_pickMutex);
        g_picking = false;
        g_pickReady = true;
        g_pickPath = path;
        g_pickCanceled = path.empty();
    });
}
bool TakePickedFile(std::string& path, bool& canceled) {
    std::lock_guard<std::mutex> l(g_pickMutex);
    if (!g_pickReady) return false;
    g_pickReady = false;
    path = g_pickPath;
    canceled = g_pickCanceled;
    return true;
}
#elif defined(PLUNDER_PLATFORM_WINDOWS)
// The Windows file dialog, on a worker so the app keeps drawing while it is open.
namespace {
std::mutex g_pickMutex;
bool g_picking = false, g_pickReady = false, g_pickCanceled = false;
std::string g_pickPath;
}  // namespace

bool CanPickFile() { return true; }
void PickTorrentFile() {
    {
        std::lock_guard<std::mutex> l(g_pickMutex);
        if (g_picking) return;
        g_picking = true;
    }
    std::thread([]() {
        wchar_t file[32768] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof ofn;
        ofn.lpstrFilter = L"Torrent files (*.torrent)\0*.torrent\0All files\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = 32768;
        ofn.lpstrTitle = L"Open a .torrent file";
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        std::string path;
        if (GetOpenFileNameW(&ofn)) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, file, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                path.assign(n - 1, '\0');
                WideCharToMultiByte(CP_UTF8, 0, file, -1, &path[0], n, nullptr, nullptr);
            }
        }
        std::lock_guard<std::mutex> l(g_pickMutex);
        g_picking = false;
        g_pickReady = true;
        g_pickPath = path;
        g_pickCanceled = path.empty();
    }).detach();
}
bool TakePickedFile(std::string& path, bool& canceled) {
    std::lock_guard<std::mutex> l(g_pickMutex);
    if (!g_pickReady) return false;
    g_pickReady = false;
    path = g_pickPath;
    canceled = g_pickCanceled;
    return true;
}
#else
bool CanPickFile() { return false; }
void PickTorrentFile() {}
bool TakePickedFile(std::string&, bool&) { return false; }
#endif

}  // namespace Platform

#if defined(PLUNDER_PLATFORM_ANDROID)
// PlunderActivity.nativeFolderPicked (Java, UI thread).
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeFolderPicked(
        JNIEnv* env, jclass, jstring key, jstring path, jboolean canceled) {
    std::lock_guard<std::mutex> lock(Platform::g_pickMutex);
    Platform::g_pickKey = Platform::fromJava(env, key);
    Platform::g_pickPath = Platform::fromJava(env, path);
    Platform::g_pickCanceled = canceled;
    Platform::g_pickReady = true;
}

// PlunderActivity.nativeOpenDownloads (Java, UI thread): the downloads notification was tapped.
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeOpenDownloads(JNIEnv*, jclass) {
    Platform::g_openDownloads = true;
}

// PlunderActivity.nativeGuide (Java, UI thread): the Guide / Home button was pressed.
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeGuide(JNIEnv*, jclass) {
    Platform::g_guide = true;
}

// PlunderActivity.nativeVerified (Java, UI thread): the site's cookies, or "" if closed before the check passed.
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeVerified(
        JNIEnv* env, jclass, jstring session) {
    std::lock_guard<std::mutex> lock(Platform::g_verifyMutex);
    Platform::g_verifySession = Platform::fromJava(env, session);
    Platform::g_verifyReady = true;
}

// PlunderActivity.nativeHostChecked (Java, UI thread): the web view's cookies and User-Agent
// once a file host's check is passed, or "" and "" if it was closed first.
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeHostChecked(
        JNIEnv* env, jclass, jstring cookies, jstring userAgent) {
    std::lock_guard<std::mutex> lock(Platform::g_hostCheckMutex);
    Platform::g_hostCheckCookies = Platform::fromJava(env, cookies);
    Platform::g_hostCheckAgent = Platform::fromJava(env, userAgent);
    Platform::g_hostCheckPassed = !Platform::g_hostCheckAgent.empty();
    Platform::g_hostCheckReady = true;
}

// PlunderActivity.nativeSiteChecked (Java, UI thread): the same for a whole site's check (1337x).
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeSiteChecked(
        JNIEnv* env, jclass, jstring cookies, jstring userAgent) {
    std::lock_guard<std::mutex> lock(Platform::g_siteCheckMutex);
    Platform::g_siteCheckCookies = Platform::fromJava(env, cookies);
    Platform::g_siteCheckAgent = Platform::fromJava(env, userAgent);
    Platform::g_siteCheckPassed = !Platform::g_siteCheckAgent.empty();
    Platform::g_siteCheckReady = true;
}
#endif
