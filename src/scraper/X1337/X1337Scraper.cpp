#include "include/X1337Scraper.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <thread>

#include "../../net/Http.h"
#include "../engine/Html.h"
#include "../engine/Url.h"
#include "../../art/ArtMatch.h"

const char* const X1337Scraper::kId = "1337x";

namespace {
const std::string kBase = "https://1337x.to";

// The Games section's systems, in the order the console list shows them ("Other", 17, left out).
struct System { int sub; const char* label; };
const System kSystems[] = {
    {10, "Windows"}, {82, "Switch"}, {72, "3DS"}, {45, "Nintendo DS"}, {44, "Wii"}, {46, "GameCube"},
    {15, "PlayStation"}, {11, "PlayStation 2"}, {43, "PlayStation 3"}, {77, "PS4"}, {12, "PSP"},
    {13, "Xbox"}, {14, "Xbox 360"}, {16, "Dreamcast"},
};
// The torrent page's "Type" -> its system id.
const std::pair<const char*, int> kTypes[] = {
    {"PC Game", 10}, {"Switch", 82}, {"3DS", 72}, {"DS", 45}, {"Wii", 44}, {"GameCube", 46}, {"PS1", 15},
    {"PS2", 11}, {"PS3", 43}, {"PS4", 77}, {"PSP", 12}, {"Xbox", 13}, {"Xbox360", 14}, {"Dreamcast", 16},
};

std::mutex g_fetcherMutex;
X1337Scraper::Fetcher g_fetcher;
X1337Scraper::CoverFinder g_coverFinder;

std::string plainFetch(const std::string& url) {
    Http::Request r;
    r.url = url;
    r.timeoutSeconds = 20;
    Http::Response res = Http::Fetch(r);
    if (!res.ok || res.status >= 400) {
        std::fprintf(stderr, "[1337x] %s: %s (HTTP %ld)\n", url.c_str(), res.error.c_str(), res.status);
        return "";
    }
    return res.body;
}

std::string fetch(const std::string& url) {
    X1337Scraper::Fetcher f;
    {
        std::lock_guard<std::mutex> l(g_fetcherMutex);
        f = g_fetcher;
    }
    std::string html = f ? f(url) : plainFetch(url);
    if (X1337Scraper::IsChallenge(html)) return "";
    return html;
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

// "/sub/82/0/" -> 82; -1 if not such a link.
int subOf(const std::string& href) {
    const size_t at = href.find("/sub/");
    if (at == std::string::npos) return -1;
    const char* p = href.c_str() + at + 5;
    if (!std::isdigit((unsigned char)*p)) return -1;
    return std::atoi(p);
}

// "https://1337x.to/sub/82/1/" -> 82 (the console's own url).
int consoleSub(const std::string& consoleUrl) { return subOf(consoleUrl); }

std::string subUrl(int sub, int page) { return kBase + "/sub/" + std::to_string(sub) + "/" + std::to_string(std::max(1, page)) + "/"; }

// The size cell: "1.4 GB" then a hidden <span class="seeds"> with the seeders: the first text only.
std::string sizeText(const std::string& cellText, const std::string& seeds) {
    std::string s = trim(cellText);
    if (!seeds.empty() && s.size() > seeds.size() && s.compare(s.size() - seeds.size(), seeds.size(), seeds) == 0)
        s = trim(s.substr(0, s.size() - seeds.size()));
    return s;
}

bool isGif(const std::string& url) {
    std::string u = url.substr(0, url.find('?'));
    return u.size() >= 4 && (u.compare(u.size() - 4, 4, ".gif") == 0 || u.compare(u.size() - 4, 4, ".GIF") == 0);
}

// "Name-GROUP" (no spaces): the group, a scene tag of letters and digits; "" if none.
std::string sceneGroup(const std::string& name, std::string& rest) {
    const size_t dash = name.rfind('-');
    rest = name;
    if (dash == std::string::npos || dash == 0 || dash + 1 >= name.size()) return "";
    const std::string group = name.substr(dash + 1);
    for (char c : group)
        if (!std::isalnum((unsigned char)c)) return "";
    rest = name.substr(0, dash);
    return group;
}
}  // namespace

void X1337Scraper::SetFetcher(Fetcher fetcher) {
    std::lock_guard<std::mutex> l(g_fetcherMutex);
    g_fetcher = std::move(fetcher);
}

std::string X1337Scraper::ConsoleOfSub(int sub) {
    for (const System& s : kSystems)
        if (s.sub == sub) return s.label;
    return "";
}

std::string X1337Scraper::SearchUrl(const std::string& query, int page) {
    return kBase + "/category-search/" + Url::EncodeQuery(trim(query)) + "/Games/" + std::to_string(std::max(1, page)) + "/";
}

bool X1337Scraper::IsChallenge(const std::string& html) {
    return html.substr(0, 4096).find("<title>Just a moment") != std::string::npos;
}

std::string X1337Scraper::CardLabel(const std::string& torrentName) {
    std::string name = trim(torrentName);
    // The repacker from a "[X Repack]" tag.
    std::string group;
    const size_t repack = name.find(" Repack]");
    if (repack != std::string::npos) {
        const size_t open = name.rfind('[', repack);
        if (open != std::string::npos) group = trim(name.substr(open + 1, repack - open - 1));
    }
    // Everything from the first bracket (versions, languages, tags) goes, when a title is left.
    size_t cut = std::string::npos;
    for (const char* b : {" [", " ("}) {
        const size_t at = name.find(b);
        if (at != std::string::npos && at > 0) cut = std::min(cut, at);
    }
    if (cut != std::string::npos) name = trim(name.substr(0, cut));
    // A scene name ("The.Name-GROUP"): dots and underscores are spaces, the group is named.
    if (name.find(' ') == std::string::npos && (name.find('.') != std::string::npos || name.find('_') != std::string::npos)) {
        std::string rest;
        const std::string scene = sceneGroup(name, rest);
        if (!scene.empty() && group.empty()) group = scene;
        name = rest;
        // Version, update, build and repack tags end the title (".v1.6", ".Update.v1.0.1", ".Build.2025", ".REPACK").
        size_t end = name.size();
        for (size_t i = 0; i < name.size(); ++i) {
            if (name[i] != '.' && name[i] != '_') continue;
            const std::string after = name.substr(i + 1);
            const bool version = after.size() > 1 && (after[0] == 'v' || after[0] == 'V') && std::isdigit((unsigned char)after[1]);
            bool tag = false;
            for (const char* t : {"Update", "UPDATE", "Build", "BUILD", "REPACK", "Repack", "MULTi", "MULTI"})
                if (after.compare(0, std::strlen(t), t) == 0 &&
                    (after.size() == std::strlen(t) || after[std::strlen(t)] == '.' || after[std::strlen(t)] == '_'))
                    tag = true;
            if (version || tag) { end = i; break; }
        }
        if (end > 0) name = name.substr(0, end);
        std::replace(name.begin(), name.end(), '.', ' ');
        std::replace(name.begin(), name.end(), '_', ' ');
        name = trim(name);
    }
    return group.empty() ? name : name + " (" + group + ")";
}

std::vector<ListItem> X1337Scraper::fetchConsoles() {
    std::vector<ListItem> out;
    for (const System& s : kSystems) {
        ListItem it;
        it.label = s.label;
        it.downloadUrl = subUrl(s.sub, 1);
        out.push_back(std::move(it));
    }
    return out;
}

std::vector<X1337Scraper::Row> X1337Scraper::parseRows(const std::string& html, int onlySub) const {
    std::vector<Row> out;
    if (html.empty() || IsChallenge(html)) return out;
    Html page(html);
    if (!page.ok()) return out;
    for (Html::Node row : page.all("table.table-list tbody tr")) {
        const int sub = subOf(Html::attr(page.first("td.name a.icon", row), "href"));
        const std::string console = ConsoleOfSub(sub);
        if (console.empty() || (onlySub >= 0 && sub != onlySub)) continue;
        Html::Node link = nullptr;
        for (Html::Node a : page.all("td.name a", row))
            if (Html::attr(a, "href").find("/torrent/") != std::string::npos) { link = a; break; }
        if (!link) continue;
        const std::string name = Html::text(link);
        if (name.empty()) continue;
        Row r;
        r.name = name;
        r.item.label = CardLabel(name);
        r.item.downloadUrl = Url::Absolute(Html::attr(link, "href"), kBase);
        r.item.console = console;
        r.item.consoleName = console;
        Html::Node size = page.first("td.size", row);
        r.item.size = sizeText(Html::text(size), Html::text(page.first("span.seeds", size)));
        r.seeders = std::atoi(Html::text(page.first("td.seeds", row)).c_str());
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<ListItem> X1337Scraper::parseList(const std::string& html, int onlySub) const {
    std::vector<ListItem> out;
    for (Row& r : parseRows(html, onlySub)) out.push_back(std::move(r.item));
    return out;
}

int X1337Scraper::parsePageCount(const std::string& html) const {
    Html page(html);
    int most = 1;
    if (!page.ok()) return most;
    for (Html::Node a : page.all(".pagination li a")) {
        std::string href = Html::attr(a, "href");
        while (!href.empty() && href.back() == '/') href.pop_back();
        const size_t slash = href.rfind('/');
        if (slash == std::string::npos) continue;
        const std::string last = href.substr(slash + 1);
        if (!last.empty() && std::all_of(last.begin(), last.end(), [](unsigned char c) { return std::isdigit(c); }))
            most = std::max(most, std::atoi(last.c_str()));
    }
    return most;
}

GameDetails X1337Scraper::parseGame(const std::string& html, const std::string& url) const {
    (void)url;
    GameDetails d;
    if (html.empty() || IsChallenge(html)) return d;
    Html page(html);
    if (!page.ok()) return d;
    // The page title has the whole name ("Download <name> Torrent | 1337x"); the heading is cut.
    std::string title = Html::text(page.first("title"));
    const std::string pre = "Download ", post = " Torrent | 1337x";
    if (title.compare(0, pre.size(), pre) == 0) title = title.substr(pre.size());
    if (title.size() > post.size() && title.compare(title.size() - post.size(), post.size(), post) == 0)
        title = title.substr(0, title.size() - post.size());
    if (title.empty()) title = Html::text(page.first("h1"));
    d.title = trim(title);
    // The magnet: its link's classes change on every page, its address doesn't.
    for (Html::Node a : page.all("a")) {
        const std::string href = Html::attr(a, "href");
        if (href.rfind("magnet:?xt=urn:btih:", 0) == 0) { d.torrentUrl = href; break; }
    }
    if (d.torrentUrl.empty()) d.downloadNote = "No magnet link on this torrent's page.";
    // The facts: <ul class="list"><li><strong>Label</strong> <span>value</span></li>.
    // The details card shows them in this order (a torrent's health first).
    std::string type, uploader, uploaded, seeders, leechers;
    for (Html::Node li : page.all("ul.list li")) {
        const std::string label = Html::text(page.first("strong", li)), value = Html::text(page.first("span", li));
        if (label.empty() || value.empty()) continue;
        if (label == "Type") type = value;
        else if (label == "Total size") d.fileSize = value;
        else if (label == "Uploaded By") uploader = value;
        else if (label == "Language") d.language = value;   // the page's Region
        else if (label == "Downloads") d.downloads = value;
        else if (label == "Date uploaded") uploaded = value;   // the torrent's, not the game's release
        else if (label == "Seeders") seeders = value;
        else if (label == "Leechers") leechers = value;
    }
    for (const auto& f : {std::make_pair("Seeders", seeders), std::make_pair("Leechers", leechers),
                          std::make_pair("Uploader", uploader), std::make_pair("Uploaded", uploaded)})
        if (!f.second.empty()) d.fields.push_back({f.first, f.second, {}});
    d.showFields = true;
    for (const auto& t : kTypes)
        if (type == t.first) d.consoleName = ConsoleOfSub(t.second);
    // The cover: the description's first picture that isn't a banner (FitGirl's own, or a gif).
    for (Html::Node img : page.all("#description img")) {
        std::string src = Html::attr(img, "data-original");
        if (src.empty()) src = Html::attr(img, "src");
        if (src.rfind("http", 0) != 0 || isGif(src) || src.find("fitgirl-repacks.site/") != std::string::npos) continue;
        d.iconUrl = src;
        break;
    }
    // About: the description's text, then the files.
    std::string about = Html::text(page.first("#description"));
    if (about.size() > 2000) about = about.substr(0, 2000) + "\xE2\x80\xA6";
    std::string files;
    int shown = 0;
    auto fileItems = page.all("#files li");
    for (Html::Node li : fileItems) {
        if (shown++ == 20) { files += "\n\xE2\x80\xA6 and " + std::to_string(fileItems.size() - 20) + " more"; break; }
        files += "\n" + Html::text(li);
    }
    if (!files.empty()) about += (about.empty() ? "Files:" : "\n\nFiles:") + files;
    d.about = trim(about);
    // FitGirl's optional extras stay out, as her own site's downloads leave them out.
    if (d.title.find("[FitGirl Repack]") != std::string::npos) d.torrentSkip = {"fg-optional-"};
    return d;
}

std::pair<std::vector<ListItem>, PaginationInfo> X1337Scraper::fetchGames(const std::string& consoleUrl, int page) {
    PaginationInfo pagination;
    pagination.baseUrl = consoleUrl;
    pagination.currentPage = page;
    const int sub = consoleSub(consoleUrl);
    if (sub < 0) return {{}, pagination};
    const std::string html = fetch(subUrl(sub, page));
    if (html.empty()) return {{}, pagination};
    pagination.totalPages = std::max(page, parsePageCount(html));
    std::vector<ListItem> items = mergeUploads(parseRows(html, sub), consoleUrl, page);
    fillCovers(items);
    return {items, pagination};
}

std::pair<std::vector<ListItem>, PaginationInfo> X1337Scraper::filterGames(const std::string& consoleUrl, const std::string& search,
                                                                           const std::vector<int>& choices, int page) {
    (void)choices;
    if (trim(search).empty()) return fetchGames(consoleUrl, page);
    PaginationInfo pagination;
    pagination.baseUrl = consoleUrl;
    pagination.currentPage = page;
    const std::string html = fetch(SearchUrl(search, page));
    if (html.empty()) return {{}, pagination};
    pagination.totalPages = std::max(page, parsePageCount(html));
    std::vector<ListItem> items = mergeUploads(parseRows(html, consoleSub(consoleUrl)), consoleUrl + "\n" + trim(search), page);
    fillCovers(items);
    return {items, pagination};
}

std::vector<ListItem> X1337Scraper::search(const std::string& query) {
    if (trim(query).empty()) return {};
    std::vector<ListItem> items = mergeUploads(parseRows(fetch(SearchUrl(query, 1))), "search\n" + trim(query), 1);
    fillCovers(items);
    return items;
}

GameDetails X1337Scraper::fetchGameDetails(const std::string& gameUrl) {
    GameDetails d = parseGame(fetch(gameUrl), gameUrl);
    if (d.title.empty() && d.torrentUrl.empty())
        d.downloadNote = "1337x didn't answer. Its check may need passing again: go back and open the list once more.";
    return d;
}

void X1337Scraper::SetCoverFinder(CoverFinder finder) {
    std::lock_guard<std::mutex> l(g_fetcherMutex);
    g_coverFinder = std::move(finder);
}

// Each card without a cover asks the finder, four at a time (a lookup may go to the network).
void X1337Scraper::fillCovers(std::vector<ListItem>& items) const {
    CoverFinder finder;
    {
        std::lock_guard<std::mutex> l(g_fetcherMutex);
        finder = g_coverFinder;
    }
    if (!finder) return;
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t i = next++; i < items.size(); i = next++)
            if (items[i].imagePath.empty()) {
                std::string title = items[i].label;   // without the " (Group)" the card names
                if (!title.empty() && title.back() == ')') {
                    const size_t open = title.rfind(" (");
                    if (open != std::string::npos && open > 0) title = title.substr(0, open);
                }
                items[i].imagePath = finder(items[i].console, title);
            }
    };
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) threads.emplace_back(work);
    for (auto& t : threads) t.join();
}

