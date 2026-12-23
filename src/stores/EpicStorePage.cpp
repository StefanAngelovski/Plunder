#include "EpicStorePage.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <sys/stat.h>
#include <vector>

#include <json-c/json.h>

namespace Stores {

namespace {
constexpr long long kWeek = 7LL * 24 * 3600;
constexpr size_t kMaxShots = 4;
constexpr int kCacheFormat = 2;   // 2: newer (MP4) trailers
const char* kGraphql = "https://launcher.store.epicgames.com/graphql";
const char* kContent = "https://store-content-ipv4.ak.epicgames.com/api/en-US/content/products/";

json_object* get(json_object* o, const char* key) {
    json_object* v = nullptr;
    return (o && json_object_is_type(o, json_type_object) && json_object_object_get_ex(o, key, &v)) ? v : nullptr;
}
std::string str(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return v && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}
json_object* arr(json_object* o, const char* key) {
    json_object* v = get(o, key);
    return v && json_object_is_type(v, json_type_array) ? v : nullptr;
}
bool httpsUrl(const std::string& s) { return s.rfind("https://", 0) == 0 && s.find_first_of(" \t\r\n\"") == std::string::npos; }
bool safeSlug(const std::string& s) {
    if (s.empty() || s.size() > 120) return false;
    for (unsigned char c : s)
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.') return false;
    return true;
}
bool hexId(const std::string& s) {   // media refs and video ids: hex, maybe with dashes
    if (s.empty() || s.size() > 64) return false;
    for (unsigned char c : s)
        if (!std::isxdigit(c) && c != '-') return false;
    return true;
}
void addShot(Art::Media& m, const std::string& url) {
    if (!httpsUrl(url) || m.shots.size() >= kMaxShots) return;
    for (const auto& s : m.shots) if (s == url) return;
    m.shots.push_back(url);
}
void addHero(Art::Media& m, const std::string& url) {
    if (!httpsUrl(url)) return;
    for (const auto& h : m.heroUrls) if (h == url) return;
    m.heroUrls.push_back(url);
}
// A logo wide enough to stand in for the title: Epic's names carry the size ("...-350x100-...");
// a square one ("400x400") is an icon.
bool wideLogo(const std::string& url) {
    for (size_t i = 0; i < url.size(); ++i) {
        if (!std::isdigit((unsigned char)url[i]) || (i > 0 && std::isdigit((unsigned char)url[i - 1]))) continue;
        int w = 0, h = 0, n = 0;
        if (std::sscanf(url.c_str() + i, "%dx%d%n", &w, &h, &n) == 2 && n > 0 && w > 0 && h > 0) return w >= 2 * h;
    }
    return true;   // no size in the name: trust it
}
// Epic's newer videos (com.epicgames.video.qs://<id>, and the ids store pages name): an MP4 file.
std::string qsVideo(const std::string& id) { return "https://epic-games-store-cdn.qstv.on.epicgames.com/output/" + id + "/output.mp4"; }
std::string percentDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
            out += (char)std::stoi(s.substr(i + 1, 2), nullptr, 16);
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}
std::string graphqlBody(const char* query, std::initializer_list<std::pair<const char*, std::string>> vars) {
    json_object* body = json_object_new_object();
    json_object_object_add(body, "query", json_object_new_string(query));
    json_object* v = json_object_new_object();
    for (const auto& [k, val] : vars) json_object_object_add(v, k, json_object_new_string(val.c_str()));
    json_object_object_add(body, "variables", v);
    std::string out = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
    json_object_put(body);
    return out;
}
// A page's video: its "recipes" (JSON in a string) by locale, each a list of recipes, or a
// video id (to ask Video.fetchVideoByLocale about).
void readRecipes(const std::string& recipes, EpicPage& page) {
    json_object* r = json_tokener_parse(recipes.c_str());
    if (!r || !json_object_is_type(r, json_type_object)) { if (r) json_object_put(r); return; }
    json_object* loc = get(r, "en-US");
    if (!loc) {
        json_object_object_foreach(r, k, v) { (void)k; loc = v; break; }
    }
    if (loc && json_object_is_type(loc, json_type_string)) {
        const std::string id = json_object_get_string(loc);
        if (hexId(id) && page.media.trailer.empty()) page.media.trailer = qsVideo(id);
    } else if (loc && json_object_is_type(loc, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(loc); ++i) {
            json_object* rec = json_object_array_get_idx(loc, i);
            if (str(rec, "recipe") != "video-hls") continue;
            std::string stream, thumb;
            if (json_object* outs = arr(rec, "outputs"))
                for (size_t j = 0; j < json_object_array_length(outs); ++j) {
                    json_object* o = json_object_array_get_idx(outs, j);
                    const std::string key = str(o, "key"), url = str(o, "url");
                    if (key == "manifest" && url.find(".m3u8") != std::string::npos) stream = url;
                    if (key == "thumbnail") thumb = url;
                }
            if (httpsUrl(stream)) {
                page.media.trailer = stream;
                if (httpsUrl(thumb)) page.media.trailerThumb = thumb;
            } else if (hexId(str(rec, "mediaRefId")) && page.hlsRef.empty()) {
                page.hlsRef = str(rec, "mediaRefId");
            }
            break;
        }
    }
    json_object_put(r);
}
std::string escapeLine(const std::string& v) {
    std::string out;
    for (char c : v) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out;
}
std::string unescapeLine(const std::string& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) { out += v[i + 1] == 'n' ? '\n' : v[i + 1]; ++i; }
        else out += v[i];
    }
    return out;
}
}  // namespace

