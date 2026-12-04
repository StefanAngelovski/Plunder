#include "include/VimmScraper.h"

#include "include/VimmAccount.h"
#include "../engine/Blacklist.h"
#include "../engine/Html.h"
#include "../engine/Url.h"
#include "../../net/Http.h"

#include <json-c/json.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <thread>

const char* const VimmScraper::kId = "Vimm's Lair";

namespace {
const std::string kBase = "https://vimm.net";
const char* kUserAgent = "Mozilla/5.0 (X11; Linux x86_64)";

// Vimm's system ids and the names Plunder knows them by (ConsoleFolderMap).
// The site's own menu says just "Nintendo" for the NES, "Genesis", "Lynx"...
const std::map<std::string, std::string>& consoleNames() {
    static const std::map<std::string, std::string> names = {
        {"Atari2600", "Atari 2600"}, {"Atari5200", "Atari 5200"}, {"Atari7800", "Atari 7800"},
        {"NES", "Nintendo Entertainment System"}, {"SNES", "Super Nintendo"}, {"N64", "Nintendo 64"},
        {"GameCube", "GameCube"}, {"Wii", "Wii"}, {"WiiWare", "WiiWare"}, {"WiiU", "Wii U"},
        {"GB", "Game Boy"}, {"GBC", "Game Boy Color"}, {"GBA", "Game Boy Advance"}, {"VB", "Virtual Boy"},
        {"DS", "Nintendo DS"}, {"DSi", "Nintendo DSi"}, {"3DS", "Nintendo 3DS"}, {"N3DS", "New Nintendo 3DS"},
        {"SMS", "Sega Master System"}, {"Genesis", "Sega Genesis"}, {"SegaCD", "Sega CD"}, {"32X", "Sega 32X"},
        {"Saturn", "Sega Saturn"}, {"Dreamcast", "Sega Dreamcast"}, {"GG", "Sega Game Gear"},
        {"TG16", "TurboGrafx-16"}, {"TGCD", "TurboGrafx-CD"}, {"CDi", "Philips CD-i"}, {"3DO", "3DO"},
        {"Jaguar", "Atari Jaguar"}, {"JaguarCD", "Atari Jaguar CD"}, {"Lynx", "Atari Lynx"},
        {"PS1", "PlayStation"}, {"PS2", "PlayStation 2"}, {"PS3", "PlayStation 3"}, {"PSP", "PlayStation Portable"},
        {"Xbox", "Xbox"}, {"Xbox360", "Xbox 360"}, {"X360-D", "Xbox 360 (Digital)"},
    };
    return names;
}

// "/vault/5033" or "/vault/48160?v=9.0" -> "5033"; "" for other links.
std::string gameId(const std::string& href) {
    std::string path = href;
    if (path.compare(0, kBase.size(), kBase) == 0) path = path.substr(kBase.size());
    const std::string prefix = "/vault/";
    if (path.compare(0, prefix.size(), prefix) != 0) return "";
    size_t i = prefix.size(), start = i;
    while (i < path.size() && std::isdigit((unsigned char)path[i])) ++i;
    if (i == start || (i < path.size() && path[i] != '?' && path[i] != '/')) return "";
    return path.substr(start, i - start);
}

std::string boxArt(const std::string& id) { return "https://dl.vimm.net/image.php?type=box&id=" + id; }

// The <system> of https://vimm.net/vault/<system>.
std::string systemOf(const std::string& consoleUrl) {
    std::string path = consoleUrl.substr(0, consoleUrl.find('?'));
    while (!path.empty() && path.back() == '/') path.pop_back();
    return path.substr(path.find_last_of('/') + 1);
}

std::string listUrl(const std::string& system, const std::string& search, int page) {
    std::string url = kBase + "/vault/?p=list";
    if (!system.empty()) url += "&system=" + Url::EncodeQuery(system);
    url += "&q=" + Url::EncodeQuery(search);
    if (page > 1) url += "&page=" + std::to_string(page);
    return url;
}

bool g_patient = false;

// Vimm answers "429 Too Many Requests" (Retry-After: 60) to bursts: one request
// at a time with a pause in between. When it still says to slow down, the
// crawler (patient) waits the minute out; the app gives up so the screen isn't
// stuck, and the user can try again.
Http::Response politeFetch(Http::Request r) {
    static std::mutex mutex;
    static std::chrono::steady_clock::time_point last;
    const auto gap = std::chrono::milliseconds(g_patient ? 3200 : 1500);   // measured: ~40 requests per 2 minutes
    r.failOnHttpError = false;
    Http::Response res;
    const int attempts = g_patient ? 6 : 1;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (attempt > 0) {
            std::fprintf(stderr, "[Vimm] %s: too many requests, waiting a minute\n", r.url.c_str());
            std::this_thread::sleep_for(std::chrono::seconds(65));
        }
        std::lock_guard<std::mutex> lock(mutex);
        auto now = std::chrono::steady_clock::now();
        if (now < last + gap) std::this_thread::sleep_for(last + gap - now);
        res = Http::Fetch(r);
        last = std::chrono::steady_clock::now();
        if (res.status != 429) break;
    }
    if (res.status == 429) std::fprintf(stderr, "[Vimm] %s: too many requests\n", r.url.c_str());
    return res;
}

