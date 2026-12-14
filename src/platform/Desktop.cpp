#include "Desktop.h"

namespace Platform::Desktop {
namespace {
std::string trimSlashes(std::string path) {
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}
}  // namespace

std::string DataDir(const char* xdgDataHome, const char* home) {
    if (xdgDataHome && xdgDataHome[0] == '/') return trimSlashes(xdgDataHome) + "/Plunder";
    if (home && home[0]) return trimSlashes(home) + "/.local/share/Plunder";
    return "";
}

std::string ResourceDir(const std::string& exePath) {
    const size_t slash = exePath.find_last_of('/');
    const std::string dir = slash == std::string::npos ? "." : slash == 0 ? "/" : exePath.substr(0, slash);
    const size_t up = dir.find_last_of('/');
    if (up != std::string::npos && dir.substr(up + 1) == "bin") return dir.substr(0, up) + "/share/plunder";
    return dir;
}

std::string RomRoot(const std::string& configured, const char* home) {
    if (!configured.empty()) return trimSlashes(configured);
    if (home && home[0]) return trimSlashes(home) + "/Emulation/roms";
    return "";
}

bool IsSteamDeck(const std::string& dmiProductName, const char* steamDeckEnv) {
    if (steamDeckEnv && std::string(steamDeckEnv) == "1") return true;
    const std::string name = trim(dmiProductName);
    return name == "Jupiter" || name == "Galileo";
}

}  // namespace Platform::Desktop
