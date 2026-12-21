#include "include/ArchiveScraper.h"

#include "include/ArchiveAccount.h"
#include "../engine/Blacklist.h"
#include "../engine/Html.h"
#include "../engine/Url.h"
#include "../../utils/include/HttpUtils.h"

#include <json-c/json.h>

#include <algorithm>
#include <set>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <thread>

const char* const ArchiveScraper::kId = "Internet Archive";

namespace {
const std::string kBase = "https://archive.org";
const int kPageSize = 48;
const int kMaxResults = 10000;                  // advancedsearch's deep-paging limit
const long long kBrowseZipBytes = 300LL << 20;  // bigger zips in a pack can be opened

// ---- Consoles --------------------------------------------------------------------------

struct ConsoleDef {
    const char* label;
    std::vector<std::string> tags;   // IA emulator tags
    const char* folder;              // Trimui ROM folder ("@name": a folder named after it)
    std::string query = {};          // IA query when it isn't the emulator tags
};

// Windows games: IA has no emulator for them; uploaders tag them like this.
const std::string kWindowsQuery =
    "subject:(\"windows game\" OR \"windows games\" OR \"pc game\" OR \"pc games\" OR \"windows pc game\")";

const std::vector<ConsoleDef>& consoles() {
    static const std::vector<ConsoleDef> list = {
        {"Game Boy", {"gameboy"}, "GB"},
        {"Game Boy Color", {"gbcolor"}, "GBC"},
        {"Game Boy Advance", {"gba"}, "GBA"},
        {"NES / Famicom", {"nes"}, "FC"},
        {"SNES / Super Famicom", {"snes"}, "SFC"},
        {"Mega Drive / Genesis", {"genesis", "megadriv"}, "MD"},
        {"Sega 32X", {"32x"}, "SEGA32X"},
        {"Master System", {"sms"}, "MS"},
        {"Game Gear", {"gamegear"}, "GG"},
        {"SG-1000", {"sg1000"}, "SG1000"},
        {"PlayStation", {"psx"}, "PS"},
        {"PC Engine / TurboGrafx-16", {"tg16"}, "PCE"},   // not "pce": that also matches IA's "pce-macplus"
        {"Neo Geo Pocket", {"ngp", "ngpc"}, "NGP"},
        {"WonderSwan", {"wswan"}, "WS"},
        {"WonderSwan Color", {"wscolor"}, "WSC"},
        {"Atari 2600", {"a2600"}, "ATARI2600"},
        {"Atari 5200", {"a5200"}, "ATARI5200"},
        {"Atari 7800", {"a7800"}, "ATARI7800"},
        {"Atari Lynx", {"lynx"}, "LYNX"},
        {"ColecoVision", {"coleco"}, "COLECO"},
        {"Intellivision", {"intv", "intv2"}, "INTELLIVISION"},
        {"Odyssey 2 / Videopac", {"odyssey2"}, "VIDEOPAC"},
        {"Vectrex", {"vectrex"}, "VECTREX"},
        {"Watara Supervision", {"svision"}, "SUPERVISION"},
        {"Fairchild Channel F", {"channelf"}, "CHANNELF"},
        // Android only (res/blacklist.txt): computers and PC games, left to the user's own
        // emulators / Winlator. Windows 3.x games come packaged for DOSBox.
        {"Windows", {}, "PC", kWindowsQuery},
        {"Windows 3.x", {}, "DOS", "collection:softwarelibrary_win3_games"},
        {"DOS", {"dosbox", "dosbox-x", "sb486"}, "DOS"},
        {"Commodore 64", {"vice", "vice-resid"}, "C64"},
        {"Commodore PET", {"pet", "vice-pet"}, "CPET"},
        {"Amiga", {"sae-a500p", "sae-a1200"}, "AMIGA"},
        {"Atari 800", {"a800", "a800xl", "a800xlp"}, "ATARI800"},
        {"Atari ST", {"pce-atarist-color"}, "ATARIST"},
        {"Apple II", {"apple2", "apple2e", "apple2ee"}, "APPLE2"},
        {"Apple IIgs", {"apple2gs"}, "APPLE2GS"},
        {"Amstrad CPC", {"cpc6128"}, "CPC"},
        {"ZX81", {"zx81"}, "ZX81"},
        {"TRS-80 Color Computer", {"coco3disk"}, "COCO"},
        {"TRS-80 MC-10", {"mc10"}, "@trs80mc10"},
        {"Macintosh", {"pce-macplus", "vmac-colormac"}, "@macintosh"},
        {"Flash", {"ruffle-swf", "ruffle_swf"}, "@flash"},
    };
    return list;
}

std::string join(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : sep) + p;
    return out;
}

std::string emulatorQuery(const std::vector<std::string>& tags) { return "emulator:(" + join(tags, " OR ") + ")"; }

std::string consoleQuery(const ConsoleDef& c) { return c.query.empty() ? emulatorQuery(c.tags) : c.query; }

// Listed on this device (Android-only consoles are hidden elsewhere).
bool shown(const ConsoleDef& c) { return !Blacklist::Hides(ArchiveScraper::kId, c.label); }

std::string allConsolesQuery() {
    std::vector<std::string> tags, queries;
    for (const auto& c : consoles()) {
        if (!shown(c)) continue;
        if (c.query.empty()) tags.insert(tags.end(), c.tags.begin(), c.tags.end());
        else queries.push_back("(" + c.query + ")");
    }
    queries.insert(queries.begin(), emulatorQuery(tags));
    return queries.size() == 1 ? queries[0] : join(queries, " OR ");
}