// A page's HTML; "" on failure (or an HTTP error). `status`: the HTTP status
// (404 = an empty letter page, "No matches found"; 0 = no answer).
std::string fetch(const std::string& url, long* status = nullptr) {
    Http::Request r;
    r.url = url;
    r.userAgent = kUserAgent;
    r.timeoutSeconds = 20;
    Http::Response res = politeFetch(r);
    if (status) *status = res.status;
    if (res.status == 404) return "";
    if (!res.ok || res.status >= 400) {
        std::fprintf(stderr, "[Vimm] %s: %s (HTTP %ld)\n", url.c_str(), res.error.c_str(), res.status);
        return "";
    }
    return res.body;
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

std::string jsonString(json_object* obj, const char* key) {
    json_object* v = nullptr;
    if (!obj || !json_object_object_get_ex(obj, key, &v) || !v) return "";
    return json_object_get_string(v);
}

// Sizes as the site shows them: "1.94 MB", "461 MB", "1.28 GB".
std::string humanSize(double kb) {
    const char* units[] = {"KB", "MB", "GB", "TB"};
    int unit = 0;
    while (kb >= 1024.0 && unit < 3) { kb /= 1024.0; ++unit; }
    char buf[32];
    std::snprintf(buf, sizeof(buf), kb < 10 ? "%.2f %s" : kb < 100 ? "%.1f %s" : "%.0f %s", kb, units[unit]);
    return buf;
}

// One downloadable file of a game (a version of one disc), from the page's allMedia list.
struct Media {
    std::string id, version;
    int disc = 1;
    double kb = 0;
};

std::vector<Media> parseMedia(const std::string& html) {
    std::vector<Media> out;
    size_t at = html.find("allMedia=");
    if (at == std::string::npos) at = html.find("allMedia =");
    if (at == std::string::npos) return out;
    size_t start = html.find('[', at);
    if (start == std::string::npos) return out;
    json_tokener* tok = json_tokener_new();
    json_object* list = json_tokener_parse_ex(tok, html.c_str() + start, (int)std::min<size_t>(html.size() - start, 1 << 20));
    json_tokener_free(tok);
    if (!list) return out;
    if (json_object_is_type(list, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(list); ++i) {
            json_object* m = json_object_array_get_idx(list, i);
            Media media;
            media.id = jsonString(m, "ID");
            media.version = jsonString(m, "Version");
            std::string order = jsonString(m, "SortOrder"), zipped = jsonString(m, "Zipped");
            media.disc = order.empty() ? 1 : std::atoi(order.c_str());
            media.kb = zipped.empty() ? 0 : std::atof(zipped.c_str());
            if (!media.id.empty()) out.push_back(media);
        }
    }
    json_object_put(list);
    return out;
}
}  // namespace

void VimmScraper::SetPatient(bool patient) { g_patient = patient; }

std::string VimmScraper::ConsoleName(const std::string& systemId) {
    auto it = consoleNames().find(systemId);
    return it == consoleNames().end() ? systemId : it->second;
}

