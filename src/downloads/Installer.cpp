#include "Installer.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../app/consolePolicies/ConsoleZipPolicy.h"
#include "../utils/include/Archive.h"

namespace Downloads {
namespace {
// Files a site adds to every archive, not part of the game.
bool isSiteExtra(const std::string& name) { return name == "Vimm's Lair.txt"; }

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}
bool endsWith(const std::string& s, const std::string& end) {
    return s.size() > end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}
}  // namespace

void RemoveTree(const std::string& path) {
    if (DIR* d = opendir(path.c_str())) {
        while (dirent* de = readdir(d)) {
            std::string name = de->d_name;
            if (name == "." || name == "..") continue;
            std::string child = path + "/" + name;
            struct stat st{};
            if (lstat(child.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) RemoveTree(child);
            else std::remove(child.c_str());
        }
        closedir(d);
    }
    rmdir(path.c_str());
}

bool MoveFile(const std::string& from, const std::string& to) {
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

bool IsArchiveName(const std::string& fileName) {
    std::string n = lower(fileName);
    return endsWith(n, ".zip") || endsWith(n, ".rar") || endsWith(n, ".7z");
}

InstallResult Install(const std::string& file, const std::string& romDir, const std::string& consoleId,
                      const std::string& tempDir) {
    InstallResult out;
    const std::string fileName = file.substr(file.find_last_of('/') + 1);
    const std::string target = romDir + "/" + fileName;
    const bool unzip = IsArchiveName(fileName) && shouldUnzipForFolder(consoleId);
    std::printf("[Download] Install: file=%s unzip=%d folder=%s\n", fileName.c_str(), (int)unzip, consoleId.c_str());

    if (unzip) {
        RemoveTree(tempDir);   // leftovers from an interrupted extraction
        mkdir(tempDir.c_str(), 0755);
        std::string extractError;
        bool extracted;
        {
            // One extraction at a time: libarchive isn't proven safe across threads,
            // and two at once on an SD card isn't faster anyway.
            static std::mutex extracting;
            std::lock_guard<std::mutex> lock(extracting);
            extracted = Archive::Extract(file, tempDir, &extractError);
        }
        if (extracted) {
            if (DIR* d = opendir(tempDir.c_str())) {
                while (dirent* de = readdir(d)) {
                    std::string name = de->d_name;
                    if (name == "." || name == ".." || isSiteExtra(name)) continue;   // extras go with the temp folder
                    std::string from = tempDir + "/" + name, to = romDir + "/" + name;
                    if (MoveFile(from, to)) out.files.push_back(to);
                    else std::printf("[Download] Could not move %s\n", from.c_str());
                }
                closedir(d);
            }
            std::remove(file.c_str());
            RemoveTree(tempDir);
            out.ok = true;
            out.text = "Extracted to " + romDir;
            return out;
        }
        std::printf("[Download] Extraction failed: %s (keeping archive)\n", extractError.c_str());
        RemoveTree(tempDir);
        if (MoveFile(file, target)) {
            out.ok = true;
            out.finalPath = target;
            out.files.push_back(target);
            out.text = "Saved to " + target + " (zip kept)";
        } else {
            std::remove(file.c_str());
            out.text = "Download failed (extract+move).";
        }
        return out;
    }
    if (MoveFile(file, target)) {
        out.ok = true;
        out.finalPath = target;
        out.files.push_back(target);
        out.text = "Saved to " + target;
    } else {
        std::remove(file.c_str());
        out.text = "Download failed (move error).";
    }
    return out;
}

}  // namespace Downloads
