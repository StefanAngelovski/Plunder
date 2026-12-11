#pragma once
#include <functional>
#include <string>
#include <vector>

// Extracting downloaded archives (.zip, .7z, .rar, .tar.*) in-process with
// libarchive: no 7z/unzip programs needed on any OS.
namespace Archive {

// Extracts every file in `archivePath` into `destDir` (created if missing),
// keeping the folders inside the archive. Entries that would land outside
// `destDir` (absolute paths, ".."), links and hard links are skipped. False (with `error`)
// if the archive can't be read; files already written are left in place.
bool Extract(const std::string& archivePath, const std::string& destDir, std::string* error = nullptr);

// The same for one archive split into volumes (.part1.rar, .part2.rar, ...),
// given in order. Same safety rules as Extract. `progress` (optional) is told the
// archive bytes read so far and the volumes' total size, as it goes.
bool ExtractVolumes(const std::vector<std::string>& volumes, const std::string& destDir, std::string* error = nullptr,
                    const std::function<void(long long done, long long total)>& progress = nullptr);

}  // namespace Archive