// ---- One card per game ------------------------------------------------------------------------

namespace {
// "Grand Theft Auto V (DODI)" -> "Grand Theft Auto V": the card's name without its release group.
std::string withoutGroup(const std::string& label) {
    if (label.empty() || label.back() != ')') return label;
    const size_t open = label.rfind(" (");
    return open == std::string::npos || open == 0 ? label : label.substr(0, open);
}

std::string lower(std::string v) {
    for (char& c : v) c = (char)std::tolower((unsigned char)c);
    return v;
}

std::vector<std::string> words(const std::string& v) {
    std::vector<std::string> out;
    std::string w;
    for (char c : v) {
        if (c == ' ') { if (!w.empty()) out.push_back(w); w.clear(); }
        else w += c;
    }
    if (!w.empty()) out.push_back(w);
    return out;
}

// One alternative name with its tags trimmed: bracketed parts, " + extras", versions ("v1.5.0"),
// "Incl DLC", "*2017*", a leading abbreviation, trailing PC / Enhanced / editions / MULTi.
std::string cleanPart(const std::string& raw) {
    std::string part;
    int depth = 0;
    for (char c : raw) {   // (...) and [...] go; an unclosed one runs to the end
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) part += c;
    }
    const size_t plus = part.find(" +");
    if (plus != std::string::npos && plus > 0) part = part.substr(0, plus);
    std::vector<std::string> w = words(part);
    for (size_t i = 1; i < w.size(); ++i) {
        const std::string l = lower(w[i]);
        const bool version = l.size() > 1 && l[0] == 'v' && std::isdigit((unsigned char)l[1]);
        if (version || l[0] == '*' || l == "incl" || l == "incl." || l == "including") { w.resize(i); break; }
    }
    // "GTA Grand Theft Auto V": an all-capitals first word spelling the next words' initials.
    if (w.size() > 2 && w[0].size() >= 2 && w[0].size() < w.size()) {
        bool caps = true, initials = true;
        for (size_t i = 0; i < w[0].size(); ++i) {
            if (!std::isupper((unsigned char)w[0][i])) caps = false;
            if (std::toupper((unsigned char)w[i + 1][0]) != w[0][i]) initials = false;
        }
        if (caps && initials) w.erase(w.begin());
    }
    static const std::set<std::string> tags = {"pc", "windows", "win64", "x64", "enhanced", "legacy", "online", "repack",
                                               "update", "updated", "dlc", "dlcs", "goty", "remastered"};
    auto drop = [&](const std::string& l) {
        return tags.count(l) || (l.compare(0, 5, "multi") == 0 && l.find_first_not_of("0123456789", 5) == std::string::npos);
    };
    while (w.size() > 1) {
        std::string l = lower(w.back());
        while (!l.empty() && !std::isalnum((unsigned char)l.back())) l.pop_back();
        if (drop(l)) { w.pop_back(); continue; }
        if (l == "edition" && w.size() > 2) {   // "Complete Edition", "- Ultimate Edition"
            w.resize(w.size() - 2);
            while (w.size() > 1 && (w.back() == "-" || w.back() == "\xE2\x80\x93")) w.pop_back();
            continue;
        }
        if (w.back() == "-" || w.back() == ":") { w.pop_back(); continue; }
        break;
    }
    std::string joined;
    for (const auto& x : w) joined += (joined.empty() ? "" : " ") + x;
    while (!joined.empty() && (joined.back() == '-' || joined.back() == ':' || joined.back() == ' ')) joined.pop_back();
    if (joined.size() >= 3 && joined.compare(joined.size() - 3, 3, "\xE2\x80\x93") == 0) joined.resize(joined.size() - 3);
    while (!joined.empty() && joined.back() == ' ') joined.pop_back();
    return joined;
}

