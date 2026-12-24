#include "include/FitGirlScraper.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "../../net/Http.h"
#include "../engine/Html.h"
#include "../engine/Url.h"

const char* const FitGirlScraper::kId = "FitGirl";

namespace {
const std::string kBase = "https://fitgirl-repacks.site/";
const std::string kConsole = "Windows";

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

bool startsWithNoCase(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && lower(s.substr(0, prefix.size())) == lower(prefix);
}

// Posts that announce things instead of being a repack.
bool isAnnouncement(const std::string& title) {
    return startsWithNoCase(title, "Updates Digest") || startsWithNoCase(title, "Upcoming Repacks") ||
           startsWithNoCase(title, "Updates List");
}

std::string fetch(const std::string& url) {
    Http::Request r;
    r.url = url;
    r.timeoutSeconds = 20;
    Http::Response res = Http::Fetch(r);
    if (!res.ok || res.status >= 400) {
        std::fprintf(stderr, "[FitGirl] %s: %s (HTTP %ld)\n", url.c_str(), res.error.c_str(), res.status);
        return "";
    }
    return res.body;
}

std::string withoutSlash(std::string url) {
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url;
}

// The post (<article>) whose title links to `url`; when the page holds a single post, that one.
Html::Node findArticle(const Html& page, const std::string& url) {
    auto articles = page.all("article");
    for (Html::Node a : articles)
        if (withoutSlash(Html::attr(page.first("h1.entry-title a", a), "href")) == withoutSlash(url)) return a;
    return articles.size() == 1 ? articles[0] : nullptr;
}

// "Genres/Tags: A, B Companies: C Languages: D Original Size: E Repack Size: F [..]" -> value of a label.
struct Labels {
    std::string text;
    std::string get(const std::vector<std::string>& names) const {
        static const char* all[] = {"Genres/Tags:", "Companies:", "Company:", "Languages:", "Original Size:", "Repack Size:"};
        size_t at = std::string::npos, len = 0;
        for (const auto& n : names) {
            size_t p = text.find(n);
            if (p != std::string::npos) { at = p; len = n.size(); break; }
        }
        if (at == std::string::npos) return "";
        size_t start = at + len, end = text.size();
        for (const char* other : all) {
            size_t p = text.find(other, start);
            if (p != std::string::npos) end = std::min(end, p);
        }
        return trim(text.substr(start, end - start));
    }
};

struct Amount {
    double value = 0;
    std::string unit;
    bool ok = false;
};

// "1.3", "1.8 GB", "from 23.6 GB" -> number and unit ("" if none given).
Amount parseAmount(const std::string& s) {
    Amount a;
    size_t i = 0;
    while (i < s.size() && !std::isdigit((unsigned char)s[i])) ++i;
    if (i == s.size()) return a;
    char* end = nullptr;
    a.value = std::strtod(s.c_str() + i, &end);
    a.ok = true;
    size_t j = end - s.c_str();
    while (j < s.size() && s[j] == ' ') ++j;
    size_t k = j;
    while (k < s.size() && std::isalpha((unsigned char)s[k])) ++k;
    a.unit = s.substr(j, k - j);
    return a;
}

double toMb(const Amount& a) {
    std::string u = lower(a.unit);
    if (u == "gb") return a.value * 1024;
    if (u == "kb") return a.value / 1024;
    return a.value;
}

std::string numberText(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

// "1.3/1.8 GB" -> size "1.3 GB", extras "+0.5 GB" (the optional files); "from 23.6 GB" -> "23.6 GB".
void parseRepackSize(std::string text, std::string& size, std::string& extras) {
    size.clear();
    extras.clear();
    text = trim(text.substr(0, text.find('[')));
    std::vector<Amount> parts;
    size_t from = 0;
    while (true) {
        size_t slash = text.find('/', from);
        Amount a = parseAmount(text.substr(from, slash == std::string::npos ? std::string::npos : slash - from));
        if (a.ok) parts.push_back(a);
        if (slash == std::string::npos) break;
        from = slash + 1;
    }
    if (parts.empty()) return;
    // "1.3/1.8 GB": the unit is given once, at the end
    for (size_t i = parts.size(); i-- > 0;)
        if (parts[i].unit.empty() && i + 1 < parts.size()) parts[i].unit = parts[i + 1].unit;
    size = numberText(parts[0].value) + (parts[0].unit.empty() ? "" : " " + parts[0].unit);
    if (parts.size() > 1) {
        double diff = toMb(parts.back()) - toMb(parts[0]);
        if (diff > 0.05 * (lower(parts.back().unit) == "gb" ? 1024 : 1)) {
            double shown = lower(parts.back().unit) == "gb" ? diff / 1024 : diff;
            extras = "+" + numberText(shown) + (parts.back().unit.empty() ? "" : " " + parts.back().unit);
        }
    }
}

// Only FuckingFast's own host: "https://fuckingfast.co/<id>" (what FuckingFast::IsPageUrl accepts).
bool isFuckingFast(const std::string& href) {
    static const std::string prefix = "https://fuckingfast.co/";
    return href.size() > prefix.size() && href.compare(0, prefix.size(), prefix) == 0;
}

// "Title, v2.4.6 + 9 DLCs/Bonuses" -> "Title": the version and DLC suffix stay in the post's fields.
std::string cleanTitle(const std::string& title) {
    size_t cut = title.size();
    auto cutAt = [&](const std::string& sep, bool needsVersion) {
        for (size_t at = title.find(sep); at != std::string::npos; at = title.find(sep, at + 1)) {
            size_t after = at + sep.size();
            if (needsVersion && !(after + 1 < title.size() && (title[after] == 'v' || title[after] == 'V') &&
                                  std::isdigit((unsigned char)title[after + 1])))
                continue;
            cut = std::min(cut, at);
            return;
        }
    };
    for (const char* dash : {",", " \xE2\x80\x93", " -", " \xE2\x80\x94"}) {
        cutAt(std::string(dash) + " ", true);
        cutAt(std::string(dash) + " Build", false);
    }
    cutAt(" + ", false);
    std::string out = trim(title.substr(0, cut));
    return out.empty() ? trim(title) : out;
}

std::string fragmentOf(const std::string& href) {
    size_t hash = href.find('#');
    return hash == std::string::npos ? "" : Url::Decode(href.substr(hash + 1));
}
}  // namespace

std::vector<ListItem> FitGirlScraper::fetchConsoles() {
    ListItem windows;
    windows.label = kConsole;
    windows.downloadUrl = kBase;
    return {windows};
}

std::pair<std::vector<ListItem>, PaginationInfo> FitGirlScraper::fetchGames(const std::string& consoleUrl, int page) {
    PaginationInfo pagination;
    pagination.baseUrl = consoleUrl;
    pagination.currentPage = page;
    std::string url = kBase;
    if (page > 1) url += "page/" + std::to_string(page) + "/";
    std::string html = fetch(url);
    if (html.empty()) return {{}, pagination};
    pagination.totalPages = std::max(page, parsePageCount(html));
    return {parseList(html), pagination};
}

std::string FitGirlScraper::SearchUrl(const std::string& query, int page) {
    std::string url = kBase;
    if (page > 1) url += "page/" + std::to_string(page) + "/";
    return url + "?s=" + Url::EncodeQuery(query);
}

void FitGirlScraper::fillCovers(std::vector<ListItem>& items, const std::function<std::string(const std::string&)>& fetchPage) const {
    std::vector<size_t> missing;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].imagePath.empty() && !items[i].downloadUrl.empty()) missing.push_back(i);
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t k; (k = next++) < missing.size();) {
            ListItem& item = items[missing[k]];
            const std::string html = fetchPage(item.downloadUrl);
            if (!html.empty()) item.imagePath = parseGame(html, item.downloadUrl).iconUrl;
        }
    };
    std::vector<std::thread> threads;
    for (size_t n = std::min<size_t>(4, missing.size()); n > 0; --n) threads.emplace_back(work);
    for (auto& th : threads) th.join();
}

