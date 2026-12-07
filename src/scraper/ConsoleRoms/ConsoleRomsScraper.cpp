#include "include/ConsoleRomsScraper.h"

#include <algorithm>
#include <cctype>
#include <map>

#include "../engine/Blacklist.h"
#include "../engine/Url.h"
#include "../../utils/include/HttpUtils.h"

const char* const ConsoleRomsScraper::kId = "ConsoleRoms";

namespace {
const std::string kBase = "https://www.consoleroms.com";
const std::string kSearchParam = "search_term_string=";

bool isSearchUrl(const std::string& url) { return url.find(kSearchParam) != std::string::npos; }

// Console lists page as /roms/gba/page/2; search results as &currentpage=2.
std::string pageUrl(const std::string& listUrl, int page) {
    std::string url = listUrl;
    size_t cp = url.find("&currentpage=");
    if (cp != std::string::npos) url.erase(cp, url.find('&', cp + 1) == std::string::npos ? std::string::npos : url.find('&', cp + 1) - cp);
    if (page <= 1) return url;
    if (isSearchUrl(url)) return url + "&currentpage=" + std::to_string(page);
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url + "/page/" + std::to_string(page);
}

// Site slug -> a console name Plunder already maps to a ROM folder
// (ConsoleFolderMap.h; the "ConsoleRoms names" entries there cover the rest).
const std::map<std::string, std::string>& names() {
    static const std::map<std::string, std::string> m = {
        {"3do", "3DO"}, {"amiga", "Amiga"}, {"apple-2", "Apple II"}, {"atari-2600", "Atari 2600"},
        {"atari-5200", "Atari 5200"}, {"atari-7800", "Atari 7800"}, {"atari-jaguar", "Atari Jaguar"},
        {"atari-lynx", "Atari Lynx"}, {"atari-st", "Atari ST"}, {"bbc-micro", "BBC Micro"},
        {"cd-i", "Philips CD-i"}, {"commodore-64-preservation", "Commodore 64 Preservation"},
        {"commodore-64-tapes", "Commodore 64 Tapes"}, {"cps1", "CPS 1"}, {"cps2", "CPS 2"}, {"cps3", "CPS 3"},
        {"dos", "DOS"}, {"famicom", "Famicom"}, {"gamecube", "GameCube"}, {"gb", "Game Boy"},
        {"gba", "Game Boy Advance"}, {"gbc", "Game Boy Color"}, {"mame", "MAME"}, {"n64", "Nintendo 64"},
        {"nds", "Nintendo DS"}, {"neo-geo-pocket", "Neo Geo Pocket"}, {"new-geo", "Neo Geo"},   // sic
        {"nes", "Nintendo Entertainment System"}, {"pc-fx", "PC-FX"}, {"ps2", "PlayStation 2"},
        {"ps3", "PlayStation 3"}, {"psp", "PlayStation Portable"}, {"psx", "PlayStation"},
        {"scummvm", "ScummVM"}, {"sega-32x", "Sega 32X"}, {"sega-cd", "Sega CD"},
        {"sega-dreamcast", "Sega Dreamcast"}, {"sega-game-gear", "Game Gear"}, {"sega-genesis", "Sega Genesis"},
        {"sega-master-system", "Master System"}, {"sega-naomi", "Sega NAOMI"}, {"sega-saturn", "Sega Saturn"},
        {"sharp-x68000", "Sharp X68000"}, {"snes", "Super Nintendo"}, {"turbo-duo", "Turbo Duo"},
        {"turbografx16", "TurboGrafx-16"}, {"virtual-boy", "Virtual Boy"}, {"wii", "Wii"},
        {"wonderswan", "WonderSwan"}, {"wonderswan-color", "WonderSwan Color"}, {"zx-spectrum", "ZX Spectrum"},
    };
    return m;
}

SiteDefinition consoleRoms() {
    SiteDefinition d;
    d.id = ConsoleRomsScraper::kId;
    d.baseUrl = kBase;

    // Not used: fetchConsoles reads the sitemap instead (the menu is incomplete).
    d.consoles = {kBase + "/roms", "a[href^='/roms/']", {{"", ""}}, {}, {{"", "href"}}};

    // List and search card:
    //   <div class="thumbnail-home"><div class="imgCon"><a href="/roms/gba/x"><picture>…<img src="thumb">
    //   <div class="infoBox"><div><strong>[<a>]Title[</a>]</strong></div>
    //   (search only) <div class="tagBtns"><a href="/roms/snes" class="… emulator">SNES</a>
    d.games = {"div.thumbnail-home", {{".infoBox strong", ""}}, {{".imgCon a[href]", "href"}},
               {{"picture img", "src"}, {"picture source[srcset]", "srcset"}}, {}};
    d.search = d.games;
    d.search.console = {{"a.emulator", ""}};
    d.pageLinks = "ul.pagination a";

    d.pageUrl = pageUrl;
    d.searchUrl = [](const std::string& q) { return kBase + "/search?" + kSearchParam + Url::EncodeQuery(q); };
    d.isSearchUrl = isSearchUrl;

    // Game page: <h1 itemprop="name">, a two-column facts table, <div class="desc"><p>.
    d.details.title = {{"h1[itemprop='name']", ""}, {"h1", ""}};
    d.details.cover = {{"meta[property='og:image']", "content"}};
    d.details.about = {"div.desc p", "div.desc"};
    d.details.labels = "div.details table td:first-child";
    d.details.values = "div.details table td:last-child";

    // …/game/download links straight to the zip (its URL has raw spaces; Url encodes them).
    d.download.pageUrl = [](const std::string& gameUrl) {
        std::string url = gameUrl;
        while (!url.empty() && url.back() == '/') url.pop_back();
        if (url.size() < 9 || url.compare(url.size() - 9, 9, "/download") != 0) url += "/download";
        return url;
    };
    d.download.link = {{"a[href^='https://downloads.consoleroms.com/']", "href"},
                       {"a[href$='.zip'], a[href$='.7z'], a[href$='.rar']", "href"}};

    // Filters: no dropdowns; the site-wide search, narrowed to the console.
    d.filters.url = [](const std::string&, const std::string& search, const std::vector<int>&) {
        return kBase + "/search?" + kSearchParam + Url::EncodeQuery(search);
    };
    d.filters.siteWideSearch = true;
    return d;
}
}  // namespace

