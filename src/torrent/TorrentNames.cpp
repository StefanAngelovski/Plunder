// Torrent::IsMagnet / IsTorrentFileName: plain string checks, built on every platform
// (the download queue uses them with or without the libtorrent engine).
#include "Engine.h"

#include <algorithm>
#include <cctype>

namespace Torrent {
namespace {
std::string lowerTrimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    std::string out = a == std::string::npos ? "" : s.substr(a, b - a + 1);
    for (char& c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}
}  // namespace

bool IsMagnet(const std::string& text) {
    const std::string t = lowerTrimmed(text);
    return t.rfind("magnet:?", 0) == 0 &&
           (t.find("xt=urn:btih:") != std::string::npos || t.find("xt=urn:btmh:") != std::string::npos);
}

bool IsTorrentFileName(const std::string& path) {
    const std::string p = lowerTrimmed(path);
    return p.size() > 8 && p.compare(p.size() - 8, 8, ".torrent") == 0;
}

std::string WebSeedFileUrl(const std::string& seed, const std::string& path) {
    const bool multiFile = path.find('/') != std::string::npos;
    if (seed.empty() || (!multiFile && seed.back() != '/')) return seed;
    static const char* hex = "0123456789ABCDEF";
    std::string out = seed;
    if (out.back() != '/') out += '/';
    for (unsigned char c : path) {
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '.' || c == '_' || c == '~' || c == '/') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

int AvailablePeers(int listed, int complete, int incomplete, int connected) {
    const int swarm = std::max(0, complete) + std::max(0, incomplete);
    return std::max({0, listed, swarm, connected});
}

std::string SlashPath(std::string path, char separator) {
    if (separator != '/') std::replace(path.begin(), path.end(), separator, '/');
    return path;
}

}  // namespace Torrent
