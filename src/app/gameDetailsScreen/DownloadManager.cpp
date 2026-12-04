#include "include/DownloadManager.h"
#include "../../net/Http.h"
#include "../../utils/include/Archive.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"
#include "../../scraper/Vimm/include/VimmAccount.h"
#include "../../platform/Platform.h"

#include <cerrno>

namespace {
// Deletes a folder and everything in it (a failed extraction's temp folder).
void removeTree(const std::string& path) {
    if (DIR* d = opendir(path.c_str())) {
        while (dirent* de = readdir(d)) {
            std::string name = de->d_name;
            if (name == "." || name == "..") continue;
            std::string child = path + "/" + name;
            struct stat st{};
            if (lstat(child.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) removeTree(child);
            else std::remove(child.c_str());
        }
        closedir(d);
    }
    rmdir(path.c_str());
}
// rename(), or copy + delete when the two paths are on different filesystems
// (Android: the app's private folder vs. shared storage).
bool moveFile(const std::string& from, const std::string& to) {
    if (rename(from.c_str(), to.c_str()) == 0) return true;
    if (errno != EXDEV) return false;
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!in || !out) return false;
    out << in.rdbuf();
    out.close();
    if (!out || in.bad()) { std::remove(to.c_str()); return false; }
    std::remove(from.c_str());
    return true;
}

// Headers and cookies a site wants on its download requests.
void prepareRequest(Http::Request& request) {
    request.userAgent = "Mozilla/5.0 (X11; Linux x86_64)";
    if (VimmAccount::IsVimmUrl(request.url)) {
        request.referer = "https://vimm.net/";   // Vimm's download server refuses other referers
        request.cookieFile = VimmAccount::CookieFileFor(request.url);
    } else {
        request.referer = "https://hexrom.com/";
        request.cookieFile = ArchiveAccount::CookieFileFor(request.url);   // Internet Archive login, archive.org only
    }
}

// Files a site adds to every archive, not part of the game.
bool isSiteExtra(const std::string& name) { return name == "Vimm's Lair.txt"; }
}  // namespace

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
    prepareRequest(request);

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
        
        // Attempt relocate using persisted mappedFolder (if any)
        if (!details.mappedFolder.empty()) {
            // ROM folder on this OS ("GBA" -> /mnt/SDCARD/Roms/GBA, /userdata/roms/gba on Knulli)
            std::string baseDir = Platform::RomDir(details.mappedFolder);
            
            if (!baseDir.empty()) {
                std::string finalFileName = outPath.substr(outPath.find_last_of('/')+1);
                std::string newPath = baseDir + "/" + finalFileName;
                bool isArchive = false;
                if (finalFileName.size() > 3) {
                    std::string ext4 = finalFileName.size() > 4 ? finalFileName.substr(finalFileName.size()-4) : "";
                    std::string ext3 = finalFileName.substr(finalFileName.size()-3);
                    std::transform(ext4.begin(), ext4.end(), ext4.begin(), ::tolower);
                    std::transform(ext3.begin(), ext3.end(), ext3.begin(), ::tolower);
                    if (ext4 == ".zip" || ext4 == ".rar" || ext3 == ".7z") isArchive = true;
                }
                
                bool unzip = isArchive && shouldUnzipForFolder(details.mappedFolder);
                printf("[Download] Post-processing: file=%s isArchive=%d unzip=%d folder=%s\n", finalFileName.c_str(), (int)isArchive, (int)unzip, details.mappedFolder.c_str());
                
                if (unzip) {
                    // Create temp extraction dir
                    std::string tmpDir = baseDir + "/.__extract_tmp";
                    removeTree(tmpDir);   // leftovers from an interrupted extraction
                    mkdir(tmpDir.c_str(), 0755);
                    
                    // Show extraction message in UI
                    downloadProgressText = prefix + "Extracting...";
                    std::string extractError;
                    int ret = Archive::Extract(outPath, tmpDir, &extractError) ? 0 : 1;
                    if (ret != 0) {
                        printf("[Download] Extraction failed: %s (keeping archive)\n", extractError.c_str());
                        removeTree(tmpDir);
                    }
                    
                    if (ret == 0) {
                        // Move extracted files into baseDir
                        DIR* d = opendir(tmpDir.c_str());
                        if (d) {
                            struct dirent* de;
                            while ((de = readdir(d))) {
                                if (std::string(de->d_name) == "." || std::string(de->d_name) == "..") continue;
                                if (isSiteExtra(de->d_name)) continue;   // removed with the temp folder
                                std::string from = tmpDir + "/" + de->d_name;
                                std::string to = baseDir + "/" + de->d_name;
                                rename(from.c_str(), to.c_str());
                            }
                            closedir(d);
                        }
                        // Delete original zip
                        std::remove(outPath.c_str());
                        // Remove temp dir (and anything that couldn't be moved)
                        removeTree(tmpDir);
                        downloadProgressText = prefix + std::string("Extracted to ") + baseDir;
                        printf("[Download] Extracted contents to %s (removed zip)\n", baseDir.c_str());
                    } else {
                        // Extraction failed -> attempt plain move of zip
                        if (moveFile(outPath, newPath)) {
                            downloadOutPath = newPath;
                            downloadProgressText = prefix + std::string("Saved to ") + newPath + " (zip kept)";
                            printf("[Download] Extraction failed; moved zip to %s\n", newPath.c_str());
                        } else {
                            if (std::remove(outPath.c_str()) == 0) printf("[Download] Extraction+move failed; zip deleted %s\n", outPath.c_str());
                            downloadProgressText = prefix + "Download failed (extract+move).";
                        }
                    }
                } else {
                    // Just move the zip or non-zip file
                    if (moveFile(outPath, newPath)) {
                        downloadOutPath = newPath;
                        downloadProgressText = prefix + std::string("Saved to ") + newPath;
                        printf("[Download] Moved file to %s\n", newPath.c_str());
                    } else {
                        if (std::remove(outPath.c_str()) == 0) printf("[Download] Move failed, file deleted: %s\n", outPath.c_str());
                        downloadProgressText = prefix + "Download failed (move error).";
                    }
                }
            } else {
                if (std::remove(outPath.c_str()) == 0) printf("[Download] Console folder missing, file deleted: %s (mappedFolder=%s)\n", outPath.c_str(), details.mappedFolder.c_str());
                downloadProgressText = prefix + "Download failed (console folder missing).";
            }
        } else {
            // No mapping persisted -> delete per earlier rule
            if (std::remove(outPath.c_str()) == 0) printf("[Download] No mapping (persisted empty), file deleted: %s\n", outPath.c_str());
            downloadProgressText = prefix + "Download failed (no console mapping).";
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
    prepareRequest(request);
    request.timeoutSeconds = 20;
    return (long)Http::RemoteSize(request);
}
