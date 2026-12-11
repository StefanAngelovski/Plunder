#pragma once
#include <functional>
#include <string>
#include <vector>

// Putting a finished download into the console's ROM folder: moved as-is, or
// extracted when the console's emulators want plain files (ConsoleZipPolicy).
namespace Downloads {

struct InstallResult {
    bool ok = false;
    std::string text;        // "Saved to …", "Extracted to …", or why it failed
    std::string finalPath;   // the file in the ROM folder ("" when extracted)
    std::vector<std::string> files;   // everything put into the ROM folder (files or folders)
};

// `file` is the complete download; `consoleId` the ROM folder id ("PS", "GBA");
// `tempDir` a folder of this download's own to extract into (removed afterwards).
// The download is gone afterwards in every case (moved, extracted or deleted).
InstallResult Install(const std::string& file, const std::string& romDir, const std::string& consoleId,
                      const std::string& tempDir);

// .zip, .7z or .rar (any case).
bool IsArchiveName(const std::string& fileName);

// Groups the archives among `files`: X.partN.rar volumes (N with or without
// leading zeros) become one set per X, sorted by N; every other archive is a
// set of its own. Multi-volume sets come first (by name), then single archives
// (by name), and last any "Changed_Setup" archive (case-insensitive), so the
// "changed files" archive overwrites the main set's files.
// Files that aren't archives are in no set.
std::vector<std::vector<std::string>> ArchiveSets(const std::vector<std::string>& files);

// A title as a folder name: ':' becomes " -", / \ ? * " < > | are dropped, trimmed;
// "Game" if nothing is left.
std::string FolderNameFor(const std::string& title);

// Unpacks every archive set among `files` into tempDir/<folderName> (other files
// are copied in as they are), then moves that to romDir/<folderName>, replacing
// a folder of that name, and deletes `files`. On failure: ok=false with the
// reason, `files` untouched, nothing in romDir, tempDir removed.
// `progress` (optional) is told the archive bytes read so far and their total.
InstallResult InstallSet(const std::vector<std::string>& files, const std::string& romDir,
                         const std::string& folderName, const std::string& tempDir,
                         const std::function<void(long long done, long long total)>& progress = nullptr);

// Deletes a folder and everything in it.
void RemoveTree(const std::string& path);

// Moves a file or a whole folder: rename(), or copy + delete when the two paths
// are on different filesystems (or `forceCopy`, for tests). The source is only
// deleted once everything was copied; on failure nothing is left at `to`.
bool MoveFile(const std::string& from, const std::string& to, bool forceCopy = false);

// Tests only: replaces the final move of InstallSet.
extern std::function<bool(const std::string&, const std::string&)> g_moveHook;

}  // namespace Downloads
