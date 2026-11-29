#include "Platform.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

#include <SDL2/SDL.h>

#if defined(PLUNDER_PLATFORM_ANDROID)
#include <SDL2/SDL_system.h>
#include <android/log.h>
#include <jni.h>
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

#if defined(PLUNDER_PLATFORM_KNULLI) || defined(PLUNDER_PLATFORM_ANDROID)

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

// ES-DE (the usual Android frontend) names, where they differ from Knulli's.
const std::unordered_map<std::string, std::string> kAndroidFolders = {
    {"AMIGA", "amiga"}, {"SG1000", "sg-1000"}, {"VIC20", "vic20"}, {"VIDEOPAC", "odyssey2"},
    {"WS", "wonderswan"}, {"WSC", "wonderswancolor"},
};

#else  // Trimui stock OS / CrossMix

const char* kName = "Trimui";
const char* kDefaultAppDir = "/mnt/SDCARD/Apps/Plunder";
const char* kReleaseAsset = "Plunder.zip";
const std::vector<std::string> kRomRoots = {"/mnt/SDCARD/Roms", "/mnt/SDCARD/ROMS", "Roms", "ROMS", "../Roms", "../ROMS"};

#endif

}  // namespace

const char* Name() { return kName; }

unsigned WindowFlags() {
#if defined(PLUNDER_PLATFORM_ANDROID)
    return SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN;
#else
    return SDL_WINDOW_SHOWN;
#endif
}
const char* ReleaseAsset() { return kReleaseAsset; }

const std::string& AppDir() {
    static const std::string dir = [] {
#if defined(PLUNDER_PLATFORM_ANDROID)
        const char* internal = SDL_AndroidGetInternalStoragePath();
        return std::string(internal ? internal : kDefaultAppDir);
#endif
        char buf[PATH_MAX];
        ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (n > 0) {
            std::string exe(buf, (size_t)n);
            size_t slash = exe.find_last_of('/');
            if (slash != std::string::npos && slash > 0) return exe.substr(0, slash);
        }
        return std::string(kDefaultAppDir);
    }();
    return dir;
}

std::string AppPath(const std::string& relative) { return AppDir() + "/" + relative; }

std::string RomFolder(const std::string& consoleId) {
#if defined(PLUNDER_PLATFORM_ANDROID)
    auto custom = kAndroidFolders.find(consoleId);
    if (custom != kAndroidFolders.end()) return custom->second;
#endif
#if defined(PLUNDER_PLATFORM_KNULLI) || defined(PLUNDER_PLATFORM_ANDROID)
    auto it = kFolders.find(consoleId);
    return it == kFolders.end() ? "" : it->second;
#else
    return consoleId;
#endif
}

#if defined(PLUNDER_PLATFORM_ANDROID)
namespace {
// ROM root: "rom_folder" in config.json, else /storage/emulated/0/ROMs.
std::string romRoot() {
    std::string root = kDefaultRomRoot;
    if (json_object* cfg = json_object_from_file(AppPath("config.json").c_str())) {
        json_object* v = nullptr;
        if (json_object_object_get_ex(cfg, "rom_folder", &v) && json_object_get_string_len(v) > 0)
            root = json_object_get_string(v);
        json_object_put(cfg);
    }
    while (root.size() > 1 && root.back() == '/') root.pop_back();
    return root;
}

void makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0775);
}
}  // namespace
#endif

std::string RomDir(const std::string& consoleId) {
    std::string folder = RomFolder(consoleId);
    if (folder.empty()) return "";
#if defined(PLUNDER_PLATFORM_ANDROID)
    // No preinstalled folders on Android: create the console's folder on first use.
    std::string dir = romRoot() + "/" + folder;
    makeDirs(dir);
    return isDir(dir) ? dir : "";
#else
    for (const auto& root : kRomRoots) {
        std::string dir = root + "/" + folder;
        if (isDir(dir)) return dir;
    }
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
// Copies one file out of the APK's assets into the app folder.
bool extractAsset(const std::string& name) {
    SDL_RWops* in = SDL_RWFromFile(name.c_str(), "rb");
    if (!in) return false;
    std::string out = AppPath(name);
    size_t slash = out.find_last_of('/');
    if (slash != std::string::npos) makeDirs(out.substr(0, slash));
    FILE* f = std::fopen(out.c_str(), "wb");
    bool ok = f != nullptr;
    char buf[65536];
    size_t n;
    while (ok && (n = SDL_RWread(in, buf, 1, sizeof(buf))) > 0) ok = std::fwrite(buf, 1, n, f) == n;
    if (f) ok = std::fclose(f) == 0 && ok;
    SDL_RWclose(in);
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
    // assets.list (written by android/build.sh): first line identifies the
    // build, then one file per line. Unpack again whenever the build changes.
    SDL_RWops* list = SDL_RWFromFile("assets.list", "rb");
    std::string index;
    if (list) {
        char buf[4096];
        size_t n;
        while ((n = SDL_RWread(list, buf, 1, sizeof(buf))) > 0) index.append(buf, n);
        SDL_RWclose(list);
    }
    std::string stamp = index.substr(0, index.find('\n'));
    std::string stampPath = AppPath(".assets_build");
    std::string current;
    std::getline(std::ifstream(stampPath), current);
    if (!index.empty() && current != stamp) {
        size_t start = index.find('\n');
        bool ok = true;
        while (start != std::string::npos && start + 1 < index.size()) {
            size_t end = index.find('\n', start + 1);
            std::string name = index.substr(start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
            if (!name.empty() && !extractAsset(name)) { SDL_Log("[Platform] couldn't unpack %s", name.c_str()); ok = false; }
            start = end;
        }
        if (ok) std::ofstream(stampPath) << stamp << "\n";
    }
    if (chdir(AppDir().c_str()) != 0) SDL_Log("[Platform] chdir %s failed", AppDir().c_str());
    Http::SetCaBundle(AppPath("res/cacert.pem"));
}

void InstallUpdate(const std::string& path) {
    if (!callActivity("installApk", "(Ljava/lang/String;)Z", path)) SDL_Log("[Platform] installApk failed for %s", path.c_str());
}

#else

void Init() {}

void InstallUpdate(const std::string&) {
    // launch.sh unpacks the staged zip (see UpdateChecker::writeUpdateMarker) on the next start.
    std::exit(0);
}

#endif

}  // namespace Platform
