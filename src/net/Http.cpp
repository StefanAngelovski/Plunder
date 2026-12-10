#include "Http.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include <sys/stat.h>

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
    if (!r.postData.empty() || r.forcePost) {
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

// Collects the header lines of the last response: a new status line (a redirect hop) starts over.
size_t toHeaders(char* data, size_t size, size_t n, void* user) {
    auto* out = static_cast<std::string*>(user);
    if (size * n >= 5 && std::strncmp(data, "HTTP/", 5) == 0) out->clear();
    out->append(data, size * n);
    return size * n;
}

struct FileSink {
    FILE* file;
    const std::function<bool(long long, long long)>* progress;
    long long offset = 0;   // bytes already in the file when resuming
};

size_t toFile(char* data, size_t size, size_t n, void* user) {
    return std::fwrite(data, size, n, static_cast<FileSink*>(user)->file) * size;
}

int onProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    auto* sink = static_cast<FileSink*>(user);
    long long base = sink->offset;
    if (sink->progress && *sink->progress &&
        !(*sink->progress)(base + (long long)now, total > 0 ? base + (long long)total : 0)) return 1;  // cancel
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
    if (request.keepHeaders) {
        curl_easy_setopt(h.curl, CURLOPT_HEADERFUNCTION, toHeaders);
        curl_easy_setopt(h.curl, CURLOPT_HEADERDATA, &out.headers);
    }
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
                const std::function<bool(long long, long long)>& progress, std::string* error, long* httpStatus) {
    Request r = request;
    r.compressed = false;          // keep the file byte-for-byte
    r.failOnHttpError = true;      // never save an error page as the file
    if (httpStatus) *httpStatus = 0;
    const bool resume = r.resume;
    bool startedOver = false;
    const int attempts = 3;
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        long long offset = 0;
        if (resume) {
            struct stat st{};
            if (stat(path.c_str(), &st) == 0) offset = (long long)st.st_size;
        }
        FILE* f = std::fopen(path.c_str(), offset > 0 ? "ab" : "wb");
        if (!f) { if (error) *error = "can't write " + path; return Result::Failed; }
        FileSink sink{f, &progress, offset};
        Handle h;
        if (!h.curl) {
            std::fclose(f);
            if (!resume) std::remove(path.c_str());
            if (error) *error = "curl_easy_init failed";
            return Result::Failed;
        }
        setup(h, r);
        curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toFile);
        curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, &sink);
        curl_easy_setopt(h.curl, CURLOPT_XFERINFOFUNCTION, onProgress);
        curl_easy_setopt(h.curl, CURLOPT_XFERINFODATA, &sink);
        curl_easy_setopt(h.curl, CURLOPT_NOPROGRESS, 0L);
        if (offset > 0) curl_easy_setopt(h.curl, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)offset);
        CURLcode code = curl_easy_perform(h.curl);
        long status = 0;
        curl_easy_getinfo(h.curl, CURLINFO_RESPONSE_CODE, &status);
        if (httpStatus) *httpStatus = status;
        bool closed = std::fclose(f) == 0;
        if (code == CURLE_OK && closed) return Result::Ok;
        if (code == CURLE_RANGE_ERROR && offset > 0) {
            // The server can't continue a file: start this one again from zero.
            std::fprintf(stderr, "[Http] %s: no resume support, starting over\n", r.url.c_str());
            std::remove(path.c_str());
            if (!startedOver) { startedOver = true; --attempt; }   // doesn't use up a retry
            continue;
        }
        if (!resume) std::remove(path.c_str());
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

std::string DispositionFileName(const std::string& value) {
    // filename="a b.zip" or filename=a.zip (filename*= with an encoding is not used by the sites)
    std::string lower = value;
    for (auto& c : lower) c = (char)std::tolower((unsigned char)c);
    size_t at = lower.find("filename=");
    if (at == std::string::npos) return "";
    size_t start = at + 9;
    std::string name;
    if (start < value.size() && value[start] == '"') {
        size_t end = value.find('"', start + 1);
        name = value.substr(start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
    } else {
        size_t end = value.find_first_of("; \r\n", start);
        name = value.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }
    // Only a plain file name: no folders.
    size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    if (name == "." || name == "..") name.clear();
    return name;
}

namespace {
size_t onHeader(char* data, size_t size, size_t n, void* user) {
    std::string line(data, size * n);
    const std::string key = "content-disposition:";
    if (line.size() > key.size()) {
        std::string start = line.substr(0, key.size());
        for (auto& c : start) c = (char)std::tolower((unsigned char)c);
        if (start == key) {
            std::string name = DispositionFileName(line.substr(key.size()));
            if (!name.empty()) *static_cast<std::string*>(user) = name;
        }
    }
    return size * n;
}
}  // namespace

RemoteFile Head(const Request& request) {
    RemoteFile out;
    Handle h;
    if (!h.curl) return out;
    Request r = request;
    r.compressed = false;
    r.failOnHttpError = true;
    setup(h, r);
    curl_easy_setopt(h.curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(h.curl, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(h.curl, CURLOPT_HEADERDATA, &out.fileName);
    if (curl_easy_perform(h.curl) != CURLE_OK) { out.fileName.clear(); return out; }
    out.ok = true;
    curl_off_t size = -1;
    if (curl_easy_getinfo(h.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &size) == CURLE_OK && size >= 0) out.size = (long long)size;
    return out;
}

long long RemoteSize(const Request& request) {
    return Head(request).size;
}

}  // namespace Http