std::vector<ListItem> FitGirlScraper::search(const std::string& query) {
    std::string html = fetch(SearchUrl(query, 1));
    if (html.empty()) return {};
    std::vector<ListItem> items = parseList(html);
    fillCovers(items, fetch);
    return items;
}

std::pair<std::vector<ListItem>, PaginationInfo> FitGirlScraper::filterGames(const std::string& consoleUrl, const std::string& search,
                                                                             const std::vector<int>& choices, int page) {
    (void)choices;   // no filter fields
    if (search.find_first_not_of(' ') == std::string::npos) return fetchGames(consoleUrl, page);
    PaginationInfo pagination;
    pagination.baseUrl = consoleUrl;
    pagination.currentPage = page;
    std::string html = fetch(SearchUrl(search, page));
    if (html.empty()) return {{}, pagination};
    pagination.totalPages = std::max(page, parsePageCount(html));
    std::vector<ListItem> items = parseList(html);
    fillCovers(items, fetch);
    return {items, pagination};
}

GameDetails FitGirlScraper::fetchGameDetails(const std::string& gameUrl) {
    std::string html = fetch(gameUrl);
    if (html.empty()) return {};
    return parseGame(html, gameUrl);
}

int FitGirlScraper::parsePageCount(const std::string& html) const {
    Html page(html);
    int pages = 1;
    for (Html::Node n : page.all(".pagination a.page-numbers")) {
        std::string t = Html::text(n);
        if (!t.empty() && std::isdigit((unsigned char)t[0])) pages = std::max(pages, std::atoi(t.c_str()));
    }
    return pages;
}

