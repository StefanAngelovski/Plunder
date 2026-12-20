#include "FuckingFast.h"

#include <cctype>
#include <mutex>

#include "Http.h"
#include "SoupHttp.h"

namespace FuckingFast {
namespace {

std::mutex g_mutex;
bool g_passed = false;   // the user passed the check (Cloudflare may not have set any cookie)
std::string g_cookies;
std::string g_userAgent;

const std::string kHost = "https://fuckingfast.co/";

std::string pageId(const std::string& url) {
    if (url.compare(0, kHost.size(), kHost) != 0) return "";
    std::string rest = url.substr(kHost.size());
    rest = rest.substr(0, rest.find_first_of("#?"));
    if (rest.empty() || rest.find('/') != std::string::npos) return "";
    return rest;
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

}  // namespace

bool IsPageUrl(const std::string& url) { return !pageId(url).empty(); }

std::string GoUrl(const std::string& pageUrl) {
    std::string id = pageId(pageUrl);
    return id.empty() ? "" : kHost + "f/" + id + "/go";
}

std::string RedirectFrom(const std::string& headers) {
    const std::string key = "hx-redirect:";
    size_t pos = 0;
    while (pos < headers.size()) {
        size_t end = headers.find('\n', pos);
        if (end == std::string::npos) end = headers.size();
        std::string line = headers.substr(pos, end - pos);
        pos = end + 1;
        if (lower(line.substr(0, key.size())) != key) continue;
        std::string v = line.substr(key.size());
        size_t a = v.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        size_t b = v.find_last_not_of(" \t\r\n");
        return v.substr(a, b - a + 1);
    }
    return "";
}

void SetSession(const std::string& cookies, const std::string& userAgent) {
    std::lock_guard<std::mutex> l(g_mutex);
    g_passed = true;
    g_cookies = cookies;
    g_userAgent = userAgent;
}

bool HasSession() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_passed;
}

void ClearSession() {
    std::lock_guard<std::mutex> l(g_mutex);
    g_passed = false;
    g_cookies.clear();
    g_userAgent.clear();
}

bool IsChallenge(long status, const std::string& body) {
    return status == 403 || body.find("Just a moment") != std::string::npos;
}

Resolved Resolve(const std::string& pageUrl, std::string& fileUrl, std::string* error) {
    std::string cookies, ua;
    bool passed;
    {
        std::lock_guard<std::mutex> l(g_mutex);
        passed = g_passed;
        cookies = g_cookies;
        ua = g_userAgent;
    }
    if (!passed) return Resolved::NeedsCheck;
    std::string go = GoUrl(pageUrl);
    if (go.empty()) { if (error) *error = "not a fuckingfast page"; return Resolved::Failed; }

    Http::Request r;
    r.url = go;
    r.userAgent = ua;
    r.headers = {"HX-Request: true", "HX-Current-URL: " + pageUrl.substr(0, pageUrl.find('#')),
                 "Origin: https://fuckingfast.co"};
    if (!cookies.empty()) r.headers.push_back("Cookie: " + cookies);
    r.failOnHttpError = false;
    r.keepHeaders = true;
    r.timeoutSeconds = 30;
    r.postData = "";
    // An empty body must still be a POST.
    r.forcePost = true;
#if defined(PLUNDER_PLATFORM_LINUX)
    Http::Response resp = SoupHttp::Fetch(r);   // as the browser the check was passed in: curl gets 403
#else
    Http::Response resp = Http::Fetch(r);
#endif
    if (!resp.ok) { if (error) *error = resp.error; return Resolved::Failed; }
    if (IsChallenge(resp.status, resp.body)) { ClearSession(); return Resolved::NeedsCheck; }
    std::string redirect = RedirectFrom(resp.headers);
    if (resp.status == 200 && !redirect.empty()) { fileUrl = redirect; return Resolved::Ok; }
    if (error) *error = "HTTP " + std::to_string(resp.status) + (redirect.empty() ? ", no link" : "");
    return Resolved::Failed;
}

long StatusAfterResolvedDownload(long status) { return status >= 400 && status < 500 ? 0 : status; }

}  // namespace FuckingFast
