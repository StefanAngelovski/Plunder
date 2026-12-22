#include "RetroHash.h"
#include "RcHash.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>

namespace Retro {

namespace {
constexpr int kArcade = 27;
constexpr long long kMaxZipped = 128LL * 1024 * 1024;   // bigger: a disc, not a cartridge

std::string lowerExt(const std::string& path) {
    const size_t dot = path.find_last_of('.'), slash = path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    std::string e = path.substr(dot + 1);
    for (char& c : e) c = (char)std::tolower((unsigned char)c);
    return e;
}

// The biggest file in an archive, read into `out`.
bool biggestEntry(const std::string& path, std::string& out) {
    // Pass 1: find it.
    std::string name;
    long long size = -1;
    archive* a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename(a, path.c_str(), 1 << 16) != ARCHIVE_OK) { archive_read_free(a); return false; }
    archive_entry* e = nullptr;
    while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
        if (archive_entry_filetype(e) != AE_IFREG) continue;
        const long long s = archive_entry_size(e);
        if (s > size) { size = s; name = archive_entry_pathname(e) ? archive_entry_pathname(e) : ""; }
    }
    archive_read_free(a);
    if (size <= 0 || size > kMaxZipped) return false;
    // Pass 2: read it.
    a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    bool ok = false;
    if (archive_read_open_filename(a, path.c_str(), 1 << 16) == ARCHIVE_OK) {
        while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
            const char* p = archive_entry_pathname(e);
            if (archive_entry_filetype(e) != AE_IFREG || !p || name != p) continue;
            out.resize((size_t)size);
            la_ssize_t got = 0, n;
            while (got < size && (n = archive_read_data(a, &out[(size_t)got], (size_t)(size - got))) > 0) got += n;
            ok = got == size;
            break;
        }
    }
    archive_read_free(a);
    return ok;
}

bool isDir(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// A folder's files, disc sheets (.m3u .cue .gdi) first, then the rest by name.
std::vector<std::string> folderFiles(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* f = readdir(d)) {
            const std::string n = f->d_name;
            if (n == "." || n == "..") continue;
            const std::string p = dir + "/" + n;
            if (!isDir(p)) out.push_back(p);
        }
        closedir(d);
    }
    auto rank = [](const std::string& p) {
        const std::string e = lowerExt(p);
        return e == "m3u" ? 0 : e == "cue" || e == "gdi" ? 1 : 2;
    };
    std::sort(out.begin(), out.end(), [&](const std::string& a, const std::string& b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
    });
    return out;
}
}  // namespace

std::string HashRom(int console, const std::string& path) {
    if (console <= 0 || path.empty()) return "";
    char out[33] = {0};
    const std::string ext = lowerExt(path);
    if (console != kArcade && (ext == "zip" || ext == "7z")) {
        std::string data;
        if (!biggestEntry(path, data)) return "";
        return plunder_rc_hash_buffer(console, (const unsigned char*)data.data(), data.size(), out) ? out : "";
    }
    struct stat st{};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return "";
    return plunder_rc_hash_file(console, path.c_str(), out) ? out : "";
}

std::string HashInstalled(int console, const std::vector<std::string>& files) {
    for (const std::string& f : files) {
        if (isDir(f)) {
            for (const std::string& g : folderFiles(f)) {
                const std::string h = HashRom(console, g);
                if (!h.empty()) return h;
            }
            continue;
        }
        const std::string h = HashRom(console, f);
        if (!h.empty()) return h;
    }
    return "";
}

}  // namespace Retro
