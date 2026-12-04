#include "include/HttpUtils.h"
#include "../net/Http.h"
#include "../scraper/Vimm/include/VimmAccount.h"

#include <cstdio>

// Simple helpers on top of Http (libcurl, in-process).
namespace HttpUtils {

std::string fetchWebContent(const std::string& url, const std::string& cookieFile) {
    Http::Request r;
    r.url = url;
    r.cookieFile = cookieFile;
    r.timeoutSeconds = 15;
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
    return Http::Download(r, outputPath) == Http::Result::Ok;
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
