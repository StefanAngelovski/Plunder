#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ArtMatch.h"

// Screenshots and trailers per game: plunder-art's media-<KEY>.tsv.gz indexes,
// fetched per console on first use and refreshed weekly, cached in a folder.
namespace Art {

struct Media {
    std::string titleUrl, snapUrl;   // libretro-thumbnails PNGs; "" when there is none
    std::string trailer;             // a link to play ("" none): YouTube watch URL or a video file
    std::string youtubeId;           // set when the trailer is on YouTube
    std::vector<std::string> shots;  // more screenshots (Steam), after titleUrl / snapUrl
    // Steam and Epic only: for the game page's hero.
    std::vector<std::string> heroUrls;   // wide art to try in order (library hero, a big screenshot)
    std::string logoUrl;                 // the game's logo, transparent PNG (may not exist)
    std::string summary, genres, developer;
    std::string trailerThumb;            // the trailer's picture when it isn't on YouTube (Epic), "" none
    std::string source;                  // the store the pictures are from: "Epic Games" ("" = Steam / libretro)
    long long steamAppId = 0;            // Steam: the game found (its store art, SteamCoverUrl)
};

class MediaStore {
public:
    using Fetch = std::function<bool(const std::string& url, const std::string& path)>;
    // fetch: downloads url to path (true on success). now: seconds (any epoch).
    // async: fetch on a background thread (the app); false runs it inline (tests).
    MediaStore(std::string dir, Fetch fetch, std::function<long long()> now, bool async);
    ~MediaStore();
    // The game's media, from the cached index for the console. Without a cached index
    // it starts the download and returns nothing, with *pending = true while it runs.
    // A stale index (7 days) still answers while it refreshes.
    std::optional<Media> Find(const std::string& folderKey, const std::string& title, bool* pending);

private:
    struct Console {
        std::shared_ptr<const Index> index;
        long long loadedAt = 0, failedAt = 0;
        bool fetching = false;
    };
    void startFetch(const std::string& key);   // m_ held
    void fetchNow(const std::string& key);     // not holding m_
    std::shared_ptr<const Index> loadCached(const std::string& key, long long* mtime) const;

    std::string dir_;
    Fetch fetch_;
    std::function<long long()> now_;
    bool async_;
    std::mutex m_;
    std::map<std::string, Console> consoles_;
    std::shared_ptr<bool> alive_;
};

// The app's store (AppPath("media")), fetching with Http on background threads.
MediaStore& AppMedia();

}  // namespace Art