std::string EpicPageSearchBody(const std::string& title) {
    return graphqlBody(
        "query epicPage($keywords: String, $country: String!, $locale: String) {"
        " Catalog { searchStore(keywords: $keywords, count: 10, country: $country, locale: $locale,"
        " category: \"games/edition/base\") { elements { title id namespace description developerDisplayName"
        " publisherDisplayName releaseDate productSlug urlSlug keyImages { type url } tags { name groupName }"
        " catalogNs { mappings(pageType: \"productHome\") { pageSlug pageType } } } } } }",
        {{"keywords", title}, {"country", "US"}, {"locale", "en-US"}});
}

std::string EpicVideoBody(const std::string& videoId) {
    return graphqlBody("query epicVideo($id: String!) { Video { fetchVideoByLocale(videoId: $id, locale: \"en-US\") { recipe mediaRefId } } }",
                       {{"id", videoId}});
}

std::string EpicMediaRefBody(const std::string& mediaRefId) {
    return graphqlBody("query epicMedia($id: String!) { Media { getMediaRef(mediaRefId: $id) { outputs { url key contentType } } } }",
                       {{"id", mediaRefId}});
}

std::string EpicDate(const std::string& iso) {
    int y = 0, mo = 0, d = 0;
    if (std::sscanf(iso.c_str(), "%4d-%2d-%2d", &y, &mo, &d) != 3 || mo < 1 || mo > 12 || d < 1 || d > 31) return "";
    if (y < 1970 || y >= 2090) return "";   // Epic's "to be announced" is 2099
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d %s, %d", d, months[mo - 1], y);
    return buf;
}

