#include "include/DownloadManager.h"
#include "../../utils/include/Process.h"
#include "../../scraper/Archive/include/ArchiveAccount.h"

DownloadManager::DownloadManager() {
    // Initialize state
    downloadInProgress = false;
    downloadCancelRequested = false;
    downloadCurrentBytes = 0;
    downloadTotalBytes = 0;
    downloadPid = -1;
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
    if (downloadPid > 0) {
        kill(downloadPid, SIGTERM);
        downloadPid = -1;
    }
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
    
    std::string referer = "https://hexrom.com/";
    const std::string cookies = ArchiveAccount::CookieFileFor(url);   // Internet Archive login, archive.org only
    
    // Fork & exec curl so we can poll file size
    pid_t pid = fork();
    if (pid == 0) {
        // Child
        // -f: an HTTP error (e.g. 401 for a login-only file) fails instead of
        // saving the error page as if it were the game.
        std::vector<std::string> args = {"curl", "--globoff", "-f", "-L", "--retry", "2",
                                         "--cacert", "/etc/ssl/certs/ca-certificates.crt",
                                         "-A", "Mozilla/5.0 (X11; Linux x86_64)", "-e", referer, "-o", outPath};
        if (!cookies.empty()) { args.push_back("-b"); args.push_back(cookies); }
        args.push_back("--");
        args.push_back(url);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execvp("curl", argv.data());
        _exit(127);
    } else if (pid < 0) {
        downloadProgressText = "Failed to fork.";
        downloadInProgress = false;
        return;
    }
    
    downloadPid = pid;
    
    // Parent: poll
    while (true) {
        if (downloadCancelRequested) {
            kill(pid, SIGTERM);
        }
        
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        
        struct stat st{};
        if (stat(outPath.c_str(), &st) == 0) {
            downloadCurrentBytes = st.st_size;
            if (downloadTotalBytes > 0) {
                double pct = downloadTotalBytes > 0 ? (double)downloadCurrentBytes / (double)downloadTotalBytes * 100.0 : 0.0;
                downloadProgressText = humanReadableSize(downloadCurrentBytes) + " / " + humanReadableSize(downloadTotalBytes) + " (" + std::to_string((int)std::round(pct)) + "%)";
            } else {
                downloadProgressText = humanReadableSize(downloadCurrentBytes);
            }
        }
        
        if (r == pid) break; // finished
        if (downloadCancelRequested) {
            downloadProgressText = "Download canceled.";
            break;
        }
        
        SDL_Delay(200); // sleep a bit
    }
    
    // Finalize
    if (downloadCancelRequested) {
        std::remove(outPath.c_str());
        if (downloadPid > 0) { 
            kill(downloadPid, SIGTERM); 
        }
        downloadInProgress = false;
        return;
    }
    
    struct stat stFinal{};
    if (stat(outPath.c_str(), &stFinal) == 0 && stFinal.st_size > 0) {
        downloadCurrentBytes = stFinal.st_size;
        if (downloadTotalBytes == 0) downloadTotalBytes = stFinal.st_size;
        
        // Attempt relocate using persisted mappedFolder (if any)
        if (!details.mappedFolder.empty()) {
            std::vector<std::string> roots = {"/mnt/SDCARD/Roms","/mnt/SDCARD/ROMS","Roms","ROMS","../Roms","../ROMS"};
            std::string baseDir;
            struct stat stDir{};
            for (auto &r : roots) {
                std::string candidate = r + "/" + details.mappedFolder;
                if (stat(candidate.c_str(), &stDir) == 0 && S_ISDIR(stDir.st_mode)) { 
                    baseDir = candidate; 
                    break; 
                }
            }
            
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
                    mkdir(tmpDir.c_str(), 0755);
                    
                    // Use bundled 7z binary (supports ZIP, RAR, 7z, and more)
                    std::string bundled7z = "/mnt/SDCARD/Apps/Plunder/bin/7z";
                    int ret = -1;
                    
                    // Show extraction message in UI
                    downloadProgressText = "Extracting...";
                    
                    // Try bundled 7z first (handles ZIP, RAR, 7z, etc.)
                    struct stat st7z;
                    if (stat(bundled7z.c_str(), &st7z) == 0) {
                        ret = Process::Run({bundled7z, "x", "-y", outPath, "-o" + tmpDir}, nullptr, true);
                        printf("[Download] Bundled 7z extraction: ret=%d\n", ret);
                    }
                    
                    // Fallback to system 7z if bundled not found
                    if (ret != 0) {
                        if (Process::Exists("7z")) {
                            ret = Process::Run({"7z", "x", "-y", outPath, "-o" + tmpDir}, nullptr, true);
                            printf("[Download] System 7z extraction: ret=%d\n", ret);
                        } else if (Process::Exists("unzip")) {
                            // Last resort: unzip (ZIP only)
                            ret = Process::Run({"unzip", "-o", outPath, "-d", tmpDir}, nullptr, true);
                            printf("[Download] Fallback unzip extraction: ret=%d\n", ret);
                        }
                    }
                    
                    if (ret != 0) {
                        printf("[Download] Extraction failed: ret=%d (keeping archive)\n", ret);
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
                        // Remove temp dir
                        rmdir(tmpDir.c_str());
                        downloadProgressText = std::string("Extracted to ") + baseDir;
                        printf("[Download] Extracted contents to %s (removed zip)\n", baseDir.c_str());
                    } else {
                        // Extraction failed -> attempt plain move of zip
                        if (rename(outPath.c_str(), newPath.c_str()) == 0) {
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
                    if (rename(outPath.c_str(), newPath.c_str()) == 0) {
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
    std::string headers;
    std::vector<std::string> args = {"curl", "--globoff", "--cacert", "/etc/ssl/certs/ca-certificates.crt", "-sIL"};
    const std::string cookies = ArchiveAccount::CookieFileFor(url);
    if (!cookies.empty()) { args.push_back("-b"); args.push_back(cookies); }
    args.push_back("--");
    args.push_back(url);
    if (Process::Run(args, &headers) != 0) return -1;
    std::istringstream lines(headers);
    long size = -1;
    for (std::string line; std::getline(lines, line);) {
        // Make case-insensitive and trim whitespace
        std::string lowerLine = line;
        std::transform(lowerLine.begin(), lowerLine.end(), lowerLine.begin(), ::tolower);
        size_t pos = lowerLine.find("content-length:");
        if (pos != std::string::npos) {
            std::string val = line.substr(pos + 15);
            val.erase(0, val.find_first_not_of(" \t\r\n"));
            val.erase(val.find_last_not_of(" \t\r\n") + 1);
            try {
                size = std::stol(val);
            } catch (...) {
                size = -1;
            }
            // No break: after redirects (-L) the last response is the file's.
        }
    }
    return size;
}