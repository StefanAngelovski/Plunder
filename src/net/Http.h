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
    std::string cookieFile;            // Netscape cookie file sent with the request and its redirects
    std::string referer;
    std::string userAgent;             // default: "curl/<version>", what the sites got from the curl tool before
    std::vector<std::string> headers;  // extra "Name: value" lines
    long timeoutSeconds = 0;           // whole transfer; 0 = no limit (a stalled transfer still stops after 60 s)
    bool failOnHttpError = true;       // status >= 400 is a failure (and its body isn't kept)
    bool compressed = true;            // ask for gzip; off for file downloads
};

struct Response {
    bool ok = false;
    long status = 0;                   // last HTTP status (after redirects), 0 if none
    std::string body;
    std::string error;                 // why it failed, for logs
};

// GET (or POST, see Request::postData) into memory.
Response Fetch(const Request& request);

enum class Result { Ok, Failed, Canceled };
// Download into `path` (replaced). `progress(received, total)` is called as data
// arrives (total 0 if unknown); returning false cancels. A failed or canceled
// download leaves no file behind. Transient network errors are retried twice.
Result Download(const Request& request, const std::string& path,
                const std::function<bool(long long, long long)>& progress = nullptr, std::string* error = nullptr);

// Size of the file at the URL (HEAD request, after redirects); -1 if unknown.
long long RemoteSize(const Request& request);

// CA certificates used to check HTTPS servers. Default: the Linux bundle
// /etc/ssl/certs/ca-certificates.crt. Call before the first request.
void SetCaBundle(const std::string& path);

}  // namespace Http
