#include "StoreCatalog.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include <json-c/json.h>

#include "../net/Http.h"
#include "../scraper/engine/Html.h"
#include "StoreLibrary.h"

namespace Stores {

namespace {
const char* kBrowserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36";
const char* kEpicAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) EpicGamesLauncher";

json_object* get(json_object* o, const char* key) {
    json_object* v = nullptr;
    return (o && json_object_is_type(o, json_type_object) && json_object_object_get_ex(o, key, &v)) ? v : nullptr;
}
std::string str(json_object* o, const char* key) {
    json_object* v = get(o, key);
    if (!v) return "";
    if (json_object_is_type(v, json_type_string)) return json_object_get_string(v);
    if (json_object_is_type(v, json_type_int)) return std::to_string(json_object_get_int64(v));
    return "";
}
json_object* arr(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return v && json_object_is_type(v, json_type_array) ? v : nullptr;
}
bool httpsUrl(const std::string& s) { return s.rfind("https://", 0) == 0; }
bool safeId(const std::string& id) {
    if (id.empty() || id.size() > 120) return false;
    for (unsigned char c : id)
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.') return false;
    return true;
}

// HTML text to plain text: tags dropped, the common entities decoded, whitespace collapsed.
std::string plainText(const std::string& html) {
    std::string out;
    bool inTag = false;
    for (size_t i = 0; i < html.size(); ++i) {
        const char c = html[i];
        if (inTag) { if (c == '>') inTag = false; continue; }   // inline tags: nothing in their place
        if (c == '<') {
            // <br> and </p> end a line
            const std::string head = html.substr(i, 4);
            if (head == "<br>" || head == "<br/" || head == "<br " || html.compare(i, 4, "</p>") == 0) out += '\n';
            inTag = true;
            continue;
        }
        if (c == '&') {
            static const std::pair<const char*, const char*> ents[] = {
                {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"}, {"&nbsp;", " "}};
            bool done = false;
            for (const auto& e : ents)
                if (html.compare(i, std::string(e.first).size(), e.first) == 0) {
                    out += e.second;
                    i += std::string(e.first).size() - 1;
                    done = true;
                    break;
                }
            if (done) continue;
        }
        out += c;
    }
    // collapse spaces, keep single line breaks
    std::string clean;
    bool space = false;
    for (char c : out) {
        if (c == '\n') {
            while (!clean.empty() && clean.back() == ' ') clean.pop_back();
            if (!clean.empty() && clean.back() != '\n') clean += '\n';
            space = false;
            continue;
        }
        if (std::isspace((unsigned char)c)) { space = true; continue; }
        if (space && !clean.empty() && clean.back() != '\n') clean += ' ';
        space = false;
        clean += c;
    }
    while (!clean.empty() && (clean.back() == '\n' || clean.back() == ' ')) clean.pop_back();
    return clean;
}

std::string money(long long cents, const std::string& currency) {
    char buf[64];
    if (currency == "USD") std::snprintf(buf, sizeof buf, "$%lld.%02lld", cents / 100, cents % 100);
    else if (currency == "EUR") std::snprintf(buf, sizeof buf, "%lld.%02lld \xE2\x82\xAC", cents / 100, cents % 100);
    else if (currency == "GBP") std::snprintf(buf, sizeof buf, "\xC2\xA3%lld.%02lld", cents / 100, cents % 100);
    else std::snprintf(buf, sizeof buf, "%lld.%02lld %s", cents / 100, cents % 100, currency.c_str());
    return cents == 0 ? "Free" : buf;
}

StoreGame catalogGame(const std::string& store, const std::string& id, const std::string& title) {
    StoreGame g;
    g.store = store;
    g.id = id;
    g.title = title;
    g.owned = false;
    g.via = StoreName(store);
    return g;
}
}  // namespace

const std::vector<std::string>& CatalogStores() {
    static const std::vector<std::string> stores = {"steam", "epic", "gog", "ea", "ubisoft", "itch"};
    return stores;
}

bool CatalogSearchable(const std::string& store) {
    return store == "steam" || store == "gog" || store == "epic" || store == "itch";
}

std::string QueryEscape(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// ---- Steam ----
std::vector<StoreGame> ParseSteamSearch(const std::string& json) {
    std::vector<StoreGame> out;
    json_object* root = json_tokener_parse(json.c_str());
    if (json_object* items = arr(root, "items")) {
        for (size_t i = 0; i < json_object_array_length(items); ++i) {
            json_object* it = json_object_array_get_idx(items, i);
            const std::string type = str(it, "type"), id = str(it, "id"), name = str(it, "name");
            if ((!type.empty() && type != "app") || !safeId(id) || name.empty()) continue;
            StoreGame g = catalogGame("steam", id, name);
            g.storeUri = "https://store.steampowered.com/app/" + id + "/";
            g.coverUrl = "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/" + id + "/library_600x900.jpg";
            if (json_object* price = get(it, "price"); price && get(price, "final"))
                g.price = money(json_object_get_int64(get(price, "final")), str(price, "currency"));
            out.push_back(std::move(g));
        }
    }
    if (root) json_object_put(root);
    return out;
}

StoreDetails ParseSteamDetails(const std::string& json, const std::string& id) {
    StoreDetails d;
    json_object* root = json_tokener_parse(json.c_str());
    json_object* data = get(get(root, id.c_str()), "data");
    if (data) {
        d.about = plainText(str(data, "short_description"));
        if (json_object* devs = arr(data, "developers"); devs && json_object_array_length(devs) > 0)
            d.developer = json_object_get_string(json_object_array_get_idx(devs, 0));
        if (json_object* pubs = arr(data, "publishers"); pubs && json_object_array_length(pubs) > 0)
            d.publisher = json_object_get_string(json_object_array_get_idx(pubs, 0));
        if (json_object* genres = arr(data, "genres")) {
            for (size_t i = 0; i < json_object_array_length(genres) && i < 3; ++i) {
                const std::string g = str(json_object_array_get_idx(genres, i), "description");
                if (!g.empty()) d.genre += (d.genre.empty() ? "" : ", ") + g;
            }
        }
        d.releaseDate = str(get(data, "release_date"), "date");
        d.price = str(get(data, "price_overview"), "final_formatted");
        if (d.price.empty()) {
            json_object* free = get(data, "is_free");
            if (free && json_object_get_boolean(free)) d.price = "Free";
        }
        const std::string image = str(data, "header_image");
        if (httpsUrl(image)) d.image = image;
    }
    if (root) json_object_put(root);
    return d;
}

// ---- GOG ----
std::vector<StoreGame> ParseGogCatalog(const std::string& json) {
    std::vector<StoreGame> out;
    json_object* root = json_tokener_parse(json.c_str());
    if (json_object* products = arr(root, "products")) {
        for (size_t i = 0; i < json_object_array_length(products); ++i) {
            json_object* p = json_object_array_get_idx(products, i);
            const std::string id = str(p, "id"), title = str(p, "title"), type = str(p, "productType");
            if (!safeId(id) || title.empty() || (!type.empty() && type != "game" && type != "pack")) continue;
            StoreGame g = catalogGame("gog", id, title);
            const std::string link = str(p, "storeLink");
            if (link.rfind("https://www.gog.com/", 0) == 0) g.storeUri = link;
            std::string cover = str(p, "coverVertical");
            if (!httpsUrl(cover)) cover = str(p, "coverHorizontal");
            if (httpsUrl(cover)) g.coverUrl = cover;
            g.price = str(get(p, "price"), "final");
            out.push_back(std::move(g));
        }
    }
    if (root) json_object_put(root);
    return out;
}

StoreDetails ParseGogDetails(const std::string& json) {
    StoreDetails d;
    json_object* root = json_tokener_parse(json.c_str());
    if (root) {
        json_object* desc = get(root, "description");
        d.about = plainText(str(desc, "lead"));
        if (d.about.empty()) d.about = plainText(str(desc, "full"));
        if (d.about.size() > 1500) d.about = d.about.substr(0, 1500) + "\xE2\x80\xA6";
        const std::string date = str(root, "release_date");
        if (date.size() >= 10) d.releaseDate = date.substr(0, 10);
        std::string image = str(get(root, "images"), "background");
        if (image.rfind("//", 0) == 0) image = "https:" + image;
        if (httpsUrl(image)) d.image = image;
        json_object_put(root);
    }
    return d;
}

// ---- Epic ----
std::string EpicSearchBody(const std::string& query, int count) {
    json_object* body = json_object_new_object();
    json_object_object_add(body, "query", json_object_new_string(
        "query searchStoreQuery($keywords: String, $count: Int, $country: String!, $locale: String) {"
        " Catalog { searchStore(keywords: $keywords, count: $count, country: $country, locale: $locale,"
        " category: \"games/edition/base\") { elements { title id namespace productSlug urlSlug"
        " keyImages { type url } catalogNs { mappings(pageType: \"productHome\") { pageSlug pageType } }"
        " price(country: $country) { totalPrice { fmtPrice(locale: $locale) { discountPrice } } } } } } }"));
    json_object* vars = json_object_new_object();
    json_object_object_add(vars, "keywords", json_object_new_string(query.c_str()));
    json_object_object_add(vars, "count", json_object_new_int(count));
    json_object_object_add(vars, "country", json_object_new_string("US"));
    json_object_object_add(vars, "locale", json_object_new_string("en-US"));
    json_object_object_add(body, "variables", vars);
    std::string out = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
    json_object_put(body);
    return out;
}

std::vector<StoreGame> ParseEpicSearch(const std::string& json) {
    std::vector<StoreGame> out;
    json_object* root = json_tokener_parse(json.c_str());
    json_object* elements = arr(get(get(get(root, "data"), "Catalog"), "searchStore"), "elements");
    if (elements) {
        for (size_t i = 0; i < json_object_array_length(elements); ++i) {
            json_object* e = json_object_array_get_idx(elements, i);
            const std::string id = str(e, "id"), title = str(e, "title");
            if (!safeId(id) || title.empty()) continue;
            StoreGame g = catalogGame("epic", id, title);
            std::string slug;
            if (json_object* maps = arr(get(e, "catalogNs"), "mappings"))
                for (size_t m = 0; m < json_object_array_length(maps) && slug.empty(); ++m) {
                    json_object* mp = json_object_array_get_idx(maps, m);
                    if (str(mp, "pageType") == "productHome") slug = str(mp, "pageSlug");
                }
            if (slug.empty()) slug = str(e, "productSlug");
            if (slug.empty()) slug = str(e, "urlSlug");
            if (const size_t at = slug.find('/'); at != std::string::npos) slug = slug.substr(0, at);
            if (safeId(slug)) g.storeUri = "https://store.epicgames.com/p/" + slug;
            if (json_object* imgs = arr(e, "keyImages")) {
                std::map<std::string, std::string> byType;
                for (size_t k = 0; k < json_object_array_length(imgs); ++k) {
                    json_object* im = json_object_array_get_idx(imgs, k);
                    const std::string url = str(im, "url");
                    if (httpsUrl(url)) byType[str(im, "type")] = url;
                }
                for (const char* t : {"OfferImageTall", "DieselStoreFrontTall", "Thumbnail", "OfferImageWide", "DieselStoreFrontWide"})
                    if (byType.count(t)) { g.coverUrl = EpicListCover(byType[t]); break; }
            }
            g.price = str(get(get(get(e, "price"), "totalPrice"), "fmtPrice"), "discountPrice");
            if (g.price == "0") g.price = "Free";
            out.push_back(std::move(g));
        }
    }
    if (root) json_object_put(root);
    return out;
}

// ---- itch.io ----
std::vector<StoreGame> ParseItchSearch(const std::string& html) {
    std::vector<StoreGame> out;
    Html page(html);
    if (!page.ok()) return out;
    std::set<std::string> seen;
    for (Html::Node cell : page.all("div.game_cell")) {
        const std::string id = Html::attr(cell, "data-game_id");
        Html::Node link = page.first("a.title", cell);
        if (!link) link = page.first("a.game_link", cell);
        const std::string title = Html::text(link), url = Html::attr(link, "href");
        if (!safeId(id) || title.empty() || !seen.insert(id).second) continue;
        StoreGame g = catalogGame("itch", id, title);
        if (httpsUrl(url) && url.find(".itch.io/") != std::string::npos) g.storeUri = url;
        Html::Node img = page.first("img", cell);
        std::string cover = Html::attr(img, "data-lazy_src");
        if (cover.empty()) cover = Html::attr(img, "src");
        if (httpsUrl(cover)) g.coverUrl = cover;
        g.price = Html::text(page.first(".price_value", cell));
        out.push_back(std::move(g));
    }
    return out;
}

// ---- Asking the stores ----
std::vector<StoreGame> SearchCatalog(const std::string& store, const std::string& query, std::string* error) {
    if (error) error->clear();
    if (!CatalogSearchable(store) || query.empty()) return {};
    Http::Request r;
    r.timeoutSeconds = 15;
    r.userAgent = kBrowserAgent;
    if (store == "steam") {
        r.url = "https://store.steampowered.com/api/storesearch/?term=" + QueryEscape(query) + "&l=english&cc=US";
    } else if (store == "gog") {
        r.url = "https://catalog.gog.com/v1/catalog?limit=48&query=like:" + QueryEscape(query) +
                "&order=desc:score&productType=in:game,pack&page=1&countryCode=US&locale=en-US&currencyCode=USD";
    } else if (store == "epic") {
        r.url = "https://launcher.store.epicgames.com/graphql";
        r.postData = EpicSearchBody(query, 40);
        r.headers = {"Content-Type: application/json"};
        r.userAgent = kEpicAgent;
    } else if (store == "itch") {
        r.url = "https://itch.io/search?q=" + QueryEscape(query);
    }
    const Http::Response resp = Http::Fetch(r);
    if (!resp.ok) {
        if (error) *error = resp.error.empty() ? "HTTP " + std::to_string(resp.status) : resp.error;
        return {};
    }
    if (store == "steam") return ParseSteamSearch(resp.body);
    if (store == "gog") return GogSearchResults(resp.body, query);
    if (store == "epic") return ParseEpicSearch(resp.body);
    return ParseItchSearch(resp.body);
}

StoreDetails FetchDetails(const StoreGame& g) {
    Http::Request r;
    r.timeoutSeconds = 15;
    r.userAgent = kBrowserAgent;
    if (g.store == "steam" && safeId(g.id)) {
        r.url = "https://store.steampowered.com/api/appdetails?appids=" + g.id + "&l=english&cc=US";
        const Http::Response resp = Http::Fetch(r);
        if (resp.ok) return ParseSteamDetails(resp.body, g.id);
    } else if (g.store == "gog" && safeId(g.id)) {
        r.url = "https://api.gog.com/products/" + g.id + "?expand=description&locale=en-US";
        const Http::Response resp = Http::Fetch(r);
        if (resp.ok) return ParseGogDetails(resp.body);
    }
    return {};
}

std::vector<StoreGame> GogSearchResults(const std::string& json, const std::string& query) {
    return LibraryMatches(ParseGogCatalog(json), "", query);
}

// ---- Matching with the library ----
std::string TitleKey(const std::string& title) {
    // Marks that differ between stores for the same game: apostrophes go, trademark signs go,
    // dashes split words. Other non-ASCII letters stay as they are.
    std::string t = title;
    const std::pair<const char*, const char*> marks[] = {
        {"\xE2\x80\x99", ""}, {"\xE2\x84\xA2", ""}, {"\xC2\xAE", ""}, {"\xC2\xA9", ""}, {"\xE2\x80\x93", " "}, {"\xE2\x80\x94", " "}};
    for (const auto& m : marks)
        for (size_t at; (at = t.find(m.first)) != std::string::npos;) t.replace(at, std::string(m.first).size(), m.second);
    std::string out;
    bool space = false;
    for (unsigned char c : t) {
        if (c == '\'') continue;
        if (std::isalnum(c) || c >= 0x80) {
            if (space && !out.empty()) out += ' ';
            space = false;
            out += (char)std::tolower(c);
        } else {
            space = true;
        }
    }
    return out;
}

std::vector<StoreGame> LibraryMatches(const std::vector<StoreGame>& library, const std::string& store, const std::string& query) {
    std::vector<std::string> words;
    std::istringstream in(TitleKey(query));
    for (std::string w; in >> w;) words.push_back(w);
    std::vector<StoreGame> out;
    for (const auto& g : library) {
        if (!store.empty() && g.store != store) continue;
        const std::string key = " " + TitleKey(g.title) + " ";
        bool all = true;
        for (const auto& w : words) if (key.find(w) == std::string::npos) { all = false; break; }
        if (all) out.push_back(g);
    }
    return out;
}

std::vector<StoreGame> WithLibrary(const std::vector<StoreGame>& results, const std::vector<StoreGame>& lib) {
    std::map<std::string, size_t> byId, byTitle;
    for (size_t i = 0; i < lib.size(); ++i) {
        byId[lib[i].store + ":" + lib[i].id] = i;
        byTitle.emplace(lib[i].store + ":" + TitleKey(lib[i].title), i);
    }
    std::vector<bool> used(lib.size(), false);
    std::vector<StoreGame> matched;
    for (const auto& r : results) {
        auto it = byId.find(r.store + ":" + r.id);
        bool found = it != byId.end();
        if (!found) { it = byTitle.find(r.store + ":" + TitleKey(r.title)); found = it != byTitle.end(); }
        if (!found || used[it->second]) { matched.push_back(r); continue; }
        used[it->second] = true;
        StoreGame g = lib[it->second];
        g.owned = true;
        if (g.storeUri.empty()) g.storeUri = r.storeUri;
        if (g.coverPath.empty() && g.coverUrl.empty()) g.coverUrl = r.coverUrl;
        if (g.price.empty()) g.price = r.price;
        matched.push_back(std::move(g));
    }
    std::vector<StoreGame> out;
    for (size_t i = 0; i < lib.size(); ++i) if (!used[i]) out.push_back(lib[i]);
    // Library matches first only when they're not in the results; then the store's ranking.
    for (auto& g : matched) out.push_back(std::move(g));
    return out;
}

// ---- Links ----
std::string StoreLink(const StoreGame& g) { return "store:" + g.store + ":" + g.id; }

bool ParseStoreLink(const std::string& link, std::string& store, std::string& id) {
    if (link.rfind("store:", 0) != 0) return false;
    const size_t at = link.find(':', 6);
    if (at == std::string::npos) return false;
    store = link.substr(6, at - 6);
    id = link.substr(at + 1);
    return !store.empty() && !id.empty();
}

namespace {
std::mutex g_seenMutex;
std::map<std::string, StoreGame>& seenGames() {
    static std::map<std::string, StoreGame> m;
    return m;
}
}  // namespace

void Remember(const std::vector<StoreGame>& games) {
    std::lock_guard<std::mutex> l(g_seenMutex);
    auto& m = seenGames();
    if (m.size() > 5000) m.clear();
    for (const auto& g : games) m[StoreLink(g)] = g;
}

bool Find(const std::string& link, StoreGame& out) {
    std::string store, id;
    if (!ParseStoreLink(link, store, id)) return false;
    for (const auto& g : Games())
        if (g.store == store && g.id == id) { out = g; out.owned = true; return true; }
    std::lock_guard<std::mutex> l(g_seenMutex);
    auto it = seenGames().find(link);
    if (it == seenGames().end()) return false;
    out = it->second;
    // A remembered result the library has since gained: take the library's state.
    if (!out.owned)
        for (const auto& g : WithLibrary({out}, LibraryMatches(Games(), store, out.title)))
            if (g.owned && TitleKey(g.title) == TitleKey(out.title)) { out = g; break; }
    return true;
}

}  // namespace Stores
