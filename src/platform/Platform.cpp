#include "Platform.h"

#include <climits>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

namespace Platform {
namespace {

bool isDir(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

#if defined(PLUNDER_PLATFORM_KNULLI)

const char* kName = "Knulli";
const char* kDefaultAppDir = "/userdata/roms/ports/Plunder";
const char* kReleaseAsset = "Plunder_Knulli.zip";
const std::vector<std::string> kRomRoots = {"/userdata/roms"};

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

#else  // Trimui stock OS / CrossMix

const char* kName = "Trimui";
const char* kDefaultAppDir = "/mnt/SDCARD/Apps/Plunder";
const char* kReleaseAsset = "Plunder.zip";
const std::vector<std::string> kRomRoots = {"/mnt/SDCARD/Roms", "/mnt/SDCARD/ROMS", "Roms", "ROMS", "../Roms", "../ROMS"};

#endif

}  // namespace

const char* Name() { return kName; }
const char* ReleaseAsset() { return kReleaseAsset; }

const std::string& AppDir() {
    static const std::string dir = [] {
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
#if defined(PLUNDER_PLATFORM_KNULLI)
    auto it = kFolders.find(consoleId);
    return it == kFolders.end() ? "" : it->second;
#else
    return consoleId;
#endif
}

std::string RomDir(const std::string& consoleId) {
    std::string folder = RomFolder(consoleId);
    if (folder.empty()) return "";
    for (const auto& root : kRomRoots) {
        std::string dir = root + "/" + folder;
        if (isDir(dir)) return dir;
    }
    return "";
}

void RomsChanged() {
#if defined(PLUNDER_PLATFORM_KNULLI)
    // ports/Plunder.sh asks EmulationStation to reload its game lists once the
    // app exits (reloading while Plunder is on screen could take the display back).
    if (FILE* f = std::fopen(AppPath(".roms_changed").c_str(), "w")) std::fclose(f);
#endif
}

}  // namespace Platform
