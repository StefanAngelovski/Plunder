// Torrent::IsMagnet / IsTorrentFileName: plain string checks, built on every platform
// (the download queue uses them with or without the libtorrent engine).
#include "Engine.h"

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

}  // namespace Torrent