// ROM sets. The Trimui build leaves out consoles it can't play; Knulli and
// Android (blacklist off) list them all.
const std::string kAllPacksQuery =
    "(subject:\"rom set\" OR subject:romset OR subject:\"rom pack\" OR subject:\"rom collection\" OR subject:\"no-intro\" OR "
    "subject:redump OR title:\"rom set\" OR title:romset OR title:\"rom pack\" OR title:\"no-intro\" OR title:redump)";
const std::string kPacksQuery = kAllPacksQuery +
    " AND NOT title:(\"playstation 2\" OR ps2 OR \"playstation 3\" OR ps3 OR \"playstation vita\" OR wii OR xbox OR 3ds OR switch)";
const std::string& packsQuery() { return Blacklist::Enabled() ? kPacksQuery : kAllPacksQuery; }
bool isPacksQuery(const std::string& q) { return q == kPacksQuery || q == kAllPacksQuery; }
const char* kPacksLabel = "ROM packs";

// ---- Small helpers ---------------------------------------------------------------------

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool startsWith(const std::string& s, const std::string& prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

std::string basename(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string extension(const std::string& path) {
    std::string base = basename(path);
    size_t dot = base.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? "" : lower(base.substr(dot + 1));
}

std::string withoutExtension(const std::string& name) {
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

std::string humanSize(long long bytes) {
    if (bytes <= 0) return "";
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = (double)bytes;
    int u = 0;
    while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
    char buf[32];
    std::snprintf(buf, sizeof buf, v < 10 && u > 0 ? "%.1f %s" : "%.0f %s", v, units[u]);
    return buf;
}

std::string imageFor(const std::string& id) { return kBase + "/services/img/" + id; }
std::string detailsUrl(const std::string& id) { return kBase + "/details/" + id; }
std::string downloadUrl(const std::string& id, const std::string& path) { return kBase + "/download/" + id + "/" + Url::EncodePath(path); }

// Metadata, thumbnails, checksums, previews: not something to download as a game.
bool isJunk(const std::string& path) {
    static const char* exts[] = {"xml", "sqlite", "torrent", "txt", "nfo", "sfv", "md5", "sha1", "png", "jpg", "jpeg", "gif",
                                 "bmp", "webp", "json", "pdf", "mp4", "ogv", "webm", "mkv", "avi", "mp3", "ogg", "flac",
                                 "html", "htm", "log", "ini", "cfg", "state", "sav", "srm", "url", "db", "dat", "m3u8"};
    std::string ext = extension(path);
    for (const char* e : exts) if (ext == e) return true;
    std::string p = "/" + lower(path);
    return p.find("/dats/") != std::string::npos || p.find("/__ia_thumb") != std::string::npos;
}

// Words of a search box entry as a title query: each word exactly or as a prefix.
std::string titleQuery(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (char ch : text + " ") {
        unsigned char c = (unsigned char)ch;
        if (std::isalnum(c) || c >= 0x80) { word += (char)std::tolower(c); continue; }
        if (!word.empty()) words.push_back("(" + word + " OR " + word + "*)");
        word.clear();
    }
    return words.empty() ? "" : "title:(" + join(words, " AND ") + ")";
}

std::string fullQuery(const std::string& base, const std::string& search, bool loggedIn) {
    std::string q = "(" + base + ") AND mediatype:software";
    if (!loggedIn) q += " AND NOT access-restricted-item:true";
    std::string title = titleQuery(search);
    if (!title.empty()) q += " AND " + title;
    return q;
}

// "-downloads" (archive.org's own sort syntax) -> "downloads desc"
std::string sortExpression(const std::string& sort) {
    if (sort.empty()) return "downloads desc";
    return sort[0] == '-' ? sort.substr(1) + " desc" : sort + " asc";
}

const std::vector<std::string>& sortOptions() {   // matches the "Sort by" dropdown
    static const std::vector<std::string> v = {"-downloads", "titleSorter", "-publicdate"};
    return v;
}

std::string searchUrl(const std::string& query, const std::string& sort = "", const std::string& text = "") {
    std::string url = kBase + "/search?query=" + Url::EncodeQuery(query);
    if (!sort.empty()) url += "&sort=" + Url::EncodeQuery(sort);
    if (!text.empty()) url += "&text=" + Url::EncodeQuery(text);
    return url;
}

std::string advancedSearchUrl(const std::string& q, const std::string& sort, int page, int rows) {
    return kBase + "/advancedsearch.php?q=" + Url::EncodeQuery(q) +
           "&fl%5B%5D=identifier&fl%5B%5D=title&fl%5B%5D=emulator&fl%5B%5D=item_size&rows=" + std::to_string(rows) +
           "&page=" + std::to_string(page) + "&sort%5B%5D=" + Url::EncodeQuery(sortExpression(sort)) + "&output=json";
}

std::string fetch(const std::string& url) { return HttpUtils::fetchWebContent(url, ArchiveAccount::CookieFileFor(url)); }
// The scrape API (10,000 games a call, catalog crawler only): deep pages can take
// over 15 s before the first byte.
std::string fetchBulk(const std::string& url) { return HttpUtils::fetchWebContent(url, ArchiveAccount::CookieFileFor(url), 180); }

// ---- JSON --------------------------------------------------------------------------------

// A field as text: strings as they are, arrays by their first element, numbers/bools printed.
std::string jsonText(json_object* obj, const char* key) {
    json_object* v = nullptr;
    if (!obj || !json_object_object_get_ex(obj, key, &v) || !v) return "";
    if (json_object_is_type(v, json_type_array)) {
        if (json_object_array_length(v) == 0) return "";
        v = json_object_array_get_idx(v, 0);
    }
    const char* s = json_object_get_string(v);
    return s ? s : "";
}

// Item descriptions are HTML: keep paragraphs, drop tags, decode common entities.
std::string plainText(const std::string& html) {
    // In HTML a raw line break is just a space (only <p>, <br> break lines);
    // plain-text descriptions keep theirs.
    const bool isHtml = html.find("</") != std::string::npos || html.find("<br") != std::string::npos;
    std::string out;
    for (size_t i = 0; i < html.size(); ++i) {
        if (html[i] == '<') {
            size_t end = html.find('>', i);
            if (end == std::string::npos) break;
            std::string tag = lower(html.substr(i + 1, std::min<size_t>(end - i - 1, 4)));
            if (startsWith(tag, "br") || startsWith(tag, "/p") || startsWith(tag, "p") || startsWith(tag, "/div") || startsWith(tag, "li"))
                out += '\n';
            i = end;
        } else if (html[i] == '&') {
            static const std::pair<const char*, const char*> entities[] = {
                {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&nbsp;", " "}, {"&apos;", "'"}};
            bool replaced = false;
            for (const auto& e : entities) {
                std::string name = e.first;
                if (html.compare(i, name.size(), name) == 0) { out += e.second; i += name.size() - 1; replaced = true; break; }
            }
            if (!replaced) out += '&';
        } else {
            char c = html[i] == '\r' ? '\n' : html[i];
            out += (isHtml && c == '\n') ? ' ' : c;
        }
    }
    // Collapse spaces and keep at most one blank line between paragraphs.
    std::string clean;
    int newlines = 0;
    for (char c : out) {
        if (c == '\n') { ++newlines; continue; }
        if (c == ' ' || c == '\t') {
            if (newlines == 0 && !clean.empty() && clean.back() != ' ') clean += ' ';
            continue;
        }
        if (newlines && !clean.empty()) {
            while (!clean.empty() && clean.back() == ' ') clean.pop_back();
            clean += newlines > 1 ? "\n\n" : "\n";
        }
        newlines = 0;
        clean += c;
    }
    if (clean.size() > 1200) {
        size_t cut = clean.find_last_of(" \n", 1200);
        clean = clean.substr(0, cut == std::string::npos ? 1200 : cut) + "…";
    }
    return clean;
}

const ConsoleDef* consoleForEmulator(const std::string& emulator) {
    std::string tag = lower(emulator);
    for (const auto& c : consoles())
        for (const auto& t : c.tags)
            if (t == tag && shown(c)) return &c;
    return nullptr;
}

// Windows games have no emulator tag: they are known by their subjects.
const ConsoleDef* consoleForSubjects(const std::string& subjects) {
    std::string s = " " + lower(subjects) + " ";
    for (const char* tag : {"windows game", "pc game", "windows pc game"})
        if (s.find(tag) != std::string::npos)
            for (const auto& c : consoles())
                if (c.query == kWindowsQuery && shown(c)) return &c;
    return nullptr;
}

// ---- Console guessing for files in ROM packs ----------------------------------------------

// Lower-case words separated by single spaces, padded: " nintendo game boy advance "
std::string words(const std::string& text) {
    std::string out = " ";
    for (char ch : text) {
        unsigned char c = (unsigned char)ch;
        if (std::isalnum(c)) out += (char)std::tolower(c);
        else if (out.back() != ' ') out += ' ';
    }
    if (out.back() != ' ') out += ' ';
    return out;
}

// Phrase -> folder; "-" = a console the device can't play (stop guessing).
// Ordered so longer names win ("game boy advance" before "game boy").
const std::vector<std::pair<std::string, std::string>>& phraseFolders() {
    static const std::vector<std::pair<std::string, std::string>> list = {
        // Consoles only Knulli / Android list (GuessFolder drops them on the Trimui build).
        {"playstation 2", "PS2"}, {"playstation 3", "PS3"}, {"playstation 4", "PS4"}, {"playstation vita", "PSV"},
        {"ps vita", "PSV"}, {"psvita", "PSV"}, {"ps2", "PS2"}, {"ps3", "PS3"}, {"ps4", "PS4"},
        {"wii u", "WIIU"}, {"wiiu", "WIIU"}, {"wii", "WII"}, {"nintendo 3ds", "3DS"}, {"3ds", "3DS"},
        {"nintendo switch", "SWITCH"}, {"switch", "SWITCH"}, {"xbox 360", "XBOX360"}, {"xbox360", "XBOX360"}, {"xbox", "XBOX"},
        {"atari jaguar", "JAGUAR"}, {"jaguar", "JAGUAR"}, {"neo geo cd", "NEOCD"}, {"neogeo cd", "NEOCD"},
        {"apple iigs", "APPLE2GS"}, {"apple ii", "APPLE2"}, {"bbc micro", "BBC"}, {"cd i", "CDI"}, {"zx81", "ZX81"},
        {"game boy advance", "GBA"}, {"gameboy advance", "GBA"}, {"gba", "GBA"},
        {"game boy color", "GBC"}, {"gameboy color", "GBC"}, {"gbc", "GBC"},
        {"game boy", "GB"}, {"gameboy", "GB"},
        {"super nintendo", "SFC"}, {"super famicom", "SFC"}, {"snes", "SFC"},
        {"famicom disk system", "FDS"}, {"fds", "FDS"},
        {"nintendo entertainment system", "FC"}, {"famicom", "FC"}, {"nes", "FC"},
        {"nintendo 64", "N64"}, {"n64", "N64"},
        {"nintendo dsi", "NDS"}, {"nintendo ds", "NDS"}, {"nds", "NDS"},
        {"gamecube", "GAMECUBE"}, {"virtual boy", "VB"}, {"pokemon mini", "POKEMINI"},
        {"32x", "SEGA32X"}, {"sega cd", "SEGACD"}, {"mega cd", "SEGACD"},
        {"mega drive", "MD"}, {"megadrive", "MD"}, {"genesis", "MD"},
        {"master system", "MS"}, {"mark iii", "MS"}, {"game gear", "GG"}, {"sg 1000", "SG1000"}, {"sg1000", "SG1000"},
        {"saturn", "SATURN"}, {"dreamcast", "DC"},
        {"playstation portable", "PSP"}, {"psp", "PSP"}, {"playstation", "PS"}, {"psx", "PS"}, {"ps1", "PS"},
        {"supergrafx", "SFX"}, {"pc engine", "PCE"}, {"turbografx", "PCE"}, {"turbografx 16", "PCE"}, {"tg16", "PCE"},
        {"neo geo pocket", "NGP"}, {"ngpc", "NGP"}, {"neo geo", "NEOGEO"}, {"neogeo", "NEOGEO"},
        {"wonderswan color", "WSC"}, {"wonderswan", "WS"},
        {"atari 2600", "ATARI2600"}, {"atari 5200", "ATARI5200"}, {"atari 7800", "ATARI7800"}, {"lynx", "LYNX"},
        {"atari st", "ATARIST"}, {"atari 8 bit", "ATARI800"}, {"atari 800", "ATARI800"},
        {"colecovision", "COLECO"}, {"intellivision", "INTELLIVISION"}, {"vectrex", "VECTREX"},
        {"odyssey 2", "VIDEOPAC"}, {"odyssey2", "VIDEOPAC"}, {"videopac", "VIDEOPAC"}, {"channel f", "CHANNELF"},
        {"supervision", "SUPERVISION"}, {"commodore 64", "C64"}, {"c64", "C64"}, {"vic 20", "VIC20"}, {"amiga", "AMIGA"},
        {"amstrad cpc", "CPC"}, {"zx spectrum", "ZXS"}, {"msx2", "MSX2"}, {"msx", "MSX"}, {"pc fx", "PCFX"},
        {"3do", "PANASONIC"}, {"x68000", "X68000"}, {"naomi", "NAOMI"},
        {"cps3", "CPS3"}, {"cps2", "CPS2"}, {"cps1", "CPS1"},
        {"mame", "MAME"}, {"fbneo", "MAME"}, {"finalburn", "MAME"}, {"arcade", "MAME"},
        {"scummvm", "SCUMMVM"},
    };
    return list;
}

// "" = no console named; "-" = an unsupported console named.
std::string folderFromText(const std::string& text) {
    std::string w = words(text);
    for (const auto& pf : phraseFolders())
        if (w.find(" " + pf.first + " ") != std::string::npos) return pf.second;
    return "";
}

std::string folderFromExtension(const std::string& ext) {
    static const std::pair<const char*, const char*> list[] = {
        {"gba", "GBA"}, {"gbc", "GBC"}, {"gb", "GB"}, {"sfc", "SFC"}, {"smc", "SFC"}, {"nes", "FC"}, {"fds", "FDS"},
        {"n64", "N64"}, {"z64", "N64"}, {"v64", "N64"}, {"nds", "NDS"}, {"vb", "VB"}, {"min", "POKEMINI"},
        {"32x", "SEGA32X"}, {"md", "MD"}, {"gen", "MD"}, {"smd", "MD"}, {"sms", "MS"}, {"gg", "GG"}, {"sg", "SG1000"},
        {"pbp", "PS"}, {"cso", "PSP"}, {"pce", "PCE"}, {"sgx", "SFX"}, {"ngp", "NGP"}, {"ngc", "NGP"}, {"ws", "WS"},
        {"wsc", "WSC"}, {"a26", "ATARI2600"}, {"a52", "ATARI5200"}, {"a78", "ATARI7800"}, {"lnx", "LYNX"},
        {"col", "COLECO"}, {"vec", "VECTREX"},
        // Consoles only Knulli / Android list
        {"3ds", "3DS"}, {"cia", "3DS"}, {"nsp", "SWITCH"}, {"xci", "SWITCH"}, {"wbfs", "WII"}, {"wad", "WII"},
        {"gcm", "GAMECUBE"}, {"vpk", "PSV"}, {"j64", "JAGUAR"}, {"jag", "JAGUAR"},
    };
    for (const auto& e : list) if (ext == e.first) return e.second;
    return "";
}

void sliceToPage(std::vector<ListItem>& all, int page, PaginationInfo& pagination) {
    pagination.totalPages = std::max(1, (int)((all.size() + kPageSize - 1) / kPageSize));
    size_t start = (size_t)std::max(0, page - 1) * kPageSize;
    std::vector<ListItem> out;
    if (start < all.size()) out.assign(all.begin() + start, all.begin() + std::min(all.size(), start + kPageSize));
    all.swap(out);
}

bool matchesWords(const std::string& label, const std::string& search) {
    std::string w = words(label), s = words(search);
    size_t pos = 1;
    while (pos < s.size()) {
        size_t end = s.find(' ', pos);
        if (end == std::string::npos) break;
        if (w.find(" " + s.substr(pos, end - pos)) == std::string::npos) return false;   // word prefix
        pos = end + 1;
    }
    return true;
}

// download/<id>/<path...> -> id and the encoded rest (no trailing slash, no query)
bool splitDownloadUrl(const std::string& url, std::string& id, std::string& rest) {
    const std::string prefix = kBase + "/download/";
    if (!startsWith(url, prefix)) return false;
    std::string tail = url.substr(prefix.size(), url.find('?') == std::string::npos ? std::string::npos : url.find('?') - prefix.size());
    size_t slash = tail.find('/');
    id = tail.substr(0, slash);
    rest = slash == std::string::npos ? "" : tail.substr(slash + 1);
    while (!rest.empty() && rest.back() == '/') rest.pop_back();
    return !id.empty();
}
}  // namespace

// ---- Parsing ----------------------------------------------------------------------------------

std::pair<std::vector<ListItem>, long> ArchiveScraper::parseSearch(const std::string& json, bool packs) const {
    std::vector<ListItem> items;
    json_object* root = json_tokener_parse(json.c_str());
    json_object *response = nullptr, *docs = nullptr, *found = nullptr;
    long total = 0;
    if (root && json_object_object_get_ex(root, "response", &response)) {
        if (json_object_object_get_ex(response, "numFound", &found)) total = (long)json_object_get_int64(found);
        // advancedsearch answers "response"; the scrape API answers "items" (handled by the caller).
    }
    if (root && (json_object_object_get_ex(response, "docs", &docs) || json_object_object_get_ex(root, "items", &docs))) {
        for (size_t i = 0; i < json_object_array_length(docs); ++i) {
            json_object* doc = json_object_array_get_idx(docs, i);
            std::string id = jsonText(doc, "identifier");
            if (id.empty()) continue;
            ListItem it;
            it.label = jsonText(doc, "title");
            if (it.label.empty()) it.label = id;
            it.imagePath = imageFor(id);
            if (packs) {
                long long bytes = std::atoll(jsonText(doc, "item_size").c_str());
                it.size = humanSize(bytes);
                if (!it.size.empty()) it.label += " · " + it.size;
                it.downloadUrl = kBase + "/download/" + id + "/";
            } else {
                it.downloadUrl = detailsUrl(id);
                it.console = LabelForEmulator(jsonText(doc, "emulator"));
            }
            items.push_back(it);
        }
    }
    if (root) json_object_put(root);
    return {items, total};
}

bool ArchiveScraper::ParseItem(const std::string& json, Item& item) {
    json_object* root = json_tokener_parse(json.c_str());
    json_object *meta = nullptr, *files = nullptr;
    if (!root || !json_object_object_get_ex(root, "metadata", &meta)) {
        if (root) json_object_put(root);
        return false;
    }
    item = Item{};
    item.id = jsonText(meta, "identifier");
    item.title = jsonText(meta, "title");
    if (item.title.empty()) item.title = item.id;
    json_object* desc = nullptr;
    if (json_object_object_get_ex(meta, "description", &desc) && json_object_is_type(desc, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(desc); ++i)
            item.description += (i ? "\n" : "") + std::string(json_object_get_string(json_object_array_get_idx(desc, i)));
    } else {
        item.description = jsonText(meta, "description");
    }
    item.date = jsonText(meta, "date");
    if (item.date.empty()) item.date = jsonText(meta, "year");
    item.emulator = jsonText(meta, "emulator");
    json_object* subject = nullptr;   // a string ("a;b") or an array of them
    if (json_object_object_get_ex(meta, "subject", &subject) && json_object_is_type(subject, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(subject); ++i)
            item.subjects += (i ? ";" : "") + std::string(json_object_get_string(json_object_array_get_idx(subject, i)));
    } else {
        item.subjects = jsonText(meta, "subject");
    }
    item.restricted = lower(jsonText(meta, "access-restricted-item")) == "true";
    if (json_object_object_get_ex(root, "files", &files)) {
        for (size_t i = 0; i < json_object_array_length(files); ++i) {
            json_object* f = json_object_array_get_idx(files, i);
            std::string name = jsonText(f, "name");
            if (name == item.id + "_archive.torrent") item.hasTorrent = true;
            if (name.empty() || jsonText(f, "source") != "original" || isJunk(name)) continue;
            item.files.push_back({name, std::atoll(jsonText(f, "size").c_str())});
        }
    }
    json_object_put(root);
    return !item.id.empty();
}

std::vector<std::pair<ArchiveScraper::File, std::string>> ArchiveScraper::ParseZipListing(const std::string& html) {
    std::vector<std::pair<File, std::string>> out;
    Html page(html);
    for (Html::Node row : page.all("tr")) {
        Html::Node link = page.first("a[href]", row);
        if (!link) continue;
        File f;
        f.name = Html::text(link);
        std::string href = Html::attr(link, "href");
        if (f.name.empty() || f.name.back() == '/' || href.empty() || isJunk(f.name)) continue;
        f.size = std::atoll(Html::text(page.first("td#size", row)).c_str());
        out.push_back({f, Url::EncodeUnsafe(Url::Absolute(href, kBase))});
    }
    return out;
}

std::vector<ListItem> ArchiveScraper::PackEntries(const Item& item) {
    std::vector<File> files = item.files;
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return lower(a.name) < lower(b.name); });
    bool severalFolders = false;
    std::string firstFolder;
    for (size_t i = 0; i < files.size(); ++i) {
        size_t slash = files[i].name.find_last_of('/');
        std::string folder = slash == std::string::npos ? "" : files[i].name.substr(0, slash);
        if (i == 0) firstFolder = folder;
        else if (folder != firstFolder) severalFolders = true;
    }
    std::vector<ListItem> out;
    for (const File& f : files) {
        ListItem it;
        it.label = withoutExtension(basename(f.name));
        size_t slash = f.name.find_last_of('/');
        if (severalFolders && slash != std::string::npos) it.label = basename(f.name.substr(0, slash)) + " / " + it.label;
        it.size = humanSize(f.size);
        if (f.size >= (1LL << 20)) it.label += " · " + it.size;
        it.imagePath = imageFor(item.id);
        it.downloadUrl = downloadUrl(item.id, f.name);
        if (extension(f.name) == "zip" && f.size >= kBrowseZipBytes) {
            it.label += " · open zip";
            it.downloadUrl += "/";
        }
        out.push_back(it);
    }
    return out;
}

GameDetails ArchiveScraper::ItemDetails(const Item& item, bool loggedIn) {
    GameDetails d;
    d.title = item.title;
    d.iconUrl = imageFor(item.id);
    d.about = plainText(item.description);
    if (item.date.size() >= 4) d.releaseDate = item.date.substr(0, 4);

    // The game file: the largest real upload (screenshots, metadata are skipped).
    const File* rom = nullptr;
    for (const File& f : item.files) if (!rom || f.size > rom->size) rom = &f;

    const ConsoleDef* console = consoleForEmulator(item.emulator);
    if (!console) console = consoleForSubjects(item.subjects);
    std::string folder = console ? console->folder : (rom ? GuessFolder(rom->name, item.title, item.emulator) : "");
    d.consoleName = console ? console->label : folder;
    d.mappedFolder = folder;
    if (rom) d.fileSize = humanSize(rom->size);

    const UiUtils::Color grey(200, 200, 200);
    if (!d.consoleName.empty()) d.fields.push_back({"Console", d.consoleName, grey});
    if (!d.fileSize.empty()) d.fields.push_back({"File Size", d.fileSize, grey});
    if (!d.releaseDate.empty()) d.fields.push_back({"Release", d.releaseDate, grey});
    if (item.restricted) d.fields.push_back({"Access", "Login required", grey});

    // No console: still downloadable, the game page asks which console it's for.
    if (!rom) d.downloadNote = "This item has no game file to download.";
    else if (item.restricted && !loggedIn) d.downloadNote = "Log in under Settings > Internet Archive to download this.";
    else {
        d.downloadUrl = downloadUrl(item.id, rom->name);
        if (item.hasTorrent) {   // the same file by BitTorrent (IA's servers seed it too)
            d.torrentUrl = downloadUrl(item.id, item.id + "_archive.torrent");
            d.torrentFile = rom->name;
        }
        if (folder.empty()) d.downloadNote = "Plunder can't tell which console this is for. Pick one to download it.";
    }
    return d;
}

GameDetails ArchiveScraper::FileDetails(const Item& item, const std::string& path, long long size, const std::string& url, bool loggedIn) {
    GameDetails d;
    d.title = withoutExtension(basename(path));
    d.iconUrl = imageFor(item.id);
    d.about = "From the ROM pack \"" + item.title + "\".";
    std::string folder = GuessFolder(path, item.title, item.emulator);
    d.consoleName = folder;
    d.mappedFolder = folder;
    d.fileSize = humanSize(size);

    const UiUtils::Color grey(200, 200, 200);
    if (!folder.empty()) d.fields.push_back({"Console", folder, grey});
    if (!d.fileSize.empty()) d.fields.push_back({"File Size", d.fileSize, grey});
    d.fields.push_back({"Pack", item.title, grey});
    if (item.restricted) d.fields.push_back({"Access", "Login required", grey});

    if (item.restricted && !loggedIn) d.downloadNote = "Log in under Settings > Internet Archive to download this.";
    else {
        d.downloadUrl = url;
        // A file of the item itself (not one inside a zip) is in the item's torrent; login-only items have none.
        const bool itemFile = std::any_of(item.files.begin(), item.files.end(), [&](const File& f) { return f.name == path; });
        if (item.hasTorrent && !item.restricted && itemFile && url == downloadUrl(item.id, path)) {
            d.torrentUrl = downloadUrl(item.id, item.id + "_archive.torrent");
            d.torrentFile = path;
        }
        if (folder.empty()) d.downloadNote = "Plunder can't tell which console this file is for. Pick one to download it.";
    }
    return d;
}

namespace {
// Consoles the Trimui build can't play: no folder there (the file shows why it can't
// be downloaded); Knulli and Android save them like any other console.
bool trimuiCantPlay(const std::string& folder) {
    static const std::set<std::string> ids = {"PS2", "PS3", "PS4", "PSV", "GAMECUBE", "WII", "WIIU", "SWITCH", "3DS",
                                              "XBOX", "XBOX360", "JAGUAR", "NEOCD", "APPLE2", "APPLE2GS", "BBC", "CDI", "ZX81"};
    return Blacklist::Enabled() && ids.count(folder);
}
}  // namespace

std::string ArchiveScraper::GuessFolder(const std::string& filePath, const std::string& packTitle, const std::string& emulator) {
    std::string folder = guessFolder(filePath, packTitle, emulator);
    return trimuiCantPlay(folder) ? "" : folder;
}

std::string ArchiveScraper::guessFolder(const std::string& filePath, const std::string& packTitle, const std::string& emulator) {
    std::string folder = folderFromExtension(extension(filePath));
    if (!folder.empty()) return folder;
    size_t slash = filePath.find_last_of('/');
    std::string around = slash == std::string::npos ? "" : filePath.substr(0, slash);   // folders and zips around it
    for (const std::string& text : {around, packTitle}) {
        folder = folderFromText(text);
        if (!folder.empty()) return folder == "-" ? "" : folder;
    }
    if (const ConsoleDef* c = consoleForEmulator(emulator)) return c->folder;
    folder = folderFromText(withoutExtension(basename(filePath)));
    return folder == "-" ? "" : folder;
}

std::string ArchiveScraper::FolderForEmulator(const std::string& emulator) {
    const ConsoleDef* c = consoleForEmulator(emulator);
    return c ? c->folder : "";
}

std::string ArchiveScraper::LabelForEmulator(const std::string& emulator) {
    const ConsoleDef* c = consoleForEmulator(emulator);
    return c ? c->label : "";
}

// ---- Fetching ---------------------------------------------------------------------------------

bool ArchiveScraper::item(const std::string& id, Item& out) {
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        auto it = items_.find(id);
        if (it != items_.end()) { out = it->second; return true; }
    }
    if (!ParseItem(fetch(kBase + "/metadata/" + id), out)) return false;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (items_.size() >= 16) items_.clear();
    items_[id] = out;
    return true;
}

bool ArchiveScraper::zipListing(const std::string& url, std::vector<std::pair<File, std::string>>& out) {
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        auto it = zips_.find(url);
        if (it != zips_.end()) { out = it->second; return true; }
    }
    std::string html = fetch(url);
    if (html.empty()) return false;
    out = ParseZipListing(html);
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (zips_.size() >= 8) zips_.clear();
    zips_[url] = out;
    return true;
}