std::vector<std::string> VimmScraper::SectionUrls(const std::string& consoleUrl) {
    std::string system = systemOf(consoleUrl);
    std::vector<std::string> urls{kBase + "/vault/?p=list&system=" + Url::EncodeQuery(system) + "&section=number"};
    for (char c = 'A'; c <= 'Z'; ++c) urls.push_back(kBase + "/vault/" + system + "/" + c);
    return urls;
}

// ---- Parsing --------------------------------------------------------------------------------

std::vector<ListItem> VimmScraper::parseConsoles(const std::string& html) const {
    // The "Consoles" and "Handhelds" tables: <tr><td><a href="/vault/GBA">Game Boy Advance</a></td><td class="yearColumn">…
    std::vector<ListItem> out;
    std::set<std::string> seen;
    Html page(html);
    for (Html::Node a : page.all("table.rounded td > a[href^='/vault/']")) {
        std::string system = systemOf(Html::attr(a, "href"));
        if (system.empty() || system == "vault" || system.find('?') != std::string::npos || !seen.insert(system).second) continue;
        ListItem console;
        console.label = ConsoleName(system);
        console.downloadUrl = kBase + "/vault/" + system;
        if (Blacklist::Contains(VimmScraper::kId, console.label, false)) continue;   // Trimui: consoles it can't play
        out.push_back(console);
    }
    return out;
}

std::pair<std::vector<ListItem>, int> VimmScraper::parseList(const std::string& html) const {
    // <tr><td>[GBA]</td>   (search results only: the system)
    //     <td><img class="media-icon"><a href="/vault/5033">Ace Combat Advance</a></td>
    //     <td><img class="flag" title="USA"><img class="flag" title="Europe"></td> <td>1.0</td> … <td><a href="/vault/?p=rating&id=5033">7.7</a></td></tr>
    std::vector<ListItem> games;
    std::set<std::string> seen;
    Html page(html);
    for (Html::Node row : page.all("table.hovertable tr")) {
        std::vector<Html::Node> cells = page.all("td", row);
        if (cells.size() < 2) continue;
        ListItem g;
        std::string id;
        for (Html::Node a : page.all("a[href]", row)) {
            id = gameId(Html::attr(a, "href"));
            if (!id.empty()) { g.label = Html::text(a); g.downloadUrl = Url::Absolute(Html::attr(a, "href"), kBase); break; }
        }
        if (id.empty() || g.label.empty() || !seen.insert(g.downloadUrl).second) continue;
        g.imagePath = boxArt(id);
        // Search results start with the system's id.
        if (!page.first("a", cells[0])) {
            std::string system = Html::text(cells[0]);
            if (!system.empty()) g.console = ConsoleName(system);
        }
        Html::Node rating = page.first("a[href*='p=rating']", row);
        if (rating) g.rating = Html::text(rating);
        games.push_back(g);
    }
    int maxPage = 0;
    for (Html::Node a : page.all("a[href*='page=']")) {
        std::string n = Url::QueryParam(Url::Absolute(Html::attr(a, "href"), kBase), "page");
        if (!n.empty() && n.size() < 6 && std::all_of(n.begin(), n.end(), ::isdigit)) maxPage = std::max(maxPage, std::stoi(n));
    }
    return {games, maxPage};
}

