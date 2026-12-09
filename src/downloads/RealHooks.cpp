// The queue's real hooks: libcurl, the ROM folders of this OS, the installer and
// the site scrapers. Not built into the unit tests (they use fakes).
#include "DownloadQueue.h"
#include "GameParts.h"
#include "SiteRequests.h"

#include <sys/statvfs.h>

#include "../platform/Platform.h"
#include "../scraper/Sites.h"

namespace Downloads {

int DefaultSlots() {
#if defined(PLUNDER_PLATFORM_KNULLI) || defined(PLUNDER_PLATFORM_ANDROID)
    return 2;
#else
    return 1;   // Trimui stock / CrossMix: slow SD card and Wi-Fi
#endif
}

Hooks RealHooks() {
    Hooks h;
    h.transfer = [](const Part& part, const std::string& path, const std::function<bool(long long, long long)>& progress,
                    long* status, std::string* error) {
        Http::Request r;
        r.url = part.url;
        PrepareRequest(r);
        r.resume = true;
        return Http::Download(r, path, progress, error, status);
    };
    h.refreshLinks = [](Entry& entry, bool& needsCheck) {
        auto scraper = Sites::Create(entry.site);
        if (!scraper) return false;
        GameDetails details = scraper->fetchGameDetails(entry.gameUrl);
        if (details.downloadUrl.empty()) {
            needsCheck = !details.verifyUrl.empty();
            return false;
        }
        std::vector<Part> fresh = PartsFor(details);
        if (fresh.size() != entry.parts.size()) return false;
        // Same files, new links: keep the names so the .part files still match.
        for (size_t i = 0; i < fresh.size(); ++i) entry.parts[i].url = fresh[i].url;
        return true;
    };
    h.romDir = [](const std::string& consoleId) { return Platform::RomDir(consoleId); };
    h.freeBytes = [](const std::string& dir) -> long long {
        struct statvfs st{};
        if (statvfs(dir.c_str(), &st) != 0) return -1;
        return (long long)st.f_bavail * (long long)st.f_frsize;
    };
    h.remoteSize = [](const Part& part) {
        Http::Request r;
        r.url = part.url;
        PrepareRequest(r);
        r.timeoutSeconds = 20;
        return Http::RemoteSize(r);
    };
    h.install = Install;
    h.installed = [] { Platform::RomsChanged(); };
    return h;
}

}  // namespace Downloads