// The list is fixed, so it shows instantly. (No game counts: archive.org
// throttles bursts, and 26 count requests took ~15 s.)
std::vector<ListItem> ArchiveScraper::fetchConsoles() {
    std::vector<ListItem> out;
    ListItem packs;
    packs.label = kPacksLabel;
    packs.downloadUrl = searchUrl(packsQuery());
    out.push_back(packs);
    for (const auto& c : consoles()) {
        if (!shown(c)) continue;
        ListItem it;
        it.label = c.label;
        it.downloadUrl = searchUrl(consoleQuery(c));
        out.push_back(it);
    }
    return out;
}

std::pair<std::vector<ListItem>, PaginationInfo> ArchiveScraper::fetchGames(const std::string& url, int page) {
    PaginationInfo pagination;
    pagination.baseUrl = url;
    pagination.currentPage = page;
    pagination.totalPages = 1;
    const bool loggedIn = ArchiveAccount::IsLoggedIn();

    // A console or the ROM packs: IA search.
    if (startsWith(url, kBase + "/search?")) {
        std::string query = Url::QueryParam(url, "query");
        bool packs = isPacksQuery(query);
        if (query.empty() || (long)(page - 1) * kPageSize >= kMaxResults) return {{}, pagination};
        std::string json = fetch(advancedSearchUrl(fullQuery(query, Url::QueryParam(url, "text"), loggedIn),
                                                   Url::QueryParam(url, "sort"), page, kPageSize));
        auto parsed = parseSearch(json, packs);
        long reachable = std::min<long>(parsed.second, kMaxResults);
        pagination.totalPages = std::max(page, (int)((reachable + kPageSize - 1) / kPageSize));
        return {parsed.first, pagination};
    }

    // A pack's files, or the files inside one of its zips.
    std::string id, rest;
    if (!splitDownloadUrl(url, id, rest)) return {{}, pagination};
    std::string text = Url::QueryParam(url, "text");
    std::vector<ListItem> all;
    if (rest.empty()) {
        Item it;
        if (!item(id, it)) return {{}, pagination};
        all = PackEntries(it);
    } else {
        std::string zipUrl = kBase + "/download/" + id + "/" + rest;
        Item it;
        long long zipSize = 0;
        if (item(id, it))
            for (const File& f : it.files) if (Url::EncodePath(f.name) == rest || f.name == Url::Decode(rest)) zipSize = f.size;
        ListItem whole;
        whole.label = "Download the whole zip" + (zipSize ? " · " + humanSize(zipSize) : std::string());
        whole.downloadUrl = zipUrl;
        whole.imagePath = imageFor(id);
        all.push_back(whole);
        std::vector<std::pair<File, std::string>> members;
        zipListing(zipUrl + "/", members);
        for (const auto& m : members) {
            ListItem g;
            g.label = withoutExtension(basename(m.first.name));
            g.size = humanSize(m.first.size);
            g.downloadUrl = m.second;
            g.imagePath = imageFor(id);
            all.push_back(g);
        }
    }
    if (!text.empty()) {
        std::vector<ListItem> kept;
        for (auto& g : all) if (matchesWords(g.label, text)) kept.push_back(g);
        all.swap(kept);
    }
    sliceToPage(all, page, pagination);
    return {all, pagination};
}

