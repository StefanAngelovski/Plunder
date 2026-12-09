#pragma once
#include <string>

namespace HttpUtils {
    // `cookieFile` (optional): a Netscape cookie file sent with the request
    // and its redirects (used for the Internet Archive login).
    // Page text, or "" on failure. timeoutSeconds: the whole transfer (15 s suits pages
    // a person waits for; bulk API calls in the catalog crawler need longer).
    std::string fetchWebContent(const std::string& url, const std::string& cookieFile = "", long timeoutSeconds = 15);
    // POST url-encoded form data; returns the response body even for HTTP errors.
    std::string postForm(const std::string& url, const std::string& formData);
    bool downloadImage(const std::string& url, const std::string& outputPath);
    bool downloadFile(const std::string& url, const std::string& outputPath);
    bool hasInternet();
}
