#pragma once
#include <functional>
#include <optional>
#include <string>

#include "MediaStore.h"

// Screenshots and trailers from the Steam store, for PC games and modern consoles
// (libretro-thumbnails has nothing for them). Only an exact title match counts:
// another game's screenshots are worse than none.
namespace Art {

// Consoles whose games are looked up on Steam: PC, Switch, PS3, PS4, Wii U, Xbox 360.
bool UsesSteam(const std::string& folderKey);

// The site title cleaned up for a store search: "Hollow Knight Silksong v1.0.30",
// "... GOG. 7z", "... [0100...][v0] NSP", "Name (PC ISO)", "Name | 中文" -> the name.
std::string SteamSearchTerm(const std::string& siteTitle);

// The game's own name when the search term names an edition Steam may not list:
// "Name – Voidfarer Edition", "Name: Game of the Year Edition", "Name Ultimate Edition"
// -> "Name". "" when there is no edition to drop.
std::string SteamBaseName(const std::string& term);

// The app id of the storesearch result that is the same game (same Key), else of the
// game re-released ("... Enhanced", "... The Definitive Edition"; *edition = true), 0 if none.
long long SteamPickApp(const std::string& searchJson, const std::string& term, bool* edition = nullptr);

// Media from an appdetails reply: up to 4 screenshots (full size, 1920x1080, else the
// 600x338 thumbnail), the highlighted trailer's HLS stream, and the page details
// (hero art, logo, summary, genres, developer). Nothing without screenshots or a trailer.
std::optional<Media> SteamParseDetails(const std::string& json, long long appId);

// The portrait cover (library capsule, 2x when there is one) from an IStoreBrowseService/GetItems
// reply with assets: newer games keep it under a hashed name; "" if none.
std::string SteamParseCover(const std::string& json);

class SteamMedia {
public:
    // fetch: GET url, the body or nothing on failure. now: seconds (any epoch).
    using Fetch = std::function<std::optional<std::string>(const std::string& url)>;
    SteamMedia(std::string dir, Fetch fetch, std::function<long long()> now);
    // Blocking (network on a cache miss); answers are cached for a week, "not on
    // Steam" too. A failed request isn't cached.
    std::optional<Media> Find(const std::string& siteTitle);
    // The app's portrait cover URL (SteamParseCover), "" if none; cached a week like Find.
    std::string Cover(long long appId);

private:
    std::string dir_;
    Fetch fetch_;
    std::function<long long()> now_;
};

// The app's lookup: cached in AppPath("media"), fetched with Http.
SteamMedia& AppSteamMedia();

}  // namespace Art