GameDetails ArchiveScraper::fetchGameDetails(const std::string& url) {
    const bool loggedIn = ArchiveAccount::IsLoggedIn();
    const std::string details = kBase + "/details/";
    if (startsWith(url, details)) {
        std::string id = url.substr(details.size());
        id = id.substr(0, id.find_first_of("/?#"));
        Item it;
        return item(id, it) ? ItemDetails(it, loggedIn) : GameDetails{};
    }
    std::string id, rest;
    Item it;
    if (!splitDownloadUrl(url, id, rest) || rest.empty() || !item(id, it)) return {};
    std::string path = Url::Decode(rest);
    long long size = 0;
    for (const File& f : it.files) if (f.name == path) size = f.size;
    size_t zipEnd = lower(rest).find(".zip/");
    if (!size && zipEnd != std::string::npos) {   // a file inside a zip: its size is on the zip's page
        std::vector<std::pair<File, std::string>> members;
        if (zipListing(kBase + "/download/" + id + "/" + rest.substr(0, zipEnd + 4) + "/", members))
            for (const auto& m : members) if (m.second == url) size = m.first.size;
    }
    return FileDetails(it, path, size, url, loggedIn);
}

std::vector<FilterField> ArchiveScraper::filterFields() const {
    return {{"Sort by", {"Most downloaded", "Title A-Z", "Newest"}}};
}

