#include "include/DownloadManager.h"
#include "../../net/Http.h"
#include "../../utils/include/Archive.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"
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
    // Try to discover size (HEAD)
    long size = getRemoteFileSize(url);
    if (size > 0) downloadTotalBytes = size;
    
    Http::Request request;
    request.url = url;
    request.referer = "https://hexrom.com/";
    request.userAgent = "Mozilla/5.0 (X11; Linux x86_64)";
    request.cookieFile = ArchiveAccount::CookieFileFor(url);   // Internet Archive login, archive.org only

    std::string error;
    Http::Result result = Http::Download(request, outPath, [this](long long now, long long total) {
        if (downloadCancelRequested) return false;
        if (total > 0) downloadTotalBytes = (long)total;
        downloadCurrentBytes = (long)now;
        if (downloadTotalBytes > 0) {
            double pct = 100.0 * (double)now / (double)downloadTotalBytes;
            downloadProgressText = humanReadableSize((long)now) + " / " + humanReadableSize(downloadTotalBytes) +
                                   " (" + std::to_string((int)std::round(pct)) + "%)";
        } else {
            downloadProgressText = humanReadableSize((long)now);
        }
        return true;
    }, &error);

    if (result == Http::Result::Canceled || downloadCancelRequested) {
        std::remove(outPath.c_str());
        downloadProgressText = "Download canceled.";
        downloadInProgress = false;
        return;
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
                    downloadProgressText = "Extracting...";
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
                        downloadProgressText = std::string("Extracted to ") + baseDir;
                        printf("[Download] Extracted contents to %s (removed zip)\n", baseDir.c_str());
                    } else {
                        // Extraction failed -> attempt plain move of zip
                        if (moveFile(outPath, newPath)) {
                            downloadOutPath = newPath;
                            downloadProgressText = std::string("Saved to ") + newPath + " (zip kept)";
                            printf("[Download] Extraction failed; moved zip to %s\n", newPath.c_str());
                        } else {
                            if (std::remove(outPath.c_str()) == 0) printf("[Download] Extraction+move failed; zip deleted %s\n", outPath.c_str());
                            downloadProgressText = "Download failed (extract+move).";
                        }
                    }
                } else {
                    // Just move the zip or non-zip file
                    if (moveFile(outPath, newPath)) {
                        downloadOutPath = newPath;
                        downloadProgressText = std::string("Saved to ") + newPath;
                        printf("[Download] Moved file to %s\n", newPath.c_str());
                    } else {
                        if (std::remove(outPath.c_str()) == 0) printf("[Download] Move failed, file deleted: %s\n", outPath.c_str());
                        downloadProgressText = "Download failed (move error).";
                    }
                }
            } else {
                if (std::remove(outPath.c_str()) == 0) printf("[Download] Console folder missing, file deleted: %s (mappedFolder=%s)\n", outPath.c_str(), details.mappedFolder.c_str());
                downloadProgressText = "Download failed (console folder missing).";
            }
        } else {
            // No mapping persisted -> delete per earlier rule
            if (std::remove(outPath.c_str()) == 0) printf("[Download] No mapping (persisted empty), file deleted: %s\n", outPath.c_str());
            downloadProgressText = "Download failed (no console mapping).";
        }
    } else {
        downloadProgressText = "Download failed.";
    }
    // A game landed in a ROM folder: let the OS's game list know.
    if (downloadProgressText.rfind("Saved to ", 0) == 0 || downloadProgressText.rfind("Extracted to ", 0) == 0)
        Platform::RomsChanged();
    
    downloadInProgress = false;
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
    request.cookieFile = ArchiveAccount::CookieFileFor(url);
    request.timeoutSeconds = 20;
    return (long)Http::RemoteSize(request);
}
