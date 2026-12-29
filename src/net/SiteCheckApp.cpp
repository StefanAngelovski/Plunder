// SiteCheck::App: the gate's hooks are the platform's browser (Platform::PassSiteCheck) and,
// for the pages, the session's cookies and User-Agent on Linux, the browser page itself on
// Windows (WinWeb::FetchPage). Kept apart from SiteCheck.cpp so its tests need no platform.
#include "SiteCheck.h"

#include <cstdio>

#include "Http.h"
#include "../platform/Platform.h"
#if defined(PLUNDER_PLATFORM_WINDOWS)
#include "../platform/WinWeb.h"
#endif

namespace SiteCheck {

#if defined(PLUNDER_PLATFORM_WINDOWS)
namespace {
// "https://1337x.to/sub/82/1/" -> "https://1337x.to/" (the page the browser must be on).
std::string originOf(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    const size_t slash = url.find('/', scheme + 3);
    return slash == std::string::npos ? url + "/" : url.substr(0, slash + 1);
}
}  // namespace
#endif

Gate& App() {
    static Gate gate([] {
        Gate::Hooks h;
        h.openCheck = [](const std::string& url, const std::string& title) { Platform::PassSiteCheck(url, title); };
        h.takeCheck = [](Session& out) {
            std::string cookies, userAgent;
            bool passed = false;
            if (!Platform::TakeSiteCheckResult(cookies, userAgent, passed)) return false;
            out = Session{passed, cookies, userAgent};
            return true;
        };
        h.get = [](const std::string& url, const Session& s, long& status, std::string& body) {
#if defined(PLUNDER_PLATFORM_WINDOWS)
            (void)s;
            // No kept page on the site any more (another check replaced it): the check again.
            if (!WinWeb::FetchPage(url, originOf(url), status, body)) { status = 403; body.clear(); }
#else
            Http::Request r;
            r.url = url;
            r.userAgent = s.userAgent;
            if (!s.cookies.empty()) r.headers.push_back("Cookie: " + s.cookies);
            r.timeoutSeconds = 20;
            r.failOnHttpError = false;   // a 403's body says whether it's the check
            const Http::Response res = Http::Fetch(r);
            status = res.status;
            body = res.body;
            if (!res.ok && status == 0) std::fprintf(stderr, "[SiteCheck] %s: %s\n", url.c_str(), res.error.c_str());
#endif
            std::fprintf(stderr, "[SiteCheck] %s -> %s\n", url.c_str(),
                         status == 0 ? "no answer" : Judge(status, body) == Outcome::NeedsCheck ? "the check" : std::to_string(status).c_str());
        };
        return h;
    }());
    return gate;
}

}  // namespace SiteCheck