std::string EpicPlainText(const std::string& source) {
    // 1. Images go ("![alt](url)", also inside a link: "[![alt](url)](link)"), then HTML comments
    //    and tags; links keep their text; entities decode.
    std::string text;
    for (size_t i = 0; i < source.size(); ++i) {
        if (source.compare(i, 2, "![") == 0) {
            const size_t close = source.find("](", i);
            const size_t end = close == std::string::npos ? std::string::npos : source.find(')', close);
            if (end != std::string::npos && source.find('\n', i) > close) { i = end; continue; }
        }
        text += source[i];
    }
    std::string s;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text.compare(i, 4, "<!--") == 0) {
            const size_t end = text.find("-->", i + 4);
            if (end == std::string::npos) break;
            i = end + 2;
            continue;
        }
        if (text[i] == '<') {
            const size_t end = text.find('>', i);
            if (end == std::string::npos) break;
            const std::string tag = text.substr(i, end - i + 1);
            if (tag.rfind("<br", 0) == 0 || tag == "</p>" || tag == "</li>" || tag.rfind("</h", 0) == 0) s += '\n';
            i = end;
            continue;
        }
        if (text[i] == '[') {   // [text](url)
            const size_t close = text.find("](", i);
            const size_t end = close == std::string::npos ? std::string::npos : text.find(')', close);
            if (end != std::string::npos && text.find('\n', i) > close) {
                s += text.substr(i + 1, close - i - 1);   // "" for a link that only held a picture
                i = end;
                continue;
            }
        }
        if (text[i] == '&') {
            static const std::pair<const char*, const char*> ents[] = {
                {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"}, {"&nbsp;", " "}};
            bool done = false;
            for (const auto& e : ents)
                if (text.compare(i, std::strlen(e.first), e.first) == 0) { s += e.second; i += std::strlen(e.first) - 1; done = true; break; }
            if (done) continue;
        }
        s += text[i];
    }
    // 2. Line by line: emphasis marks, heading marks and quote marks go, bullets become "•".
    std::istringstream in(s);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        std::string t;
        for (size_t i = 0; i < line.size(); ++i) {
            if ((line[i] == '*' || line[i] == '_') && i + 1 < line.size() && line[i + 1] == line[i]) { ++i; continue; }
            const char c = line[i] == '\t' || line[i] == '\r' ? ' ' : line[i];
            if (c == ' ' && !t.empty() && t.back() == ' ') continue;   // one space where a picture or tab was
            t += c;
        }
        const size_t a = t.find_first_not_of(' ');
        t = a == std::string::npos ? "" : t.substr(a, t.find_last_not_of(' ') - a + 1);
        while (!t.empty() && (t[0] == '#' || t[0] == '>')) t = t.substr(t.find_first_not_of("#> ") == std::string::npos ? t.size() : t.find_first_not_of("#> "));
        if (t.size() > 1 && (t[0] == '-' || t[0] == '*') && t[1] == ' ') t = "\xE2\x80\xA2 " + t.substr(2);
        lines.push_back(t);
    }
    // 3. One blank line at most between paragraphs, none at the ends.
    std::string out;
    int blanks = 0;
    for (const auto& l : lines) {
        if (l.empty()) { ++blanks; continue; }
        if (!out.empty()) out += blanks > 0 ? "\n\n" : "\n";
        blanks = 0;
        out += l;
    }
    return out;
}

