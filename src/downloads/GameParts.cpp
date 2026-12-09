#include "GameParts.h"

#include <algorithm>

#include "../scraper/engine/Url.h"

namespace Downloads {
namespace {
std::string plainName(std::string name, const std::string& fallback) {
    std::replace(name.begin(), name.end(), '/', '_');   // no path separators
    if (name.empty() || name == "." || name == "..") return fallback;
    return name;
}
}  // namespace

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
}  // namespace Downloads
