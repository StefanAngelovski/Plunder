// The app's Steam lookup: cached in AppPath("media"), fetched with Http.
#include "SteamMedia.h"

#include <ctime>

#include "../net/Http.h"
#include "../platform/Platform.h"

namespace Art {

SteamMedia& AppSteamMedia() {
    static SteamMedia steam(
        Platform::AppPath("media"),
        [](const std::string& url) -> std::optional<std::string> {
            Http::Request r;
            r.url = url;
            r.timeoutSeconds = 20;
            Http::Response res = Http::Fetch(r);
            if (!res.ok) return std::nullopt;
            return res.body;
        },
        [] { return (long long)std::time(nullptr); });
    return steam;
}

}  // namespace Art