bool ParseEpicCatalogEntry(const std::string& json, const std::string& title, const std::string& id, EpicPage& page) {
    json_object* root = json_tokener_parse(json.c_str());
    json_object* elements = arr(get(get(get(root, "data"), "Catalog"), "searchStore"), "elements");
    json_object* pick = nullptr;
    if (elements) {
        const std::string want = TitleKey(title);
        for (int pass = 0; pass < 2 && !pick; ++pass)
            for (size_t i = 0; i < json_object_array_length(elements) && !pick; ++i) {
                json_object* e = json_object_array_get_idx(elements, i);
                if (pass == 0 ? (!id.empty() && str(e, "id") == id) : (!want.empty() && TitleKey(str(e, "title")) == want)) pick = e;
            }
    }
    if (!pick) {
        if (root) json_object_put(root);
        return false;
    }
    std::string slug;
    if (json_object* maps = arr(get(pick, "catalogNs"), "mappings"))
        for (size_t j = 0; j < json_object_array_length(maps) && slug.empty(); ++j) {
            json_object* mp = json_object_array_get_idx(maps, j);
            if (str(mp, "pageType") == "productHome") slug = str(mp, "pageSlug");
        }
    if (slug.empty()) slug = str(pick, "productSlug");
    if (slug.empty()) slug = str(pick, "urlSlug");
    if (const size_t at = slug.find('/'); at != std::string::npos) slug = slug.substr(0, at);
    if (safeSlug(slug)) page.slug = slug;

    Art::Media& m = page.media;
    m.source = "Epic Games";
    m.summary = EpicPlainText(str(pick, "description"));
    m.developer = str(pick, "developerDisplayName");
    page.details.about = m.summary;
    page.details.developer = m.developer;
    page.details.publisher = str(pick, "publisherDisplayName");
    page.details.releaseDate = EpicDate(str(pick, "releaseDate"));
    if (json_object* tags = arr(pick, "tags"))
        for (size_t j = 0, n = 0; j < json_object_array_length(tags) && n < 3; ++j) {
            json_object* t = json_object_array_get_idx(tags, j);
            const std::string name = str(t, "name");
            if (str(t, "groupName") != "genre" || name.empty()) continue;
            m.genres += (m.genres.empty() ? "" : ", ") + name;
            ++n;
        }
    page.details.genre = m.genres;
    std::string wide, tall;
    if (json_object* imgs = arr(pick, "keyImages"))
        for (size_t j = 0; j < json_object_array_length(imgs); ++j) {
            json_object* im = json_object_array_get_idx(imgs, j);
            const std::string type = str(im, "type"), url = str(im, "url");
            if (type == "GalleryImage") addShot(m, url);
            else if ((type == "DieselStoreFrontWide" || type == "OfferImageWide") && wide.empty() && httpsUrl(url)) wide = url;
            else if ((type == "OfferImageTall" || type == "DieselStoreFrontTall") && tall.empty() && httpsUrl(url)) tall = url;
            else if (type == "heroCarouselVideo" && page.videoId.empty() && url.rfind("com.epicgames.video://", 0) == 0) {
                const std::string vid = url.substr(std::strlen("com.epicgames.video://"));
                if (hexId(vid)) page.videoId = vid;
            } else if (type == "heroCarouselVideo" && m.trailer.empty() && url.rfind("com.epicgames.video.qs://", 0) == 0) {
                // "com.epicgames.video.qs://<id>?cover=<picture, percent-encoded>"
                const std::string rest = url.substr(std::strlen("com.epicgames.video.qs://"));
                const size_t q = rest.find('?');
                const std::string vid = rest.substr(0, q);
                if (!hexId(vid)) continue;
                m.trailer = qsVideo(vid);
                if (q != std::string::npos)
                    if (const size_t c = rest.find("cover=", q); c != std::string::npos) {
                        const std::string cover = percentDecode(rest.substr(c + 6, rest.find('&', c) - (c + 6)));
                        if (httpsUrl(cover)) m.trailerThumb = cover;
                    }
            }
        }
    if (!wide.empty()) addHero(m, wide);   // the store page's hero, when it has one, goes first (ParseEpicProductPage)
    page.details.image = !wide.empty() ? wide : tall;
    json_object_put(root);
    return true;
}