GameDetails VimmScraper::parseDetails(const std::string& html, bool& needsCheck) const {
    GameDetails d;
    Html page(html);
    needsCheck = page.first("form#turnstile-form") != nullptr;
    if (needsCheck) return d;

    // <title>The Vault: Ace Combat Advance (GBA)</title>
    std::string title = Html::text(page.first("title"));
    const std::string prefix = "The Vault: ";
    if (title.compare(0, prefix.size(), prefix) == 0) title = title.substr(prefix.size());
    if (!title.empty() && title.back() == ')') {
        size_t open = title.rfind(" (");
        if (open != std::string::npos) title = title.substr(0, open);
    }
    d.title = trim(title);
    std::string system = Html::attr(page.first("input[name='system']"), "value");
    d.consoleName = system.empty() ? Html::text(page.first("div.sectionTitle")) : ConsoleName(system);
    std::string cover = Html::attr(page.first("img[alt='Box']"), "src");
    if (!cover.empty()) d.iconUrl = Url::Absolute(cover, kBase);

    // Facts: rows of <td>Label</td><td></td><td>Value</td>.
    std::string players, rating;
    for (Html::Node row : page.all("main table.cellpadding1 tr")) {
        std::vector<Html::Node> cells = page.all("td", row);
        if (cells.size() < 3) continue;
        std::string label = Html::text(cells[0]);
        if (label == "Region") {
            std::string regions;
            for (Html::Node flag : page.all("img.flag", cells[2])) {
                std::string r = Html::attr(flag, "title");
                if (!r.empty()) regions += (regions.empty() ? "" : ", ") + r;
            }
            d.language = regions;
        } else if (label == "Players") {
            players = Html::text(cells[2]);
        } else if (label == "Year") {
            d.releaseDate = Html::text(cells[2]);
        } else if (label == "Publisher") {
            d.publisher = Html::text(cells[2]);
        } else if (label == "Overall") {
            rating = Html::text(cells[2]);
            rating = trim(rating.substr(0, rating.find_first_of("(\xC2")));   // "7.67 (6 votes) Rate it!" -> "7.67"
        }
    }

    // Download: the form's media id and token; further discs from allMedia.
    Html::Node form = page.first("form#dl-form");
    std::string mediaId = Html::attr(page.first("input[name='mediaId']", form), "value");
    std::string token = Html::attr(page.first("input[name='token']", form), "value");
    std::string action = Html::attr(form, "action");
    Html::Node uploadRow = page.first("tr#upload-row");
    bool unavailable = uploadRow && Html::attr(uploadRow, "style").find("display:none") == std::string::npos;
    int discs = 1;
    if (!form || mediaId.empty() || token.empty() || unavailable) {
        d.downloadNote = "Vimm's Lair has no download for this game.";
    } else {
        std::string server = Url::Absolute(action.empty() ? "//dl3.vimm.net/" : action, kBase);
        auto link = [&](const std::string& media) {
            return server + (server.find('?') == std::string::npos ? "?" : "&") + "mediaId=" + Url::EncodeQuery(media) +
                   "&token=" + Url::EncodeQuery(token);
        };
        d.downloadUrl = link(mediaId);
        std::vector<Media> media = parseMedia(html);
        auto chosen = std::find_if(media.begin(), media.end(), [&](const Media& m) { return m.id == mediaId; });
        double kb = chosen == media.end() ? 0 : chosen->kb;
        if (chosen != media.end()) {
            // The same version of every disc, in disc order.
            std::map<int, const Media*> byDisc;
            for (const Media& m : media)
                if (m.version == chosen->version && !byDisc.count(m.disc)) byDisc[m.disc] = &m;
            byDisc[chosen->disc] = &*chosen;
            if (byDisc.size() > 1) {
                kb = 0;
                for (const auto& entry : byDisc) {
                    kb += entry.second->kb;
                    if (entry.second->id != mediaId) d.moreDownloads.push_back({link(entry.second->id), ""});
                }
                discs = (int)byDisc.size();
            }
        }
        std::string shown = Html::text(page.first("#dl_size"));
        d.fileSize = discs > 1 || shown.empty() ? (kb > 0 ? humanSize(kb) : shown) : shown;
    }

    const UiUtils::Color grey(200, 200, 200);
    if (!d.consoleName.empty()) d.fields.push_back({"Console", d.consoleName, grey});
    if (!d.language.empty()) d.fields.push_back({"Region", d.language, grey});
    if (!d.fileSize.empty()) d.fields.push_back({"File Size", d.fileSize, grey});
    if (discs > 1) d.fields.push_back({"Discs", std::to_string(discs), grey});
    if (!d.releaseDate.empty()) d.fields.push_back({"Release", d.releaseDate, grey});
    if (!d.publisher.empty()) d.fields.push_back({"Publisher", d.publisher, grey});
    if (!players.empty()) d.fields.push_back({"Players", players, grey});
    if (!rating.empty()) d.fields.push_back({"Rating", rating + " / 10", grey});
    return d;
}

// ---- Fetching ---------------------------------------------------------------------------------

std::vector<ListItem> VimmScraper::fetchConsoles() {
    std::string html = fetch(kBase + "/vault");
    return html.empty() ? std::vector<ListItem>{} : parseConsoles(html);
}

