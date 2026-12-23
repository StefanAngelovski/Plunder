#include "Desktop.h"

#include <cctype>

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

bool IsProgramFile(const std::string& name) {
    std::string n;
    for (char c : name) n += (char)std::tolower((unsigned char)c);
    auto endsWith = [&](const char* ext) {
        const std::string e = ext;
        return n.size() > e.size() && n.compare(n.size() - e.size(), e.size(), e) == 0;
    };
    return n == "plunder" || endsWith(".exe") || endsWith(".dll") || endsWith(".so");
}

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

std::string ForwardSlashes(std::string path) {
    for (char& c : path)
        if (c == '\\') c = '/';
    return path;
}

std::string WindowsDataDir(const char* localAppData) {
    if (!localAppData) return "";
    const std::string dir = trimSlashes(ForwardSlashes(localAppData));
    const bool drive = dir.size() >= 3 && std::isalpha((unsigned char)dir[0]) && dir[1] == ':' && dir[2] == '/';
    const bool share = dir.size() > 2 && dir[0] == '/' && dir[1] == '/';
    if (!drive && !share) return "";
    return dir + "/Plunder";
}

bool IsSteamDeck(const std::string& dmiProductName, const char* steamDeckEnv) {
    if (steamDeckEnv && std::string(steamDeckEnv) == "1") return true;
    const std::string name = trim(dmiProductName);
    return name == "Jupiter" || name == "Galileo";
}

}  // namespace Platform::Desktop