std::pair<std::vector<ListItem>, PaginationInfo> ArchiveScraper::filterGames(const std::string& consoleUrl, const std::string& search,
                                                                             const std::vector<int>& choices, int page) {
    std::string base = consoleUrl.substr(0, consoleUrl.find('?'));
    if (opensList(base))   // inside a pack: filter its file names (always sorted by name)
        return fetchGames(search.empty() ? base : base + "?text=" + Url::EncodeQuery(search), page);
    int sort = choices.empty() ? 0 : std::max(0, std::min((int)sortOptions().size() - 1, choices[0]));
    return fetchGames(searchUrl(Url::QueryParam(consoleUrl, "query"), sortOptions()[sort], search), page);
}

std::vector<ListItem> ArchiveScraper::search(const std::string& query) {
    std::string json = fetch(advancedSearchUrl(fullQuery(allConsolesQuery(), query, ArchiveAccount::IsLoggedIn()), "", 1, kPageSize));
    return parseSearch(json, false).first;
}

bool ArchiveScraper::opensList(const std::string& url) const {
    std::string base = url.substr(0, url.find('?'));
    return startsWith(base, kBase + "/download/") && !base.empty() && base.back() == '/';
}

bool ArchiveScraper::listsCollections(const std::string& consoleUrl) const {
    return isPacksQuery(Url::QueryParam(consoleUrl, "query"));
}

