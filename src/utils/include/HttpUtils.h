#pragma once
#include <string>

namespace HttpUtils {
    // `cookieFile` (optional): a Netscape cookie file sent with the request
    // and its redirects (used for the Internet Archive login).
    std::string fetchWebContent(const std::string& url, const std::string& cookieFile = "");
    // POST form data read from `formFile` (keeps secrets out of the process
    // list); returns the response body even for HTTP errors.
    std::string postForm(const std::string& url, const std::string& formFile);
    bool downloadImage(const std::string& url, const std::string& outputPath);
    bool downloadFile(const std::string& url, const std::string& outputPath);
    bool hasInternet();
}
