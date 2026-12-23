#pragma once
// An Epic Games Store game's page for Plunder's game page: the text, screenshots, logo and
// trailer, from Epic's public store, no sign-in:
//   launcher.store.epicgames.com/graphql   Catalog.searchStore (the game, found by its title),
//                                          Video.fetchVideoByLocale and Media.getMediaRef (trailers)
//   store-content-ipv4.ak.epicgames.com    the store page's content (carousel, logo, about)
#include <functional>
#include <optional>
#include <string>

#include "../art/MediaStore.h"
#include "StoreCatalog.h"

namespace Stores {

struct EpicPage {
    std::string slug;       // the store page ("hades"); "" when the catalog has none
    StoreDetails details;   // about, developer, publisher, genre, releaseDate, image
    Art::Media media;       // shots, heroUrls, logoUrl, summary, genres, developer, trailer, trailerThumb
    // Where the trailer is, before it's resolved to a stream: a video id
    // (com.epicgames.video://<id>, or a page's recipe that names one) and/or its HLS media ref.
    std::string videoId, hlsRef;
};

// The search request's JSON body: the fields a page needs.
std::string EpicPageSearchBody(const std::string& title);
// The search result that is the game: the same offer id, else the same title (TitleKey). False if none.
bool ParseEpicCatalogEntry(const std::string& searchJson, const std::string& title, const std::string& id, EpicPage& page);
// The store page's content ("products/<slug>"): its productHome page fills in what it has.
void ParseEpicProductPage(const std::string& json, EpicPage& page);
// A trailer from Video.fetchVideoByLocale: the HLS recipe's media ref ("" none).
std::string ParseEpicVideo(const std::string& json);
// A media ref from Media.getMediaRef: its HLS stream (the master playlist) and thumbnail.
bool ParseEpicMediaRef(const std::string& json, std::string& stream, std::string& thumb);
std::string EpicVideoBody(const std::string& videoId);
std::string EpicMediaRefBody(const std::string& mediaRefId);
// Epic's text (markdown with HTML comments and tags) as plain text, paragraphs kept.
std::string EpicPlainText(const std::string& text);
// "2019-12-10T11:00:00.000Z" -> "10 Dec, 2019" (Steam's form); "" for a placeholder year (2099).
std::string EpicDate(const std::string& iso);

class EpicPages {
public:
    // fetch: GET url (post empty) or POST the JSON body; the body ("" for a page that doesn't
    // exist, HTTP 404), or nothing on failure.
    using Fetch = std::function<std::optional<std::string>(const std::string& url, const std::string& post)>;
    EpicPages(std::string dir, Fetch fetch, std::function<long long()> now);
    // Blocking (network on a cache miss): the page, cached for a week ("not on Epic" too; a
    // failed request isn't cached). Nothing when Epic has no such game.
    std::optional<EpicPage> Find(const std::string& title, const std::string& id);

private:
    std::string dir_;
    Fetch fetch_;
    std::function<long long()> now_;
};

// The app's: cached in AppPath("media"), fetched with Http.
EpicPages& AppEpicPages();

}  // namespace Stores