std::vector<ListItem> VimmScraper::fetchAllGames(const std::string& consoleUrl) {
    // The catalog crawler: all 27 pages (#, A-Z), one after another.
    std::vector<ListItem> games;
    std::set<std::string> seen;
    for (const std::string& url : SectionUrls(consoleUrl)) {
        std::string html = fetch(url);
        if (html.empty()) continue;
        for (auto& g : parseList(html).first)
            if (seen.insert(g.downloadUrl).second) games.push_back(std::move(g));
    }
    return games;
}

std::pair<std::vector<ListItem>, PaginationInfo> VimmScraper::fetchGames(const std::string& url, int page) {
    PaginationInfo pagination;
    pagination.baseUrl = url;
    pagination.currentPage = page;
    pagination.totalPages = 1;
    if (url.find("p=list") != std::string::npos) {
        // A search page: …&page=N.
        std::string pageUrl = url;
        size_t at = pageUrl.find("&page=");
        if (at != std::string::npos) pageUrl.erase(at, pageUrl.find('&', at + 1) == std::string::npos ? std::string::npos : pageUrl.find('&', at + 1) - at);
        if (page > 1) pageUrl += "&page=" + std::to_string(page);
        std::string html = fetch(pageUrl);
        if (html.empty()) return {{}, pagination};
        auto parsed = parseList(html);
        pagination.totalPages = std::max(page, parsed.second);
        return {parsed.first, pagination};
    }
    // A console: page N is the site's N-th letter page (#, A, B, ...). Letters
    // with no games are skipped, and the page number returned is the letter
    // actually shown, so the next page asked for is the letter after it.
    std::vector<std::string> sections = SectionUrls(url);
    pagination.totalPages = (int)sections.size();
    for (int p = std::max(1, page); p <= (int)sections.size(); ++p) {
        pagination.currentPage = p;
        long status = 0;
        std::string html = fetch(sections[p - 1], &status);
        if (status == 404) continue;   // a letter with no games
        if (html.empty()) break;       // network trouble or too many requests: stop here
        auto games = parseList(html).first;
        if (!games.empty()) return {games, pagination};
    }
    return {{}, pagination};
}

std::pair<std::vector<ListItem>, PaginationInfo> VimmScraper::filterGames(const std::string& consoleUrl, const std::string& search,
                                                                          const std::vector<int>& choices, int page) {
    (void)choices;
    if (trim(search).empty()) return fetchGames(consoleUrl, page);
    return fetchGames(listUrl(systemOf(consoleUrl), trim(search), 1), page);
}

std::vector<ListItem> VimmScraper::search(const std::string& query) {
    std::string html = fetch(listUrl("", trim(query), 1));
    return html.empty() ? std::vector<ListItem>{} : parseList(html).first;
}

GameDetails VimmScraper::fetchGameDetails(const std::string& gameUrl) {
    Http::Request r;
    r.url = gameUrl;
    r.userAgent = kUserAgent;
    r.timeoutSeconds = 20;
    r.failOnHttpError = false;   // the human check comes as a 404 page
    r.cookieFile = VimmAccount::CookieFileFor(gameUrl);
    Http::Response res = politeFetch(r);
    if (!res.ok || res.body.empty()) {
        std::fprintf(stderr, "[Vimm] %s: %s\n", gameUrl.c_str(), res.error.c_str());
        return {};
    }
    bool needsCheck = false;
    GameDetails d = parseDetails(res.body, needsCheck);
    if (needsCheck) {
        d.verifyUrl = gameUrl;
        d.downloadNote = VimmAccount::HasSession()
            ? "Vimm's Lair wants the human check again (the saved session ran out)."
            : "Vimm's Lair needs a quick human check before it shows downloads.";
        return d;
    }
    // File names come with the download (Content-Disposition): ask for them now.
    auto name = [&](const std::string& url) {
        Http::Request head;
        head.url = url;
        head.userAgent = kUserAgent;
        head.referer = kBase + "/";
        head.timeoutSeconds = 20;
        return Http::Head(head).fileName;
    };
    if (!d.downloadUrl.empty()) d.downloadFileName = name(d.downloadUrl);
    for (auto& more : d.moreDownloads) more.fileName = name(more.url);
    return d;
}
