// The queue's real hooks: libcurl, the ROM folders of this OS, the installer and
// the site scrapers. Not built into the unit tests (they use fakes).
#include "DownloadQueue.h"
#include "GameParts.h"
#include "SiteRequests.h"
#include "SiteStats.h"

#include <sys/statvfs.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>

#include "../art/ArtPacks.h"
#include "../net/FuckingFast.h"
#include "../platform/Platform.h"
#include "Downloads.h"
#include "../scraper/Sites.h"
#include "../scraper/FitGirl/include/FitGirlScraper.h"
#include "../torrent/Engine.h"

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
#ifdef PLUNDER_TORRENT
// The torrent port: picked once (49152-65535) and kept, so a router's forward keeps working.
int keptTorrentPort() {
    const std::string path = Platform::AppPath("torrent-port.txt");
    int port = 0;
    if (std::ifstream in(path); in) in >> port;
    if (port >= 1024 && port <= 65535) return port;
    std::random_device rd;
    port = std::uniform_int_distribution<int>(49152, 65535)(rd);
    std::ofstream(path) << port << "\n";
    return port;
}
#endif
}  // namespace

Torrent::Engine* AppTorrents() {
#ifdef PLUNDER_TORRENT
    // Made on first use (no port is opened until a torrent is added). Never destroyed: Plunder
    // exits without static destructors, after the queue has removed its torrents (writing
    // their resume data) as it stopped.
    static std::once_flag once;
    static std::unique_ptr<Torrent::Engine> engine;
    std::call_once(once, [] {
        Torrent::Settings s;
        s.port = keptTorrentPort();
        engine = Torrent::MakeLibtorrentEngine(s);
    });
    return engine.get();
#else
    return nullptr;
#endif
}

bool TorrentsAvailable() {
#ifdef PLUNDER_TORRENT
    return true;
#else
    return false;
#endif
}

Hooks RealHooks() {
    Hooks h;
    h.transfer = [](const Part& part, const std::string& path, const std::function<bool(long long, long long)>& progress,
                    long* status, std::string* error) {
        Http::Request r;
        r.url = part.url;
        // A FuckingFast part page: a fresh file link right before each transfer.
        const bool resolved = FuckingFast::IsPageUrl(part.url);
        if (resolved) {
            switch (FuckingFast::Resolve(part.url, r.url, error)) {
                case FuckingFast::Resolved::Ok: break;
                case FuckingFast::Resolved::NeedsCheck:   // the queue asks refreshLinks, which says NeedsCheck
                    if (status) *status = 403;
                    if (error) *error = "needs FuckingFast's check";
                    return Http::Result::Failed;
                case FuckingFast::Resolved::Failed:
                    if (status) *status = 0;   // retried with backoff
                    return Http::Result::Failed;
            }
        }
        PrepareRequest(r);
        r.resume = true;
        Http::Result result = Http::Download(r, path, progress, error, status);
        // The resolved link expired mid-download: retried later with a fresh one.
        if (resolved && result == Http::Result::Failed && status) *status = FuckingFast::StatusAfterResolvedDownload(*status);
        return result;
    };
    h.refreshLinks = [](Entry& entry, bool& needsCheck) {
        if (IsArtEntry(entry.consoleId)) return false;   // pack links don't expire
        if (entry.site == FitGirlScraper::kId) {
            // Part pages never change; each transfer resolves its own file link. A
            // refused session was cleared by Resolve, so no session = check again.
            needsCheck = !FuckingFast::HasSession();
            return false;
        }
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
    h.remoteSize = [](const Part& part) -> long long {
        Http::Request r;
        r.url = part.url;
        if (FuckingFast::IsPageUrl(part.url) && FuckingFast::Resolve(part.url, r.url) != FuckingFast::Resolved::Ok) return -1;
        PrepareRequest(r);
        r.timeoutSeconds = 20;
        return Http::RemoteSize(r);
    };
    h.fetchRange = [](const std::string& url, long long offset, long long length, const std::string& tempPath, std::string& out) {
        if (offset < 0 || length <= 0) return false;
        Http::Request r;
        r.url = url;
        PrepareRequest(r);
        r.compressed = false;   // byte ranges of the file itself
        r.timeoutSeconds = 300;
        r.headers.push_back("Range: bytes=" + std::to_string(offset) + "-" + std::to_string(offset + length - 1));
        // Into a file, stopped as soon as more than those bytes come (a server that ignores Range
        // sends the whole file, which can be huge).
        long status = 0;
        auto notTooMuch = [length](long long received, long long) { return received <= length; };
        const Http::Result result = Http::Download(r, tempPath, notTooMuch, nullptr, &status);
        bool ok = false;
        if (result == Http::Result::Ok && status == 206) {
            std::ifstream in(tempPath, std::ios::binary);
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            ok = (long long)out.size() == length;
        }
        std::remove(tempPath.c_str());
        return ok;
    };
    h.install = [](const std::string& file, const std::string& romDir, const std::string& consoleId, const std::string& tempDir) {
        if (IsArtEntry(consoleId)) {
            // The version travels in the pack's URL (release tag); the queue's entry has it.
            return Art::Packs().Install(file, PackKeyOf(consoleId), installingPackVersion(consoleId));
        }
        return Install(file, romDir, consoleId, tempDir);
    };
    h.installSet = [](const std::vector<std::string>& files, const std::string& romDir, const std::string& folderName,
                      const std::string& tempDir, const std::function<void(long long, long long)>& progress) {
        return InstallSet(files, romDir, folderName, tempDir, progress);
    };
    h.installed = [] { Platform::RomsChanged(); };
    if (TorrentsAvailable()) h.torrents = [] { return AppTorrents(); };
    h.finished = [](const std::string& site, double speed, bool ok) { AppSiteStats().Record(site, speed, ok); };
    return h;
}

}  // namespace Downloads
