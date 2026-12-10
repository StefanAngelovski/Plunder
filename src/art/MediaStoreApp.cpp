// The app's media store: AppPath("media"), fetched with Http on background threads.
#include "MediaStore.h"

#include <ctime>

#include "../net/Http.h"
#include "../platform/Platform.h"

namespace Art {

MediaStore& AppMedia() {
    static MediaStore store(
        Platform::AppPath("media"),
        [](const std::string& url, const std::string& path) {
            Http::Request r;
            r.url = url;
            r.timeoutSeconds = 60;
            r.compressed = false;
            return Http::Download(r, path) == Http::Result::Ok;
        },
        [] { return (long long)std::time(nullptr); }, true);
    return store;
}

}  // namespace Art