bool ArchiveScraper::browseFromCatalog() const { return !ArchiveAccount::IsLoggedIn(); }

std::vector<ListItem> ArchiveScraper::fetchAllGames(const std::string& consoleUrl) {
    std::string query = Url::QueryParam(consoleUrl, "query");
    if (query.empty() || isPacksQuery(query)) return {};
    // Games with their download counts, so the catalog lists the most downloaded
    // first, like the app's default "Most downloaded" sort.
    std::vector<std::pair<long long, ListItem>> all;
    std::string cursor;
    for (int round = 0; round < 50; ++round) {
        std::string url = kBase + "/services/search/v1/scrape?fields=identifier,title,emulator,downloads&count=10000&q=" +
                          Url::EncodeQuery(fullQuery(query, "", false)) + (cursor.empty() ? "" : "&cursor=" + Url::EncodeQuery(cursor));
        std::string json = fetchBulk(url);
        auto page = parseSearch(json, false).first;
        // A failed request mid-way (archive.org throttles) would cut the console short.
        for (int retry = 0; retry < 3 && page.empty() && !cursor.empty(); ++retry) {
            std::this_thread::sleep_for(std::chrono::seconds(5 * (retry + 1)));
            json = fetchBulk(url);
            page = parseSearch(json, false).first;
        }
        if (page.empty()) break;
        std::vector<long long> downloads;
        json_object* root = json_tokener_parse(json.c_str());
        json_object* items = nullptr;
        if (root && json_object_object_get_ex(root, "items", &items) && json_object_is_type(items, json_type_array)) {
            for (size_t i = 0; i < json_object_array_length(items); ++i) {
                json_object* d = nullptr;
                json_object* item = json_object_array_get_idx(items, i);
                downloads.push_back(json_object_object_get_ex(item, "downloads", &d) ? json_object_get_int64(d) : 0);
            }
        }
        for (size_t i = 0; i < page.size(); ++i)
            all.push_back({downloads.size() == page.size() ? downloads[i] : 0, page[i]});
        cursor = jsonText(root, "cursor");
        if (root) json_object_put(root);
        if (cursor.empty()) break;
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<ListItem> games;
    games.reserve(all.size());
    for (auto& entry : all) games.push_back(std::move(entry.second));
    return games;
}
