#include "Installer.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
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

namespace {
// Copies a file or folder; on failure removes what it copied of `to` and returns false.
bool copyTree(const std::string& from, const std::string& to) {
    struct stat st{};
    if (stat(from.c_str(), &st) != 0) return false;
    if (S_ISDIR(st.st_mode)) {
        if (mkdir(to.c_str(), 0755) != 0) return false;
        DIR* d = opendir(from.c_str());
        bool ok = d != nullptr;
        while (ok && d) {
            dirent* de = readdir(d);
            if (!de) break;
            std::string name = de->d_name;
            if (name == "." || name == "..") continue;
            ok = copyTree(from + "/" + name, to + "/" + name);
        }
        if (d) closedir(d);
        if (!ok) RemoveTree(to);
        return ok;
    }
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!in || !out) return false;
    if (in.peek() != std::ifstream::traits_type::eof()) out << in.rdbuf();   // an empty file has nothing to copy
    out.close();
    if (!out || in.bad()) { std::remove(to.c_str()); return false; }
    return true;
}
}  // namespace

bool MoveFile(const std::string& from, const std::string& to, bool forceCopy) {
    if (!forceCopy) {
        if (rename(from.c_str(), to.c_str()) == 0) return true;
        if (errno != EXDEV) return false;
    }
    // Different filesystems: copy everything, and only then delete the source.
    if (!copyTree(from, to)) return false;
    struct stat st{};
    if (stat(from.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) RemoveTree(from);
    else std::remove(from.c_str());
    return true;
}

bool IsArchiveName(const std::string& fileName) {
    std::string n = lower(fileName);
    return endsWith(n, ".zip") || endsWith(n, ".rar") || endsWith(n, ".7z");
}

std::function<bool(const std::string&, const std::string&)> g_moveHook;

std::vector<std::vector<std::string>> ArchiveSets(const std::vector<std::string>& files) {
    std::map<std::string, std::vector<std::pair<long, std::string>>> volumes;   // prefix -> (N, file)
    std::vector<std::string> singles;
    for (const std::string& f : files) {
        std::string name = f.substr(f.find_last_of('/') + 1), l = lower(name);
        if (!IsArchiveName(name)) continue;
        size_t dot = l.rfind(".part");
        bool volume = false;
        if (endsWith(l, ".rar") && dot != std::string::npos) {
            std::string digits = l.substr(dot + 5, l.size() - 4 - (dot + 5));
            if (!digits.empty() && digits.find_first_not_of("0123456789") == std::string::npos && digits.size() < 9) {
                volumes[f.substr(0, f.size() - name.size()) + name.substr(0, dot)].push_back({std::stol(digits), f});
                volume = true;
            }
        }
        if (!volume) singles.push_back(f);
    }
    std::vector<std::vector<std::string>> sets;
    for (auto& v : volumes) {
        std::sort(v.second.begin(), v.second.end());
        std::vector<std::string> set;
        for (auto& p : v.second) set.push_back(p.second);
        sets.push_back(set);
    }
    // "Changed_Setup_Files_Only" archives overwrite the main set's files: always last.
    auto changed = [](const std::string& f) { return lower(f.substr(f.find_last_of('/') + 1)).find("changed_setup") != std::string::npos; };
    std::sort(singles.begin(), singles.end(), [&](const std::string& a, const std::string& b) {
        bool ca = changed(a), cb = changed(b);
        return ca != cb ? cb : a < b;
    });
    for (auto& s : singles) sets.push_back({s});
    return sets;
}

std::string FolderNameFor(const std::string& title) {
    std::string out;
    for (char c : title) {
        if (c == ':') out += " -";
        else if (!std::strchr("/\\?*\"<>|", c)) out += c;
    }
    size_t b = out.find_first_not_of(" \t."), e = out.find_last_not_of(" \t.");
    out = b == std::string::npos ? "" : out.substr(b, e - b + 1);
    return out.empty() ? "Game" : out;
}

InstallResult InstallSet(const std::vector<std::string>& files, const std::string& romDir,
                         const std::string& folderName, const std::string& tempDir,
                         const std::function<void(long long, long long)>& progress) {
    InstallResult out;
    const std::string work = tempDir + "/" + folderName, target = romDir + "/" + folderName;
    RemoveTree(tempDir);   // leftovers from an interrupted run
    mkdir(tempDir.c_str(), 0755);
    mkdir(work.c_str(), 0755);
    auto fail = [&](const std::string& text) {
        RemoveTree(tempDir);
        out.ok = false;
        out.text = text;
        return out;
    };
    auto baseName = [](const std::string& f) { return f.substr(f.find_last_of('/') + 1); };
    {
        static std::mutex extracting;   // as in Install()
        std::lock_guard<std::mutex> lock(extracting);
        const auto sets = ArchiveSets(files);
        // Progress: archive bytes read so far, of all the sets' archive files.
        long long total = 0, before = 0;
        for (const auto& set : sets)
            for (const auto& f : set) {
                struct stat st{};
                if (stat(f.c_str(), &st) == 0) total += (long long)st.st_size;
            }
        for (const auto& set : sets) {
            std::string error;
            long long setBytes = 0;
            std::function<void(long long, long long)> setProgress;
            if (progress && total > 0)
                setProgress = [&](long long done, long long) { progress(std::min(total, before + done), total); };
            if (!Archive::ExtractVolumes(set, work, &error, setProgress))
                return fail("Couldn't unpack " + baseName(set.front()) + ": " + error);
            for (const auto& f : set) {
                struct stat st{};
                if (stat(f.c_str(), &st) == 0) setBytes += (long long)st.st_size;
            }
            before += setBytes;
            if (progress && total > 0) progress(std::min(total, before), total);
        }
    }
    for (const std::string& f : files) {
        if (IsArchiveName(baseName(f))) continue;
        // Copy, not move: the originals must survive until everything has worked.
        if (!copyTree(f, work + "/" + baseName(f))) return fail("Couldn't copy " + baseName(f));
    }
    mkdir(romDir.c_str(), 0755);
    // An existing folder is only set aside, and put back if the new one can't be moved in.
    const std::string aside = target + ".old";
    RemoveTree(aside);
    const bool hadOld = rename(target.c_str(), aside.c_str()) == 0;
    const bool moved = g_moveHook ? g_moveHook(work, target) : MoveFile(work, target);
    if (!moved) {
        // Nothing of ours is at `target` (MoveFile leaves nothing there on failure); if
        // the old folder couldn't be set aside it's still there, and stays.
        if (hadOld) rename(aside.c_str(), target.c_str());
        return fail("Couldn't move the files to " + target);
    }
    if (hadOld) RemoveTree(aside);
    for (const std::string& f : files) std::remove(f.c_str());
    RemoveTree(tempDir);
    out.ok = true;
    out.text = "Unpacked to " + target;
    out.files.push_back(target);
    return out;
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
