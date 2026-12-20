#pragma once
// Windows build: statvfs() for the free-space checks (DownloadsScreen, RealHooks), from
// GetDiskFreeSpaceExA. Only f_bavail * f_frsize (bytes free for this user) is meaningful.
#include <windows.h>

struct statvfs {
    unsigned long long f_bsize = 1, f_frsize = 1;
    unsigned long long f_blocks = 0, f_bfree = 0, f_bavail = 0;
};

static inline int statvfs(const char* path, struct statvfs* st) {
    ULARGE_INTEGER avail, total, free;
    if (!GetDiskFreeSpaceExA(path, &avail, &total, &free)) return -1;
    st->f_bsize = st->f_frsize = 1;
    st->f_blocks = total.QuadPart;
    st->f_bfree = free.QuadPart;
    st->f_bavail = avail.QuadPart;
    return 0;
}
