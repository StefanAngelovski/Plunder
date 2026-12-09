#include "include/HttpUtils.h"
#include "../net/Http.h"
#include "../scraper/Vimm/include/VimmAccount.h"

#include <atomic>
#include <cstdio>

// Simple helpers on top of Http (libcurl, in-process).
namespace HttpUtils {

std::string fetchWebContent(const std::string& url, const std::string& cookieFile, long timeoutSeconds) {
    Http::Request r;
    r.url = url;
    r.cookieFile = cookieFile;
    r.timeoutSeconds = timeoutSeconds;
    Http::Response res = Http::Fetch(r);
    if (!res.ok) std::fprintf(stderr, "[Http] %s: %s\n", url.c_str(), res.error.c_str());
    return res.body;
}

std::string postForm(const std::string& url, const std::string& formData) {
    Http::Request r;
    r.url = url;
    r.postData = formData;
    r.timeoutSeconds = 20;
    r.failOnHttpError = false;   // the error answer is the useful part
    return Http::Fetch(r).body;
}

bool downloadImage(const std::string& url, const std::string& outputPath) {
    Http::Request r;
    r.url = url;
    r.timeoutSeconds = 60;
    // Vimm's image server sends a placeholder unless the picture is asked for from its pages.
    if (VimmAccount::IsVimmUrl(url)) r.referer = "https://vimm.net/";
    // Written under another name first: lists show any cached file they find, and a
    // half-downloaded one would stay on screen cut off.
    static std::atomic<unsigned> counter{0};
    const std::string part = outputPath + "." + std::to_string(++counter) + ".part";
    if (Http::Download(r, part) != Http::Result::Ok) {
        std::remove(part.c_str());
        return false;
    }
    return std::rename(part.c_str(), outputPath.c_str()) == 0;
}

bool downloadFile(const std::string& url, const std::string& outputPath) {
    Http::Request r;
    r.url = url;
    return Http::Download(r, outputPath) == Http::Result::Ok;
}

bool hasInternet() {
    // generate_204 answers with an empty body: success = a clean 2xx.
    Http::Request r;
    r.url = "https://www.google.com/generate_204";
    r.timeoutSeconds = 15;
    return Http::Fetch(r).ok;
}

}  // namespace HttpUtils
