#pragma once
#include <functional>
#include <string>
#include <vector>

// HTTP(S) through libcurl, inside the app: no curl/wget processes, so it works
// the same on every OS Plunder runs on (and on Android, where there are none).
// Thread-safe: every call uses its own handle.
namespace Http {

struct Request {
    std::string url;
    std::string postData;              // non-empty: POST it (application/x-www-form-urlencoded)
    bool forcePost = false;            // POST even with an empty postData
    std::string cookieFile;            // Netscape cookie file sent with the request and its redirects
    std::string referer;
    std::string userAgent;             // default: "curl/<version>", what the sites got from the curl tool before
    std::vector<std::string> headers;  // extra "Name: value" lines
    long timeoutSeconds = 0;           // whole transfer; 0 = no limit (a stalled transfer still stops after 60 s)
    bool failOnHttpError = true;       // status >= 400 is a failure (and its body isn't kept)
    bool compressed = true;            // ask for gzip; off for file downloads
    bool keepHeaders = false;          // Fetch: put the last response's header lines in Response::headers
    bool resume = false;               // Download: continue an existing file (HTTP Range)
};

struct Response {
    bool ok = false;
    long status = 0;                   // last HTTP status (after redirects), 0 if none
    std::string body;
    std::string headers;               // raw header lines of the last response (only with keepHeaders)
    std::string error;                 // why it failed, for logs
};

// GET (or POST, see Request::postData) into memory.
Response Fetch(const Request& request);

enum class Result { Ok, Failed, Canceled };
// Download into `path` (replaced). `progress(received, total)` is called as data
// arrives (total 0 if unknown); returning false cancels. A failed or canceled
// download leaves no file behind. Transient network errors are retried twice.
// With `request.resume`, an existing `path` is continued (HTTP Range) and kept
// when the download fails or is canceled; a server that sends the whole file
// instead makes it start again from zero. `received`/`total` then count the
// whole file. `httpStatus` gets the last HTTP status (0 if none).
Result Download(const Request& request, const std::string& path,
                const std::function<bool(long long, long long)>& progress = nullptr, std::string* error = nullptr,
                long* httpStatus = nullptr);

// What a HEAD request (after redirects) tells about the file at the URL.
struct RemoteFile {
    bool ok = false;                   // the server answered with a 2xx
    long long size = -1;               // -1 if unknown
    std::string fileName;              // from Content-Disposition; "" if not given
};
RemoteFile Head(const Request& request);

// Size of the file at the URL (HEAD request, after redirects); -1 if unknown.
long long RemoteSize(const Request& request);

// The file name in a Content-Disposition header value
// ("attachment; filename=\"Game (USA).zip\"" -> "Game (USA).zip"); "" if none.
std::string DispositionFileName(const std::string& headerValue);

// CA certificates used to check HTTPS servers. Default: the Linux bundle
// /etc/ssl/certs/ca-certificates.crt. Call before the first request.
void SetCaBundle(const std::string& path);

}  // namespace Http