std::string partKey(const std::string& part) { return Art::Key(cleanPart(part)); }

struct Upload { ListItem item; std::string name; int seeders = 0; };
struct Group {
    std::vector<Upload> uploads;
    int page = 0;   // the page its card is on
};
// Per list (a console's games, or a search): each merge key's group; reset when page 1 loads again.
struct ListGroups {
    std::map<std::string, std::shared_ptr<Group>> byKey;
};
std::mutex g_uploadsMutex;
std::map<std::string, ListGroups> g_lists;
std::map<std::string, std::shared_ptr<Group>> g_byUrl;   // every upload's page -> its group

std::vector<std::string> splitKeys(const std::string& keys) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= keys.size()) {
        const size_t bar = keys.find('|', at);
        const std::string k = keys.substr(at, bar == std::string::npos ? std::string::npos : bar - at);
        if (!k.empty()) out.push_back(k);
        if (bar == std::string::npos) break;
        at = bar + 1;
    }
    return out;
}
}  // namespace

namespace {
std::vector<std::string> alternatives(const std::string& base) {
    std::vector<std::string> parts;
    size_t at = 0;
    while (true) {
        size_t cut = std::string::npos, len = 3;
        for (const char* sep : {" / ", " | "}) {
            const size_t f = base.find(sep, at);
            if (f < cut) cut = f;
        }
        parts.push_back(base.substr(at, cut == std::string::npos ? std::string::npos : cut - at));
        if (cut == std::string::npos) break;
        at = cut + len;
    }
    return parts;
}
}  // namespace

