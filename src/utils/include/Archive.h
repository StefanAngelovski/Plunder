#pragma once
#include <string>

// Extracting downloaded archives (.zip, .7z, .rar, .tar.*) in-process with
// libarchive: no 7z/unzip programs needed on any OS.
namespace Archive {

// Extracts every file in `archivePath` into `destDir` (created if missing),
// keeping the folders inside the archive. Entries that would land outside
// `destDir` (absolute paths, "..") and links are skipped. False (with `error`)
// if the archive can't be read; files already written are left in place.
bool Extract(const std::string& archivePath, const std::string& destDir, std::string* error = nullptr);

}  // namespace Archive