ConsoleRomsScraper::ConsoleRomsScraper() : DefinedScraper(consoleRoms()) {}

std::string ConsoleRomsScraper::ConsoleName(const std::string& slug) {
    auto it = names().find(slug);
    if (it != names().end()) return it->second;
    std::string name;
    bool start = true;
    for (char c : slug) {
        if (c == '-') { name += ' '; start = true; continue; }
        name += start ? (char)std::toupper((unsigned char)c) : c;
        start = false;
    }
    return name;
}

std::vector<ListItem> ConsoleRomsScraper::parseConsoleSitemap(const std::string& xml) const {
    const std::string prefix = "<loc>" + kBase + "/roms/";
    std::vector<ListItem> out;
    for (size_t at = xml.find(prefix); at != std::string::npos; at = xml.find(prefix, at + 1)) {
        size_t start = at + prefix.size();
        size_t end = xml.find("</loc>", start);
        if (end == std::string::npos) break;
        std::string slug = xml.substr(start, end - start);
        while (!slug.empty() && slug.back() == '/') slug.pop_back();
        if (slug.empty() || slug.find_first_of("/?&<> ") != std::string::npos) continue;
        ListItem item;
        item.label = ConsoleName(slug);
        item.downloadUrl = kBase + "/roms/" + slug;
        if (Blacklist::Contains(kId, item.label, false)) continue;
        if (std::any_of(out.begin(), out.end(), [&](const ListItem& o) { return o.downloadUrl == item.downloadUrl; })) continue;
        out.push_back(item);
    }
    std::sort(out.begin(), out.end(), [](const ListItem& a, const ListItem& b) { return a.label < b.label; });
    return out;
}

std::vector<ListItem> ConsoleRomsScraper::fetchConsoles() {
    std::string xml = HttpUtils::fetchWebContent(kBase + "/sitemaps/consoles.xml");
    return xml.empty() ? std::vector<ListItem>{} : parseConsoleSitemap(xml);
}
