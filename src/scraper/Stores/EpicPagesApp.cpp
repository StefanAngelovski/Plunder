// The app's Epic store pages: cached in AppPath("media"), fetched with Http.
#include "../../stores/EpicStorePage.h"

#include <ctime>

#include "../../net/Http.h"
#include "../../platform/Platform.h"

namespace Stores {

EpicPages& AppEpicPages() {
    static EpicPages pages(
        Platform::AppPath("media"),
        [](const std::string& url, const std::string& post) -> std::optional<std::string> {
            Http::Request r;
            r.url = url;
            r.timeoutSeconds = 20;
            r.userAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) EpicGamesLauncher";
            if (!post.empty()) {
                r.postData = post;
                r.headers = {"Content-Type: application/json"};
            }
            Http::Response res = Http::Fetch(r);
            if (!res.ok) return res.status == 404 ? std::optional<std::string>(std::string()) : std::nullopt;   // no such page: an answer
            return res.body;
        },
        [] { return (long long)std::time(nullptr); });
    return pages;
}

}  // namespace Stores
