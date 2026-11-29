#include "Http.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include <curl/curl.h>

namespace Http {
namespace {

std::string& caBundle() {
    static std::string path = "/etc/ssl/certs/ca-certificates.crt";
    return path;
}

void globalInit() {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

struct Handle {
    CURL* curl = nullptr;
    curl_slist* headers = nullptr;
    char error[CURL_ERROR_SIZE] = {0};
    Handle() { globalInit(); curl = curl_easy_init(); }
    ~Handle() { curl_slist_free_all(headers); if (curl) curl_easy_cleanup(curl); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

const std::string& defaultUserAgent() {
    static const std::string ua = std::string("curl/") + curl_version_info(CURLVERSION_NOW)->version;
    return ua;
}

// Options shared by every request.
void setup(Handle& h, const Request& r) {
    CURL* c = h.curl;
    curl_easy_setopt(c, CURLOPT_URL, r.url.c_str());
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, h.error);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);              // safe in threads
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 20L);
    curl_easy_setopt(c, CURLOPT_CAINFO, caBundle().c_str());
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);       // < 1 byte/s ...
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);       // ... for a minute: give up
    if (r.timeoutSeconds > 0) curl_easy_setopt(c, CURLOPT_TIMEOUT, r.timeoutSeconds);
    curl_easy_setopt(c, CURLOPT_USERAGENT, (r.userAgent.empty() ? defaultUserAgent() : r.userAgent).c_str());
    if (!r.referer.empty()) curl_easy_setopt(c, CURLOPT_REFERER, r.referer.c_str());
    // Cookies from the file go out with every redirect hop (same as curl -b <file>).
    if (!r.cookieFile.empty()) curl_easy_setopt(c, CURLOPT_COOKIEFILE, r.cookieFile.c_str());
    if (r.compressed) curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    if (r.failOnHttpError) curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    for (const auto& line : r.headers) h.headers = curl_slist_append(h.headers, line.c_str());
    if (h.headers) curl_easy_setopt(c, CURLOPT_HTTPHEADER, h.headers);
    if (!r.postData.empty()) {
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)r.postData.size());
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, r.postData.c_str());
    }
}

std::string describe(CURLcode code, const Handle& h) {
    return h.error[0] ? std::string(h.error) : std::string(curl_easy_strerror(code));
}

size_t toString(char* data, size_t size, size_t n, void* user) {
    static_cast<std::string*>(user)->append(data, size * n);
    return size * n;
}

struct FileSink {
    FILE* file;
    const std::function<bool(long long, long long)>* progress;
};

size_t toFile(char* data, size_t size, size_t n, void* user) {
    return std::fwrite(data, size, n, static_cast<FileSink*>(user)->file) * size;
}

int onProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    auto* sink = static_cast<FileSink*>(user);
    if (sink->progress && *sink->progress && !(*sink->progress)((long long)now, (long long)total)) return 1;  // cancel
    return 0;
}

bool transient(CURLcode code) {
    switch (code) {
        case CURLE_COULDNT_RESOLVE_HOST: case CURLE_COULDNT_CONNECT: case CURLE_OPERATION_TIMEDOUT:
        case CURLE_RECV_ERROR: case CURLE_SEND_ERROR: case CURLE_GOT_NOTHING: case CURLE_PARTIAL_FILE:
        case CURLE_SSL_CONNECT_ERROR:
            return true;
        default:
            return false;
    }
}

}  // namespace

void SetCaBundle(const std::string& path) { caBundle() = path; }

Response Fetch(const Request& request) {
    Response out;
    Handle h;
    if (!h.curl) { out.error = "curl_easy_init failed"; return out; }
    setup(h, request);
    curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toString);
    curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, &out.body);
    CURLcode code = curl_easy_perform(h.curl);
    curl_easy_getinfo(h.curl, CURLINFO_RESPONSE_CODE, &out.status);
    out.ok = code == CURLE_OK;
    if (!out.ok) {
        out.error = describe(code, h);
        if (request.failOnHttpError) out.body.clear();
    }
    return out;
}

Result Download(const Request& request, const std::string& path,
                const std::function<bool(long long, long long)>& progress, std::string* error) {
    Request r = request;
    r.compressed = false;          // keep the file byte-for-byte
    r.failOnHttpError = true;      // never save an error page as the file
    const int attempts = 3;
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) { if (error) *error = "can't write " + path; return Result::Failed; }
        FileSink sink{f, &progress};
        Handle h;
        if (!h.curl) { std::fclose(f); std::remove(path.c_str()); if (error) *error = "curl_easy_init failed"; return Result::Failed; }
        setup(h, r);
        curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toFile);
        curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, &sink);
        curl_easy_setopt(h.curl, CURLOPT_XFERINFOFUNCTION, onProgress);
        curl_easy_setopt(h.curl, CURLOPT_XFERINFODATA, &sink);
        curl_easy_setopt(h.curl, CURLOPT_NOPROGRESS, 0L);
        CURLcode code = curl_easy_perform(h.curl);
        bool closed = std::fclose(f) == 0;
        if (code == CURLE_OK && closed) return Result::Ok;
        std::remove(path.c_str());
        if (code == CURLE_ABORTED_BY_CALLBACK) return Result::Canceled;
        if (error) *error = code == CURLE_OK ? "write error" : describe(code, h);
        if (code == CURLE_OK || !transient(code) || attempt == attempts) return Result::Failed;
        std::fprintf(stderr, "[Http] %s: %s, retrying (%d/%d)\n", r.url.c_str(), describe(code, h).c_str(), attempt, attempts - 1);
        // Give a hiccup (DNS, Wi-Fi waking up) a moment to pass: 1 s, then 2 s.
        for (int ms = 0; ms < 1000 * attempt; ms += 100) {
            if (progress && !progress(0, 0)) return Result::Canceled;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    return Result::Failed;
}

long long RemoteSize(const Request& request) {
    Handle h;
    if (!h.curl) return -1;
    Request r = request;
    r.compressed = false;
    setup(h, r);
    curl_easy_setopt(h.curl, CURLOPT_NOBODY, 1L);
    if (curl_easy_perform(h.curl) != CURLE_OK) return -1;
    curl_off_t size = -1;
    if (curl_easy_getinfo(h.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &size) != CURLE_OK) return -1;
    return size >= 0 ? (long long)size : -1;
}

}  // namespace Http