std::vector<ListItem> FitGirlScraper::parseList(const std::string& html) const {
    std::vector<ListItem> out;
    Html page(html);
    for (Html::Node article : page.all("article")) {
        Html::Node link = page.first("h1.entry-title a", article);
        std::string title = Html::text(link), url = Html::attr(link, "href");
        if (!link || title.empty() || url.empty() || isAnnouncement(title)) continue;
        Html::Node content = page.first(".entry-content", article);
        // Full posts show the repack size; anything else is a notice. Search shows excerpts only.
        if (content && Html::text(content).find("Repack Size:") == std::string::npos) continue;
        ListItem item;
        item.label = cleanTitle(title);
        item.downloadUrl = url;
        item.console = kConsole;
        if (content) item.imagePath = Url::FromAttribute(Html::attr(page.first("img", content), "src"), false);
        out.push_back(item);
    }
    return out;
}

GameDetails FitGirlScraper::parseGame(const std::string& html, const std::string& url) const {
    GameDetails d;
    Html page(html);
    Html::Node article = findArticle(page, url);
    if (!article) return d;
    Html::Node content = page.first(".entry-content", article);
    d.consoleName = kConsole;
    if (content) d.iconUrl = Url::FromAttribute(Html::attr(page.first("img", content), "src"), false);

    // <h3><span>#5308</span> <strong>Title <span>version</span></strong></h3>
    std::string version;
    if (Html::Node strong = page.first("h3 strong", content)) {
        d.title = Html::text(strong);
        if (Html::Node span = page.first("span", strong)) {
            version = Html::text(span);
            size_t at = d.title.rfind(version);
            if (!version.empty() && at != std::string::npos) d.title = d.title.substr(0, at);
        }
        d.title = trim(d.title);
    }
    if (d.title.empty()) d.title = Html::text(page.first("h1.entry-title a", article));

    Labels labels;
    for (Html::Node p : page.all("p", content)) {
        std::string text = Html::text(p);
        if (text.find("Repack Size:") != std::string::npos) { labels.text = text; break; }
    }
    const UiUtils::Color grey(200, 200, 200);
    auto field = [&](const char* label, const std::string& value) {
        if (!value.empty()) d.fields.push_back({label, value, grey});
    };
    std::string repack = labels.get({"Repack Size:"});
    repack = trim(repack.substr(0, repack.find('[')));
    field("Version", version);
    field("Genres", labels.get({"Genres/Tags:"}));
    field("Companies", labels.get({"Companies:", "Company:"}));
    field("Languages", labels.get({"Languages:"}));
    field("Original size", labels.get({"Original Size:"}));
    field("Repack size", repack);
    d.genre = labels.get({"Genres/Tags:"});
    d.publisher = labels.get({"Companies:", "Company:"});
    d.language = labels.get({"Languages:"});
    std::string extras;
    parseRepackSize(repack, d.fileSize, extras);

    // The FuckingFast mirror: direct links, one per file of the archive set.
    for (Html::Node li : page.all("li", content)) {
        if (!startsWithNoCase(Html::text(li), "Filehoster: FuckingFast")) continue;
        for (Html::Node a : page.all("a", li)) {
            std::string href = Url::FromAttribute(Html::attr(a, "href"), false);
            std::string name = fragmentOf(href);
            if (!isFuckingFast(href) || startsWithNoCase(name, "fg-optional-")) continue;
            if (d.downloadUrl.empty()) {
                d.downloadUrl = href;
                d.downloadFileName = name;
            } else {
                d.moreDownloads.push_back({href, name});
            }
        }
        break;
    }
    // The torrent: the post's first magnet with an address (1337x's, else RuTor's), without the
    // optional files the direct download leaves out too.
    for (Html::Node a : page.all("a", content)) {
        const std::string href = Html::attr(a, "href");
        if (href.rfind("magnet:?xt=urn:btih:", 0) != 0) continue;
        d.torrentUrl = href;
        d.torrentSkip = {"fg-optional-"};
        break;
    }
    if (d.downloadUrl.empty()) {
        d.downloadNote = "No direct download (torrent only)";
    } else {
        d.unpackTogether = true;
        d.hostCheckUrl = d.downloadUrl;
        if (!extras.empty()) d.downloadNote = "Extras not included (" + extras + ")";
    }
    return d;
}
