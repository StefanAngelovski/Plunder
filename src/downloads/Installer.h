#pragma once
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

// Deletes a folder and everything in it.
void RemoveTree(const std::string& path);

// rename(), or copy + delete when the two paths are on different filesystems.
bool MoveFile(const std::string& from, const std::string& to);

}  // namespace Downloads
