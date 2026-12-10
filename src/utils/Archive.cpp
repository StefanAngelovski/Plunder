#include "include/Archive.h"

#include <cstdio>
#include <vector>
#include <sys/stat.h>

#include <archive.h>
#include <archive_entry.h>

namespace Archive {
namespace {

// Safe relative path inside the destination: no absolute path, no ".." part.
bool safeRelative(const std::string& path) {
    if (path.empty() || path[0] == '/' || path[0] == '\\') return false;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find_first_of("/\\", start);
        if (end == std::string::npos) end = path.size();
        if (path.compare(start, end - start, "..") == 0 && end - start == 2) return false;
        start = end + 1;
    }
    return true;
}

}  // namespace

namespace {
// `volumes` are opened as one archive in the given order (one entry = a plain archive).
bool extractFiles(const std::vector<std::string>& volumes, const std::string& destDir, std::string* error) {
    mkdir(destDir.c_str(), 0755);
    archive* in = archive_read_new();
    archive_read_support_filter_all(in);
    archive_read_support_format_all(in);
    archive* out = archive_write_disk_new();
    archive_write_disk_set_options(out, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_SECURE_SYMLINKS |
                                            ARCHIVE_EXTRACT_SECURE_NODOTDOT);
    archive_write_disk_set_standard_lookup(out);

    auto fail = [&](archive* a) {
        if (error) *error = archive_error_string(a) ? archive_error_string(a) : "unknown error";
        archive_read_free(in);
        archive_write_free(out);
        return false;
    };

    std::vector<const char*> names;
    for (auto& v : volumes) names.push_back(v.c_str());
    names.push_back(nullptr);
    if (archive_read_open_filenames(in, names.data(), 1 << 16) != ARCHIVE_OK) return fail(in);
    int files = 0;
    for (;;) {
        archive_entry* entry = nullptr;
        int r = archive_read_next_header(in, &entry);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) return fail(in);

        const char* name = archive_entry_pathname(entry);
        mode_t type = archive_entry_filetype(entry);
        if (!name || !safeRelative(name) || (type != AE_IFREG && type != AE_IFDIR)) {
            std::fprintf(stderr, "[Archive] skipped %s\n", name ? name : "(no name)");
            archive_read_data_skip(in);
            continue;
        }
        archive_entry_set_pathname(entry, (destDir + "/" + name).c_str());
        archive_entry_set_perm(entry, type == AE_IFDIR ? 0755 : 0644);
        if (archive_write_header(out, entry) < ARCHIVE_WARN) return fail(out);
        if (type == AE_IFREG && archive_entry_size(entry) != 0) {
            const void* buf;
            size_t size;
            la_int64_t offset;
            while ((r = archive_read_data_block(in, &buf, &size, &offset)) == ARCHIVE_OK)
                if (archive_write_data_block(out, buf, size, offset) < ARCHIVE_WARN) return fail(out);
            if (r != ARCHIVE_EOF) return fail(in);
        }
        if (archive_write_finish_entry(out) < ARCHIVE_WARN) return fail(out);
        if (type == AE_IFREG) ++files;
    }
    archive_read_free(in);
    archive_write_free(out);
    if (files == 0) {
        if (error) *error = "no files in the archive";
        return false;
    }
    return true;
}
}  // namespace

bool Extract(const std::string& archivePath, const std::string& destDir, std::string* error) {
    return extractFiles({archivePath}, destDir, error);
}

bool ExtractVolumes(const std::vector<std::string>& volumes, const std::string& destDir, std::string* error) {
    if (volumes.empty()) {
        if (error) *error = "no archive files";
        return false;
    }
    return extractFiles(volumes, destDir, error);
}

}  // namespace Archive
