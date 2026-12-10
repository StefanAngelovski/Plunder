// The queue's real hooks: libcurl, the ROM folders of this OS, the installer and
// the site scrapers. Not built into the unit tests (they use fakes).
#include "DownloadQueue.h"
#include "GameParts.h"
#include "SiteRequests.h"
#include "SiteStats.h"

#include <sys/statvfs.h>

#include "../art/ArtPacks.h"
#include "../platform/Platform.h"
#include "Downloads.h"
#include "../scraper/Sites.h"

namespace Downloads {

int DefaultSlots() {
#if defined(PLUNDER_PLATFORM_KNULLI) || defined(PLUNDER_PLATFORM_ANDROID)
    return 2;
#else
    return 1;   // Trimui stock / CrossMix: slow SD card and Wi-Fi
#endif
}

namespace {
// A pack's version is its release tag, in the URL the queue entry downloaded.
std::string installingPackVersion(const std::string& consoleId) {
    Queue* q = App();
    if (!q) return "";
    auto e = q->forGame("plunder-art:" + PackKeyOf(consoleId));
    return e && !e->parts.empty() ? PackVersionFromUrl(e->parts[0].url) : "";
}
}  // namespace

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
        if (IsArtEntry(entry.consoleId)) return false;   // pack links don't expire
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
    h.romDir = [](const std::string& consoleId) {
        if (IsArtEntry(consoleId)) return Art::Packs().Root();   // packs unpack next to the installed ones
        return Platform::RomDir(consoleId);
    };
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
    h.install = [](const std::string& file, const std::string& romDir, const std::string& consoleId, const std::string& tempDir) {
        if (IsArtEntry(consoleId)) {
            // The version travels in the pack's URL (release tag); the queue's entry has it.
            return Art::Packs().Install(file, PackKeyOf(consoleId), installingPackVersion(consoleId));
        }
        return Install(file, romDir, consoleId, tempDir);
    };
    h.installed = [] { Platform::RomsChanged(); };
    h.finished = [](const std::string& site, double speed, bool ok) { AppSiteStats().Record(site, speed, ok); };
    return h;
}

}  // namespace Downloads
