#include "include/DownloadManager.h"
#include "../../net/Http.h"
#include "../../utils/include/Archive.h"
#include "../../platform/Platform.h"
#include "../../downloads/Installer.h"
#include "../../downloads/SiteRequests.h"

#include <cerrno>


DownloadManager::DownloadManager() {
    // Initialize state
    downloadInProgress = false;
    downloadCancelRequested = false;
    downloadCurrentBytes = 0;
    downloadTotalBytes = 0;
    downloadButtonFocus = 0;
}

DownloadManager::~DownloadManager() {
    if (downloadInProgress) {
        cancelDownload();
    }
}

void DownloadManager::startDownload(const std::string& url, const std::string& outPath, const GameDetails& details) {
    if (downloadInProgress) return; // Already downloading
    
    downloadOutPath = outPath;
    downloadProgressText = "Starting...";
    downloadInProgress = true;
    downloadCancelRequested = false;
    downloadCurrentBytes = 0;
    downloadTotalBytes = 0;
    
    // Start download in background thread
    std::thread(&DownloadManager::downloadWorker, this, url, outPath, details).detach();
}

void DownloadManager::cancelDownload() {
    downloadCancelRequested = true;
    downloadInProgress = false;
    downloadProgressText = "Download canceled.";
    downloadTotalBytes = 0;
    downloadCurrentBytes = 0;
    downloadButtonFocus = 0;
    
    // Ensure partial file is deleted immediately
    if (!downloadOutPath.empty()) {
        std::remove(downloadOutPath.c_str());
    }
}

void DownloadManager::downloadWorker(const std::string& url, const std::string& outPath, const GameDetails& details) {
    // The game's files: the main one, then any further discs, one after another.
    std::vector<std::pair<std::string, std::string>> parts{{url, outPath}};
    for (const auto& extra : details.moreDownloads) {
        std::string name = extra.fileName;
        std::replace(name.begin(), name.end(), '/', '_');
        if (name.empty() || name == "." || name == "..") name = "part" + std::to_string(parts.size() + 1) + ".bin";
        parts.push_back({extra.url, outPath.substr(0, outPath.find_last_of('/') + 1) + name});
    }
    const int count = (int)parts.size();
    std::string lastResult;
    bool allOk = true;
    for (int i = 0; i < count && !downloadCancelRequested; ++i) {
        std::string prefix = count > 1 ? "Disc " + std::to_string(i + 1) + " of " + std::to_string(count) + ": " : "";
        downloadCurrentBytes = 0;
        downloadTotalBytes = 0;
        downloadOutPath = parts[i].second;
        if (!downloadOne(parts[i].first, parts[i].second, details, prefix)) { allOk = false; break; }
        lastResult = downloadProgressText;
    }
    if (count > 1 && allOk && !downloadCancelRequested) {
        // "Disc 3 of 3: Extracted to /x" -> "All 3 discs: Extracted to /x"
        size_t colon = lastResult.find(": ");
        downloadProgressText = "All " + std::to_string(count) + " discs: " + (colon == std::string::npos ? lastResult : lastResult.substr(colon + 2));
    }
    downloadInProgress = false;
}

bool DownloadManager::downloadOne(const std::string& url, const std::string& outPath, const GameDetails& details,
                                  const std::string& prefix) {
    // Try to discover size (HEAD)
    long size = getRemoteFileSize(url);
    if (size > 0) downloadTotalBytes = size;
    downloadProgressText = prefix + "Starting...";

    Http::Request request;
    request.url = url;
    Downloads::PrepareRequest(request);

    std::string error;
    Http::Result result = Http::Download(request, outPath, [this, prefix](long long now, long long total) {
        if (downloadCancelRequested) return false;
        if (total > 0) downloadTotalBytes = (long)total;
        downloadCurrentBytes = (long)now;
        if (downloadTotalBytes > 0) {
            double pct = 100.0 * (double)now / (double)downloadTotalBytes;
            downloadProgressText = prefix + humanReadableSize((long)now) + " / " + humanReadableSize(downloadTotalBytes) +
                                   " (" + std::to_string((int)std::round(pct)) + "%)";
        } else {
            downloadProgressText = prefix + humanReadableSize((long)now);
        }
        return true;
    }, &error);

    if (result == Http::Result::Canceled || downloadCancelRequested) {
        std::remove(outPath.c_str());
        downloadProgressText = "Download canceled.";
        return false;
    }
    if (result == Http::Result::Failed) printf("[Download] %s failed: %s\n", url.c_str(), error.c_str());

    struct stat stFinal{};
    if (stat(outPath.c_str(), &stFinal) == 0 && stFinal.st_size > 0) {
        downloadCurrentBytes = stFinal.st_size;
        if (downloadTotalBytes == 0) downloadTotalBytes = stFinal.st_size;
        
        // ROM folder on this OS ("GBA" -> /mnt/SDCARD/Roms/GBA, /userdata/roms/gba on Knulli)
        std::string baseDir = details.mappedFolder.empty() ? "" : Platform::RomDir(details.mappedFolder);
        if (details.mappedFolder.empty()) {
            std::remove(outPath.c_str());
            downloadProgressText = prefix + "Download failed (no console mapping).";
        } else if (baseDir.empty()) {
            std::remove(outPath.c_str());
            downloadProgressText = prefix + "Download failed (console folder missing).";
        } else {
            downloadProgressText = prefix + "Extracting...";
            Downloads::InstallResult installed = Downloads::Install(outPath, baseDir, details.mappedFolder, baseDir + "/.__extract_tmp");
            if (!installed.finalPath.empty()) downloadOutPath = installed.finalPath;
            downloadProgressText = prefix + installed.text;
        }
    } else {
        downloadProgressText = prefix + "Download failed.";
    }
    // A game landed in a ROM folder: let the OS's game list know.
    const std::string outcome = downloadProgressText.substr(prefix.size());
    const bool saved = outcome.rfind("Saved to ", 0) == 0 || outcome.rfind("Extracted to ", 0) == 0;
    if (saved) Platform::RomsChanged();
    return saved;
}

std::string DownloadManager::humanReadableSize(long bytes) {
    const char* units[] = {"B","KB","MB","GB","TB"};
    double v = (double)bytes;
    int unit = 0;
    while (v >= 1024.0 && unit < 4) { 
        v /= 1024.0; 
        ++unit; 
    }
    char buf[64];
    if (v < 10.0) snprintf(buf, sizeof(buf), "%.2f %s", v, units[unit]);
    else if (v < 100.0) snprintf(buf, sizeof(buf), "%.1f %s", v, units[unit]);
    else snprintf(buf, sizeof(buf), "%.0f %s", v, units[unit]);
    return std::string(buf);
}

// Static utility methods for scraping
long DownloadManager::getRemoteFileSize(const std::string& url) {
    Http::Request request;
    request.url = url;
    Downloads::PrepareRequest(request);
    request.timeoutSeconds = 20;
    return (long)Http::RemoteSize(request);
}
