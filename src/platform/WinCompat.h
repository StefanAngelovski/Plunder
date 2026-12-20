#pragma once
// Windows build only (make PLATFORM=windows force-includes this into every C++ file): the POSIX
// calls the shared code makes, on MinGW-w64. Paths stay narrow strings with '/' separators,
// which Windows accepts; the manifest (packaging/windows/plunder.manifest) makes them UTF-8.
#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <ctime>

// mkdir(path, mode): Windows has no permission bits.
static inline int plunder_mkdir(const char* path, int /*mode*/) { return _mkdir(path); }
static inline int plunder_mkdir(const char* path) { return _mkdir(path); }
#define mkdir(...) plunder_mkdir(__VA_ARGS__)

// setenv / unsetenv.
static inline int setenv(const char* name, const char* value, int overwrite) {
    if (!overwrite && std::getenv(name)) return 0;
    return _putenv_s(name, value);
}
static inline int unsetenv(const char* name) { return _putenv_s(name, ""); }

// Thread-safe time conversions (MSVCRT has the _s forms with the arguments swapped).
static inline struct tm* localtime_r(const time_t* t, struct tm* out) { return localtime_s(out, t) == 0 ? out : nullptr; }
static inline struct tm* gmtime_r(const time_t* t, struct tm* out) { return gmtime_s(out, t) == 0 ? out : nullptr; }
static inline time_t timegm(struct tm* tm) { return _mkgmtime(tm); }

#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
#ifndef strncasecmp
#define strncasecmp _strnicmp
#endif

// realpath: the absolute path, with '/' separators like the rest of the code's paths.
#ifndef PATH_MAX
#define PATH_MAX 260
#endif
static inline char* realpath(const char* path, char* resolved) {
    char* out = _fullpath(resolved, path, PATH_MAX);
    if (out) for (char* p = out; *p; ++p) if (*p == '\\') *p = '/';
    return out;
}

// No symbolic links in the shared code's sense: lstat is stat.
#define lstat stat
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif

#endif  // _WIN32