void ParseEpicProductPage(const std::string& json, EpicPage& page) {
    json_object* root = json_tokener_parse(json.c_str());
    json_object* pages = arr(root, "pages");
    json_object* home = nullptr;
    if (pages) {
        for (size_t i = 0; i < json_object_array_length(pages) && !home; ++i) {
            json_object* p = json_object_array_get_idx(pages, i);
            if (str(p, "type") == "productHome") home = p;
        }
        if (!home && json_object_array_length(pages) == 1) home = json_object_array_get_idx(pages, 0);
    }
    json_object* data = get(home, "data");
    if (!data) {
        if (root) json_object_put(root);
        return;
    }
    Art::Media& m = page.media;
    m.source = "Epic Games";
    // Screenshots: the carousel's pictures, ahead of the catalog's gallery.
    std::vector<std::string> shots;
    if (json_object* items = arr(get(data, "carousel"), "items"))
        for (size_t i = 0; i < json_object_array_length(items); ++i) {
            json_object* it = json_object_array_get_idx(items, i);
            const std::string src = str(get(it, "image"), "src");
            if (httpsUrl(src) && shots.size() < kMaxShots) shots.push_back(src);
            const std::string recipes = str(get(it, "video"), "recipes");
            if (!recipes.empty() && m.trailer.empty()) readRecipes(recipes, page);
        }
    if (json_object* gal = arr(get(data, "gallery"), "galleryImages"))
        for (size_t i = 0; i < json_object_array_length(gal) && shots.size() < kMaxShots; ++i)
            if (const std::string src = str(json_object_array_get_idx(gal, i), "src"); httpsUrl(src)) shots.push_back(src);
    if (!shots.empty()) {
        for (const auto& s : m.shots) if (shots.size() < kMaxShots) shots.push_back(s);
        m.shots.clear();
        for (const auto& s : shots) addShot(m, s);
    }
    // The hero: the page's own background, then a screenshot, then the catalog's wide art.
    json_object* hero = get(data, "hero");
    std::vector<std::string> heroes;
    if (const std::string bg = str(hero, "backgroundImageUrl"); httpsUrl(bg)) heroes.push_back(bg);
    if (!m.shots.empty()) heroes.push_back(m.shots.front());
    for (const auto& h : m.heroUrls) heroes.push_back(h);
    m.heroUrls.clear();
    for (const auto& h : heroes) addHero(m, h);
    if (const std::string logo = str(get(hero, "logoImage"), "src"); httpsUrl(logo) && wideLogo(logo)) m.logoUrl = logo;
    if (const std::string recipes = str(get(hero, "video"), "recipes"); !recipes.empty() && m.trailer.empty()) readRecipes(recipes, page);
    // The text: the page's own, else what the catalog said.
    json_object* about = get(data, "about");
    if (const std::string s = EpicPlainText(str(about, "shortDescription")); !s.empty()) m.summary = s;
    if (const std::string d = EpicPlainText(str(about, "description")); !d.empty()) page.details.about = d;
    else if (page.details.about.empty()) page.details.about = m.summary;
    if (const std::string dev = str(about, "developerAttribution"); !dev.empty()) m.developer = page.details.developer = dev;
    if (const std::string pub = str(about, "publisherAttribution"); !pub.empty()) page.details.publisher = pub;
    if (page.details.releaseDate.empty()) page.details.releaseDate = EpicDate(str(get(data, "meta"), "releaseDate"));
    json_object_put(root);
}

std::string ParseEpicVideo(const std::string& json) {
    json_object* root = json_tokener_parse(json.c_str());
    std::string ref;
    if (json_object* list = arr(get(get(root, "data"), "Video"), "fetchVideoByLocale"))
        for (size_t i = 0; i < json_object_array_length(list); ++i) {
            json_object* r = json_object_array_get_idx(list, i);
            if (str(r, "recipe") == "video-hls" && hexId(str(r, "mediaRefId"))) { ref = str(r, "mediaRefId"); break; }
        }
    if (root) json_object_put(root);
    return ref;
}

bool ParseEpicMediaRef(const std::string& json, std::string& stream, std::string& thumb) {
    json_object* root = json_tokener_parse(json.c_str());
    std::string manifest, high;
    if (json_object* outs = arr(get(get(get(root, "data"), "Media"), "getMediaRef"), "outputs"))
        for (size_t i = 0; i < json_object_array_length(outs); ++i) {
            json_object* o = json_object_array_get_idx(outs, i);
            const std::string key = str(o, "key"), url = str(o, "url");
            if (!httpsUrl(url)) continue;
            if (key == "manifest" && url.find(".m3u8") != std::string::npos) manifest = url;
            else if (key == "high" && url.find(".m3u8") != std::string::npos) high = url;
            else if (key == "thumbnail") thumb = url;
        }
    if (root) json_object_put(root);
    stream = !manifest.empty() ? manifest : high;   // the master playlist picks the quality; else the 1080p one
    return !stream.empty();
}

// ---- Asking Epic, with a cache ----

EpicPages::EpicPages(std::string dir, Fetch fetch, std::function<long long()> now)
    : dir_(std::move(dir)), fetch_(std::move(fetch)), now_(std::move(now)) {
    mkdir(dir_.c_str(), 0755);
}

