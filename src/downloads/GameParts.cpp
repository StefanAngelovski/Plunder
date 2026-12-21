#include "GameParts.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "../scraper/engine/Url.h"

namespace Downloads {
namespace {
std::string plainName(std::string name, const std::string& fallback) {
    std::replace(name.begin(), name.end(), '/', '_');   // no path separators
#if defined(_WIN32)
    // Nor the other characters Windows refuses in a file name ("Zelda: ..." -> "Zelda_ ...").
    for (char& c : name)
        if (std::strchr("\\:*?\"<>|", c) || (unsigned char)c < 32) c = '_';
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
#endif
    if (name.empty() || name == "." || name == "..") return fallback;
    return name;
}
// "PlayStation (1234)" -> "PlayStation"
std::string withoutCount(const std::string& label) {
    size_t open = label.rfind(" (");
    if (open == std::string::npos || label.empty() || label.back() != ')') return label;
    for (size_t i = open + 2; i + 1 < label.size(); ++i)
        if (!std::isdigit((unsigned char)label[i])) return label;
    return label.substr(0, open);
}
}  // namespace

long long ParseSize(const std::string& text) {
    const char* begin = text.c_str();
    char* end = nullptr;
    double value = std::strtod(begin, &end);
    if (end == begin || !(value > 0)) return 0;
    std::string unit;
    for (const char* c = end; *c; ++c)
        if (!std::isspace((unsigned char)*c)) unit += (char)std::tolower((unsigned char)*c);
    double scale = 0;
    if (unit == "b") scale = 1;
    else if (unit == "kb") scale = 1024.0;
    else if (unit == "mb") scale = 1024.0 * 1024;
    else if (unit == "gb") scale = 1024.0 * 1024 * 1024;
    else if (unit == "tb") scale = 1024.0 * 1024 * 1024 * 1024;
    return (long long)(value * scale);
}

Entry EntryFor(const GameDetails& details, const std::string& site, const std::string& gameUrl) {
    Entry e;
    e.title = details.title;
    e.site = site;
    e.gameUrl = gameUrl;
    e.coverUrl = details.iconUrl;
    e.consoleId = details.mappedFolder;
    e.consoleName = withoutCount(details.consoleName);
    e.parts = PartsFor(details);
    if (details.unpackTogether) {
        e.unpackTogether = true;
        e.folderName = FolderNameFor(details.title);
        e.expectedBytes = ParseSize(details.fileSize);
    }
    return e;
}

std::vector<Part> PartsFor(const GameDetails& details) {
    std::vector<Part> parts;
    const std::string& url = details.downloadUrl;
    std::string name = details.downloadFileName;
    if (name.empty()) {
        size_t slash = url.find_last_of('/');
        if (slash != std::string::npos && slash + 1 < url.size()) name = url.substr(slash + 1);
        size_t q = name.find('?');
        if (q != std::string::npos) name = name.substr(0, q);
        name = Url::Decode(name);   // "Super%20Mario%20World%20(USA).sfc" -> "Super Mario World (USA).sfc"
    }
    parts.push_back({url, plainName(name, "download.bin")});
    for (const auto& extra : details.moreDownloads)
        parts.push_back({extra.url, plainName(extra.fileName, "part" + std::to_string(parts.size() + 1) + ".bin")});
    return parts;
}
Entry EntryForTorrent(const std::string& name, const std::string& infoHash, const std::string& source,
                      const std::vector<std::string>& wanted, const std::string& consoleId, const std::string& consoleName) {
    Entry e;
    e.title = name.empty() ? "Torrent" : name;
    e.site = "Torrent";
    e.gameUrl = "torrent:" + infoHash;
    e.consoleId = consoleId;
    e.consoleName = consoleName;
    e.torrent = true;
    e.torrentSource = source;
    e.torrentWanted = wanted;
    return e;
}

Entry EntryForPack(const Art::PackInfo& pack) {
    Entry e;
    e.title = pack.name + " covers";
    e.site = "Plunder";
    e.gameUrl = "plunder-art:" + pack.key;
    e.consoleId = "art/" + pack.key;
    e.consoleName = "Artwork";
    e.parts.push_back({pack.url, pack.key + ".zip"});
    e.bytesTotal = pack.bytes;
    return e;
}

bool IsArtEntry(const std::string& consoleId) { return consoleId.compare(0, 4, "art/") == 0 && consoleId.size() > 4; }

std::string PackKeyOf(const std::string& consoleId) { return IsArtEntry(consoleId) ? consoleId.substr(4) : ""; }

std::string PackVersionFromUrl(const std::string& url) {
    const std::string tag = "/packs-";
    size_t p = url.find(tag);
    if (p == std::string::npos) return "";
    p += tag.size();
    size_t end = url.find('/', p);
    return end == std::string::npos ? "" : url.substr(p, end - p);
}

}  // namespace Downloads
