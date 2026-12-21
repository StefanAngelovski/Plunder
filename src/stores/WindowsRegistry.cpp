// The registry side of the Windows store readers (WindowsStores.h). Read-only; Windows only.
#include "WindowsStores.h"

#if defined(_WIN32)
#include <windows.h>

#include <set>

#include "Vdf.h"

namespace Stores {
namespace {
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// A string value (REG_SZ / REG_EXPAND_SZ), "" if missing. `view`: KEY_WOW64_32KEY or KEY_WOW64_64KEY.
std::string value(HKEY root, const std::string& path, const char* name, REGSAM view = KEY_WOW64_32KEY) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, wide(path).c_str(), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return "";
    DWORD type = 0, size = 0;
    const std::wstring wname = wide(name);
    std::string out;
    if (RegQueryValueExW(key, wname.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0 && size < 65536) {
        std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(key, wname.c_str(), nullptr, &type, (LPBYTE)&buf[0], &size) == ERROR_SUCCESS) {
            buf.resize(wcsnlen(buf.c_str(), buf.size()));
            out = utf8(buf);
        }
    }
    RegCloseKey(key);
    return out;
}

std::vector<std::string> subkeys(HKEY root, const std::string& path, REGSAM view = KEY_WOW64_32KEY) {
    std::vector<std::string> out;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, wide(path).c_str(), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return out;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD len = 256;
        if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.push_back(utf8(std::wstring(name, len)));
    }
    RegCloseKey(key);
    return out;
}

std::string join(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    return (dir.back() == '/' || dir.back() == '\\') ? dir + name : dir + "\\" + name;
}

const char* kUninstall = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
}  // namespace

WindowsRegistry ReadWindowsRegistry() {
    WindowsRegistry r;
    r.steamPath = value(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", KEY_WOW64_64KEY);
    if (r.steamPath.empty()) r.steamPath = value(HKEY_LOCAL_MACHINE, "SOFTWARE\\Valve\\Steam", "InstallPath");

    // GOG Galaxy and the games GOG's installers registered.
    const std::string client = value(HKEY_LOCAL_MACHINE, "SOFTWARE\\GOG.com\\GalaxyClient\\paths", "client");
    if (!client.empty()) {
        std::string exe = value(HKEY_LOCAL_MACHINE, "SOFTWARE\\GOG.com\\GalaxyClient", "clientExecutable");
        if (exe.empty()) exe = "GalaxyClient.exe";
        if (IsFile(join(client, exe))) r.galaxyExe = join(client, exe);
    }
    for (const auto& id : subkeys(HKEY_LOCAL_MACHINE, "SOFTWARE\\GOG.com\\Games")) {
        const std::string k = "SOFTWARE\\GOG.com\\Games\\" + id;
        GogInstall g;
        g.id = value(HKEY_LOCAL_MACHINE, k, "gameID");
        if (g.id.empty()) g.id = id;
        g.title = value(HKEY_LOCAL_MACHINE, k, "gameName");
        g.path = value(HKEY_LOCAL_MACHINE, k, "path");
        g.exe = value(HKEY_LOCAL_MACHINE, k, "exe");
        g.args = value(HKEY_LOCAL_MACHINE, k, "launchParam");
        g.workingDir = value(HKEY_LOCAL_MACHINE, k, "workingDir");
        if (!g.path.empty() && IsDir(g.path)) r.gog.push_back(std::move(g));
    }

    // Ubisoft Connect: Installs\<id>\InstallDir, the title from the uninstall entry "Uplay Install <id>".
    for (const auto& id : subkeys(HKEY_LOCAL_MACHINE, "SOFTWARE\\Ubisoft\\Launcher\\Installs")) {
        UbisoftInstall u;
        u.id = id;
        u.dir = value(HKEY_LOCAL_MACHINE, "SOFTWARE\\Ubisoft\\Launcher\\Installs\\" + id, "InstallDir");
        if (u.dir.empty() || !IsDir(u.dir)) continue;
        for (REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
            if (u.title.empty()) u.title = value(HKEY_LOCAL_MACHINE, std::string(kUninstall) + "\\Uplay Install " + id, "DisplayName", view);
        }
        r.ubisoft.push_back(std::move(u));
    }

    // EA: uninstall entries published by Electronic Arts whose folder has __Installer\installerdata.xml.
    std::set<std::string> seenDirs;
    for (REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        for (const auto& name : subkeys(HKEY_LOCAL_MACHINE, kUninstall, view)) {
            const std::string k = std::string(kUninstall) + "\\" + name;
            if (value(HKEY_LOCAL_MACHINE, k, "Publisher", view).find("Electronic Arts") == std::string::npos) continue;
            EaInstall e;
            e.dir = value(HKEY_LOCAL_MACHINE, k, "InstallLocation", view);
            while (!e.dir.empty() && (e.dir.back() == '\\' || e.dir.back() == '/' || e.dir.back() == '"')) e.dir.pop_back();
            if (!e.dir.empty() && e.dir.front() == '"') e.dir.erase(0, 1);
            if (e.dir.empty() || !seenDirs.insert(e.dir).second) continue;
            if (!ReadWholeFile(join(e.dir, "__Installer\\installerdata.xml"), e.installerXml)) continue;
            e.title = value(HKEY_LOCAL_MACHINE, k, "DisplayName", view);
            r.ea.push_back(std::move(e));
        }
    }
    return r;
}

}  // namespace Stores

#else

namespace Stores {
WindowsRegistry ReadWindowsRegistry() { return {}; }
}  // namespace Stores

#endif