std::string X1337Scraper::MergeTitle(const std::string& label) {
    const std::string t = cleanPart(alternatives(withoutGroup(label)).front());
    return t.empty() ? withoutGroup(label) : t;
}

std::string X1337Scraper::MergeKeys(const std::string& label) {
    std::string out;
    std::set<std::string> seen;
    for (const auto& p : alternatives(withoutGroup(label))) {
        const std::string k = partKey(p);
        if (k.empty() || !seen.insert(k).second) continue;
        out += (out.empty() ? "" : "|") + k;
    }
    return out;
}

// Torrents of the same game (same console, a shared merge key) become one card: the most seeded
// upload's, named after the game; the others are kept for its page (uploads). Rows of later pages
// join a card already shown (theirs is dropped).
std::vector<ListItem> X1337Scraper::mergeUploads(const std::vector<Row>& rows, const std::string& list, int page) const {
    std::lock_guard<std::mutex> l(g_uploadsMutex);
    if (g_lists.size() > 50) g_lists.clear();
    if (g_byUrl.size() > 20000) g_byUrl.clear();
    ListGroups& groups = g_lists[list];
    if (page <= 1) groups.byKey.clear();
    std::vector<std::shared_ptr<Group>> mine;   // this page's new cards, in order
    for (const Row& r : rows) {
        std::vector<std::string> keys;
        for (const auto& k : splitKeys(MergeKeys(r.item.label))) keys.push_back(r.item.console + "\t" + k);
        if (keys.empty()) keys.push_back("\x01" + r.item.downloadUrl);   // no title: never merged
        std::shared_ptr<Group> g;
        for (const auto& k : keys) {
            auto it = groups.byKey.find(k);
            if (it == groups.byKey.end()) continue;
            if (!g) { g = it->second; continue; }
            if (it->second != g && it->second->page == page && g->page == page) {   // a row naming both: one game
                std::shared_ptr<Group> other = it->second;
                g->uploads.insert(g->uploads.end(), other->uploads.begin(), other->uploads.end());
                for (auto& [key, grp] : groups.byKey) if (grp == other) grp = g;
                for (const auto& u : other->uploads) g_byUrl[u.item.downloadUrl] = g;
                mine.erase(std::remove(mine.begin(), mine.end(), other), mine.end());
            }
        }
        if (!g) {
            g = std::make_shared<Group>();
            g->page = page;
            mine.push_back(g);
        }
        g->uploads.push_back({r.item, r.name, r.seeders});
        for (const auto& k : keys) groups.byKey[k] = g;
        g_byUrl[r.item.downloadUrl] = g;
    }
    std::vector<ListItem> out;
    for (const auto& g : mine) {
        std::stable_sort(g->uploads.begin(), g->uploads.end(), [](const Upload& a, const Upload& b) { return a.seeders > b.seeders; });
        ListItem card = g->uploads.front().item;
        if (g->uploads.size() > 1) card.label = MergeTitle(card.label);
        out.push_back(std::move(card));
    }
    return out;
}

std::vector<ListItem> X1337Scraper::uploads(const std::string& gameUrl) const {
    std::lock_guard<std::mutex> l(g_uploadsMutex);
    auto it = g_byUrl.find(gameUrl);
    if (it == g_byUrl.end() || it->second->uploads.size() < 2) return {};
    std::vector<Upload> ups = it->second->uploads;
    std::stable_sort(ups.begin(), ups.end(), [](const Upload& a, const Upload& b) { return a.seeders > b.seeders; });
    std::vector<ListItem> out;
    for (const Upload& u : ups) {
        ListItem item = u.item;
        item.label = u.name + (u.item.size.empty() ? "" : " \xC2\xB7 " + u.item.size) + " \xC2\xB7 " + std::to_string(u.seeders) +
                     (u.seeders == 1 ? " seeder" : " seeders");
        out.push_back(std::move(item));
    }
    return out;
}