// Cache file per game: "<fetched at>\t<found 0/1>\t<format>", then "<field>\t<value>" lines
// (values with "\n" escaped): s shot, h hero, t trailer, T its picture, l logo, d summary,
// g genres, v developer, A about, P publisher, R release date, I image, S slug.
std::optional<EpicPage> EpicPages::Find(const std::string& title, const std::string& id) {
    const std::string key = TitleKey(title);
    if (key.empty()) return std::nullopt;
    char name[40];
    std::snprintf(name, sizeof name, "epic-%016llx.txt", (unsigned long long)std::hash<std::string>{}(key + "\t" + id));
    const std::string path = dir_ + "/" + name;
    {
        std::ifstream in(path);
        long long at = 0;
        int found = 0, format = 0;
        std::string head;
        if (std::getline(in, head)) {
            std::istringstream h(head);
            h >> at >> found >> format;
        }
        if (at != 0 && format == kCacheFormat && now_() - at < kWeek) {
            if (!found) return std::nullopt;
            EpicPage p;
            p.media.source = "Epic Games";
            std::string line;
            while (std::getline(in, line)) {
                if (line.size() < 2 || line[1] != '\t') continue;
                const std::string v = unescapeLine(line.substr(2));
                switch (line[0]) {
                    case 's': p.media.shots.push_back(v); break;
                    case 'h': p.media.heroUrls.push_back(v); break;
                    case 't': p.media.trailer = v; break;
                    case 'T': p.media.trailerThumb = v; break;
                    case 'l': p.media.logoUrl = v; break;
                    case 'd': p.media.summary = v; break;
                    case 'g': p.media.genres = p.details.genre = v; break;
                    case 'v': p.media.developer = p.details.developer = v; break;
                    case 'A': p.details.about = v; break;
                    case 'P': p.details.publisher = v; break;
                    case 'R': p.details.releaseDate = v; break;
                    case 'I': p.details.image = v; break;
                    case 'S': p.slug = v; break;
                }
            }
            return p;
        }
    }
    auto search = fetch_(kGraphql, EpicPageSearchBody(title));
    if (!search) return std::nullopt;
    EpicPage page;
    const bool found = ParseEpicCatalogEntry(*search, title, id, page);
    bool complete = true;   // a request that failed: the answer isn't kept, the next page asks again
    if (found) {
        if (!page.slug.empty()) {
            if (auto content = fetch_(kContent + page.slug, "")) ParseEpicProductPage(*content, page);
            else complete = false;
        }
        // The trailer, when the page only named it: video id -> HLS media ref -> stream.
        if (page.media.trailer.empty() && page.hlsRef.empty() && !page.videoId.empty()) {
            if (auto v = fetch_(kGraphql, EpicVideoBody(page.videoId))) page.hlsRef = ParseEpicVideo(*v);
            else complete = false;
        }
        if (page.media.trailer.empty() && !page.hlsRef.empty()) {
            if (auto r = fetch_(kGraphql, EpicMediaRefBody(page.hlsRef))) {
                std::string stream, thumb;
                if (ParseEpicMediaRef(*r, stream, thumb)) {
                    page.media.trailer = stream;
                    page.media.trailerThumb = thumb;
                }
            } else {
                complete = false;
            }
        }
    }
    if (!complete) return page;
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << now_() << '\t' << (found ? 1 : 0) << '\t' << kCacheFormat << '\n';
        auto put = [&](char k, const std::string& v) { if (!v.empty()) out << k << '\t' << escapeLine(v) << '\n'; };
        if (found) {
            for (const auto& s : page.media.shots) put('s', s);
            for (const auto& h : page.media.heroUrls) put('h', h);
            put('t', page.media.trailer);
            put('T', page.media.trailerThumb);
            put('l', page.media.logoUrl);
            put('d', page.media.summary);
            put('g', page.media.genres);
            put('v', page.media.developer);
            put('A', page.details.about);
            put('P', page.details.publisher);
            put('R', page.details.releaseDate);
            put('I', page.details.image);
            put('S', page.slug);
        }
    }
    std::rename(tmp.c_str(), path.c_str());
    if (!found) return std::nullopt;
    return page;
}

}  // namespace Stores
