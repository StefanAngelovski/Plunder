// Windows build only: rename() as the shared code expects it from POSIX.
//
// The code saves files by writing "<name>.tmp" and renaming it over "<name>" (config.json, the
// download queue, recent games, ...). POSIX rename replaces an existing file; the C library's
// rename on Windows fails instead. The Makefile links with -Wl,--wrap=rename, so every call to
// rename (also std::rename, and the static libraries') comes here.
#if defined(_WIN32)
#include <windows.h>
#include <cerrno>

extern "C" int __wrap_rename(const char* from, const char* to) {
    const DWORD attrs = GetFileAttributesA(from);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        errno = ENOENT;
        return -1;
    }
    // A file replaces an existing one; a folder only moves to a free name (as the callers use
    // it). COPY_ALLOWED: to another drive, a file is copied and the original deleted.
    DWORD flags = MOVEFILE_COPY_ALLOWED;
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) flags |= MOVEFILE_REPLACE_EXISTING;
    if (MoveFileExA(from, to, flags)) return 0;
    switch (GetLastError()) {
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: errno = ENOENT; break;
        case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: errno = EEXIST; break;
        case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: errno = EACCES; break;
        case ERROR_NOT_SAME_DEVICE: errno = EXDEV; break;
        default: errno = EIO; break;
    }
    return -1;
}
#endif
