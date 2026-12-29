// Scraper tests: run the real site definitions on saved pages (tests/fixtures)
// and check what they extract. When a site changes its layout, re-save the page
// (see tests/README.md) and these show exactly what broke.
//
// Build & run from the repo root: tests/run.sh
#include <algorithm>
#include "../src/scraper/Sites.h"
#include "scraper/Hexrom/include/HexromScraper.h"
#include "scraper/Romspedia/include/RomspediaScraper.h"
#include "app/consolePolicies/ConsoleFolderMap.h"
#include "scraper/GithubReleases/include/GitHubReleasesScraper.h"
#include "scraper/Archive/include/ArchiveScraper.h"
#include "scraper/Archive/include/ArchiveAccount.h"
#include "scraper/Vimm/include/VimmScraper.h"
#include "scraper/Vimm/include/VimmAccount.h"
#include "scraper/ConsoleRoms/include/ConsoleRomsScraper.h"
#include "scraper/FitGirl/include/FitGirlScraper.h"
#include "scraper/X1337/include/X1337Scraper.h"
#include "net/Http.h"
#include "scraper/engine/Blacklist.h"
#include "scraper/engine/Url.h"

#include <mutex>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>

namespace {
int g_failures = 0, g_checks = 0;

void check(bool ok, const std::string& what, const std::string& detail = "") {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("  FAIL %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
}
void checkEq(const std::string& actual, const std::string& expected, const std::string& what) {
    check(actual == expected, what, "expected \"" + expected + "\", got \"" + actual + "\"");
}
void checkPrefix(const std::string& actual, const std::string& prefix, const std::string& what) {
    check(actual.compare(0, prefix.size(), prefix) == 0, what, "expected to start with \"" + prefix + "\", got \"" + actual.substr(0, 80) + "\"");
}
void checkCount(size_t actual, size_t expected, const std::string& what) {
    check(actual == expected, what, "expected " + std::to_string(expected) + ", got " + std::to_string(actual));
}

std::string fixture(const std::string& name) {
    std::ifstream f("tests/fixtures/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    if (ss.str().empty()) std::printf("  missing fixture %s (run from the repo root)\n", name.c_str());
    return ss.str();
}

const ListItem* find(const std::vector<ListItem>& items, const std::string& label) {
    for (const auto& i : items) if (i.label == label) return &i;
    return nullptr;
}

void test(const char* name, const std::function<void()>& body) {
    int before = g_failures;
    body();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", name);
}
}  // namespace

int main() {
    HexromScraper hexrom;
    RomspediaScraper romspedia;

    // ---- Hexrom -----------------------------------------------------------------------
    test("hexrom: consoles", [&] {
        auto consoles = hexrom.parseConsoles(fixture("hexrom/consoles.html"));
        checkCount(consoles.size(), 45, "consoles after blacklist (99 on the page)");
        const ListItem* gba = find(consoles, "GBA ROMs (1963)");
        check(gba != nullptr, "GBA listed with its count");
        if (gba) checkEq(gba->downloadUrl, "https://hexrom.com/roms/gameboy-advance/", "GBA url");
        check(find(consoles, "Nintendo 3DS Roms (564)") == nullptr, "3DS blacklisted");
    });
    test("hexrom: game list", [&] {
        auto page = hexrom.parseCards(fixture("hexrom/list_gba.html"), hexrom.definition().games);
        checkCount(page.first.size(), 12, "games on the page");
        checkCount(page.second, 164, "page count");
        if (!page.first.empty()) checkEq(page.first[0].label, "Pokemon Infinite Fusion", "first game");
        const ListItem* fr = find(page.first, "Pokemon FireRed");
        check(fr != nullptr, "FireRed listed");
        if (fr) {
            checkEq(fr->downloadUrl, "https://hexrom.com/pokemon-fire-red/", "FireRed page");
            checkEq(fr->imagePath, "https://hexrom.com/wp-content/uploads/2025/04/Pokemon-FireRed.webp", "FireRed cover (lazy-load data-src)");
        }
        check(find(page.first, "Pokemon Sword & Shield") != nullptr, "entities decoded in titles");
    });
    // Hexrom's layout of December 2026: the cards are <article>s, the page links in a <nav>,
    // the covers in src (no lazy-load data-src).
    test("hexrom: game list (article cards)", [&] {
        auto page = hexrom.parseCards(fixture("hexrom/list_amiga.html"), hexrom.definition().games);
        checkCount(page.first.size(), 12, "games on the page");
        checkCount(page.second, 326, "page count");
        if (!page.first.empty()) {
            checkEq(page.first[0].label, "ThunderCats", "first game");
            checkEq(page.first[0].downloadUrl, "https://hexrom.com/thundercats/", "its page");
            checkEq(page.first[0].imagePath, "", "Hexrom's 'no cover' picture dropped (the app shows the site logo)");
        }
        const ListItem* withCover = nullptr;
        for (const auto& g : page.first) if (!g.imagePath.empty()) { withCover = &g; break; }
        check(withCover && withCover->imagePath.rfind("https://hexrom.com/", 0) == 0, "real covers kept (src)");
    });
    // The filter form's values: Hexrom ignores "Ascending" (and sorts descending) — it takes ASC/DESC.
    test("hexrom: filter url", [&] {
        const auto& f = hexrom.definition().filters;
        checkEq(f.url("https://hexrom.com/roms/gameboy-advance/", "zelda", {4, 1, 0, 0}),
                "https://hexrom.com/roms/gameboy-advance/?search=zelda&genre=&region=Europe&sort_by=title&order=ASC",
                "Europe, by title, ascending");
        checkEq(f.url("https://hexrom.com/roms/gameboy-advance/", "", {0, 2, 1, 3}),
                "https://hexrom.com/roms/gameboy-advance/?search=&genre=Fighting&region=&sort_by=views&order=DESC",
                "Fighting, most popular, descending");
    });
    test("hexrom: game details (December 2026 page)", [&] {
        GameDetails d = hexrom.parseDetails(fixture("hexrom/details_thundercats.html"));
        checkEq(d.title, "ThunderCats", "title");
        check(!d.consoleName.empty(), "console");
        checkEq(hexrom.parseDownloadLink(fixture("hexrom/download_thundercats.html")),
                "http://dl4.hexrom.com/rom/amiga500/thundercats-1988-elite-cr-defjam-ccs-_hexrom.com_.zip", "archive link");
    });
    test("hexrom: game details", [&] {
        GameDetails d = hexrom.parseDetails(fixture("hexrom/details_firered.html"));
        checkEq(d.title, "Pokemon FireRed", "title");
        checkEq(d.consoleName, "GBA ROMs", "console (first link of the cell)");
        checkEq(d.fileSize, "5 MB", "size");
        checkEq(d.releaseDate, "29 Apr 2025", "release");
        checkEq(d.language, "USA", "region");
        checkEq(d.genre, "Role Playing", "genre");
        check(!d.downloads.empty(), "downloads");
        checkPrefix(d.about, "Pokemon FireRed ROM brings back", "description (not the 'Download Rom' label)");
        checkEq(d.iconUrl, "https://hexrom.com/wp-content/uploads/2025/04/Pokemon-FireRed.webp", "cover");
    });
    test("hexrom: download link", [&] {
        checkEq(hexrom.parseDownloadLink(fixture("hexrom/download_firered.html")),
                "https://s1.hexrom.com/rom/gba/Pokemon_FireRed_Version_%5Bhexrom.com%5D.zip", "archive link");
        checkEq(hexrom.definition().download.pageUrl("https://hexrom.com/pokemon-fire-red/"),
                "https://hexrom.com/pokemon-fire-red/download/", "download page url");
    });
    test("hexrom: site search", [&] {
        auto results = hexrom.parseCards(fixture("hexrom/search_minish.html"), hexrom.definition().search).first;
        checkCount(results.size(), 5, "result cards (games, emulators, blog post)");
        const ListItem* minish = find(results, "The Legend Of Zelda – The Minish Cap");
        check(minish != nullptr, "Minish Cap found");
        if (minish) {
            checkEq(minish->console, "GBA", "console line");
            checkEq(minish->downloadUrl, "https://hexrom.com/the-legend-of-zelda-the-minish-cap-rom/", "game page");
            checkEq(minish->imagePath, "https://hexrom.com/images/icon/n/Legend%20Of%20Zelda,%20The%20-%20The%20Minish%20Cap.jpg",
                    "cover with spaces/commas in the file name, encoded");
        }
    });
    test("hexrom: page and search URLs", [&] {
        auto& d = hexrom.definition();
        checkEq(d.pageUrl("https://hexrom.com/roms/gameboy-advance/", 1), "https://hexrom.com/roms/gameboy-advance/", "page 1");
        checkEq(d.pageUrl("https://hexrom.com/roms/gameboy-advance/", 3), "https://hexrom.com/roms/gameboy-advance/page/3/", "page 3");
        checkEq(d.pageUrl("https://hexrom.com/roms/gameboy-advance/page/1/?search=zelda&genre=", 2),
                "https://hexrom.com/roms/gameboy-advance/page/2/?search=zelda&genre=", "filter url keeps its query");
        checkEq(d.searchUrl("zelda minish"), "https://hexrom.com/?s=zelda+minish", "search url");
    });

    // ---- Romspedia ----------------------------------------------------------------------
    test("romspedia: consoles", [&] {
        auto consoles = romspedia.parseConsoles(fixture("romspedia/consoles.html"));
        // 61: the old regex scraper showed 62 because it mangled "SAM Coupé ROMs" into
        // "SAM Coup ROMs", which slipped past the blacklist entry for it.
        checkCount(consoles.size(), 61, "consoles after blacklist (131 on the page)");
        check(find(consoles, "SAM Coupé ROMs") == nullptr, "SAM Coupé blacklisted (accent read correctly)");
        const ListItem* gba = find(consoles, "GBA ROMs");
        check(gba != nullptr, "GBA listed");
        if (gba) checkEq(gba->downloadUrl, "https://www.romspedia.com/roms/gameboy-advance", "GBA url (relative link resolved)");
        check(find(consoles, "PS2 ROMs") == nullptr, "PS2 blacklisted");
    });
    test("romspedia: game list", [&] {
        auto page = romspedia.parseCards(fixture("romspedia/list_gba.html"), romspedia.definition().games);
        checkCount(page.first.size(), 47, "unique games (50 cards, 3 repeated; old regex found 25)");
        checkCount(page.second, 41, "last page (from the \">>\" link)");
        const ListItem* em = find(page.first, "Pokemon Emerald");
        check(em != nullptr, "Emerald listed (title without ' ROM')");
        if (em) {
            checkEq(em->downloadUrl, "https://www.romspedia.com/roms/gameboy-advance/pokemon-emerald-usa", "Emerald page");
            checkEq(em->imagePath, "https://static.romspedia.com/webp/roms/pokemon-emerlad-cover-340x483.webp",
                    "real cover, not the commented-out thumbnail");
        }
    });
    test("romspedia: site search", [&] {
        auto results = romspedia.parseCards(fixture("romspedia/search_pokemon.html"), romspedia.definition().search).first;
        checkCount(results.size(), 17, "unique results (18 cards)");
        if (!results.empty()) {
            checkEq(results[0].label, "Pokemon X", "first result");
            checkEq(results[0].console, "3DS", "console tag");
            checkEq(results[0].downloadUrl, "https://www.romspedia.com/roms/nintendo-3ds/pokemon-x-game", "game page (card is the link)");
        }
    });
    test("romspedia: game details", [&] {
        GameDetails d = romspedia.parseDetails(fixture("romspedia/details_emerald.html"));
        checkEq(d.title, "Pokemon Emerald", "title (' ROM Download' removed)");
        checkEq(d.consoleName, "GBA", "console");
        checkEq(d.fileSize, "6.65MB", "size");
        checkEq(d.genre, "Role-Playing", "genre (Category)");
        checkEq(d.language, "Japanese", "region (never read before)");
        checkEq(d.releaseDate, "2004", "release year");
        check(!d.downloads.empty(), "downloads");
        check(d.about.size() > 200, "description", std::to_string(d.about.size()) + " chars");
    });
    test("romspedia: download link", [&] {
        checkEq(romspedia.parseDownloadLink(fixture("romspedia/download_emerald.html")),
                "https://downloads.romspedia.com/roms/1986%20-%20Pokemon%20Emerald%20(U)(TrashMan).zip", "archive link, spaces encoded");
        checkEq(romspedia.definition().download.pageUrl("https://www.romspedia.com/roms/gameboy-advance/pokemon-emerald-usa"),
                "https://www.romspedia.com/roms/gameboy-advance/pokemon-emerald-usa/download", "download page url");
    });
    test("romspedia: page and search URLs", [&] {
        auto& d = romspedia.definition();
        checkEq(d.pageUrl("https://www.romspedia.com/roms/gameboy-advance", 2), "https://www.romspedia.com/roms/gameboy-advance/page/2/", "list page 2");
        std::string s = d.searchUrl("pokemon emerald");
        checkEq(s, "https://www.romspedia.com/search?search_term_string=pokemon+emerald", "search url");
        checkEq(d.pageUrl(s, 2), s + "&currentpage=2", "search page 2");
        checkEq(d.pageUrl(s + "&currentpage=5", 1), s, "search page 1 drops an old page number");
        check(d.isSearchUrl(s) && !d.isSearchUrl("https://www.romspedia.com/roms/gameboy-advance"), "isSearchUrl");
    });

    // ---- GitHub release notes -------------------------------------------------------------
    test("github: release notes", [&] {
        std::string notes = ParseGitHubReleaseNotes(fixture("github/releases.html"));
        check(notes.find("[H2]🧪 Plunder v2.4.0[/H]") != std::string::npos, "newest release heading");
        check(notes.find("[H2]🧪 Plunder v1.0.0 Beta[/H]") != std::string::npos, "oldest release heading");
        size_t separators = 0;
        for (size_t p = 0; (p = notes.find("\n---\n", p)) != std::string::npos; ++p) ++separators;
        checkCount(separators, 5, "separators between 6 releases");
        check(notes.find("- Game catalog:") != std::string::npos, "list items");
        checkEq(ParseGitHubReleaseNotes("<html><body>nothing</body></html>"), "No release notes found.", "empty page");
    });

    // ---- Helpers ------------------------------------------------------------------------------
    test("url helpers", [&] {
        checkEq(Url::Absolute("/roms/gba", "https://x.com"), "https://x.com/roms/gba", "root-relative");
        checkEq(Url::Absolute("roms/gba", "https://x.com"), "https://x.com/roms/gba", "relative");
        checkEq(Url::Absolute("//cdn.x.com/a.png", "https://x.com"), "https://cdn.x.com/a.png", "protocol-relative");
        checkEq(Url::FromAttribute("https://a/1.webp 340w, https://a/2.webp 680w", true), "https://a/1.webp", "srcset first candidate");
        checkEq(Url::FromAttribute("https://static.x.com\t\t\t/webp/a.webp", false), "https://static.x.com/webp/a.webp", "tabs removed");
        checkEq(Url::EncodeUnsafe("https://x/a b%20c.zip"), "https://x/a%20b%20c.zip", "spaces encoded, escapes kept");
        checkEq(Url::EncodeQuery("zelda & link"), "zelda+%26+link", "query encoding");
        checkEq(Url::EncodePath("ROMs/Game Boy (USA).zip"), "ROMs/Game%20Boy%20%28USA%29.zip", "path encoding keeps /");
        checkEq(Url::Decode("Super%20Mario%20World.sfc"), "Super Mario World.sfc", "decode");
        checkEq(Url::Decode("a+b", true), "a b", "decode query plus");
        checkEq(Url::QueryParam("https://x/search?query=emulator%3A%28gba%29&sort=-downloads", "query"), "emulator:(gba)", "query param");
        checkEq(Url::QueryParam("https://x/search?query=a&sort=-downloads", "sort"), "-downloads", "second param");
        checkEq(Url::QueryParam("https://x/search?query=a", "text"), "", "missing param");
    });
    test("blacklist", [&] {
        checkEq(Blacklist::Normalize("GBA ROMs (1963)"), "gba", "normalize");
        checkEq(Blacklist::Normalize("PS2 ROMs &amp; ISOs (124)"), Blacklist::Normalize("PS2 ROMs & ISOs (124)"), "entities don't matter");
        check(Blacklist::Contains("Romspedia", "PS2 ROMs", false), "Romspedia section");
        check(!Blacklist::Contains("Romspedia", "GBA ROMs", false), "GBA allowed");
    });
    test("full access (Knulli / Android: every console)", [&] {
        Blacklist::SetEnabled(false);
        check(!Blacklist::Contains("Romspedia", "PS2 ROMs", false), "nothing hidden");
        check(!Blacklist::Hides("Hexrom", "PS2 ROMs & ISOs (124)"), "Hexrom too");
        checkEq(getFolderForScrapedConsole("PS2 ROMs"), "PS2", "PS2");
        checkEq(getFolderForScrapedConsole("Nintendo Wii (WII) (1119)"), "WII", "Wii");
        checkEq(getFolderForScrapedConsole("Wii U ROMs"), "WIIU", "Wii U");
        checkEq(getFolderForScrapedConsole("Apple II (A2) (1264)"), "APPLE2", "Apple II isn't Atari 2600");
        checkEq(getFolderForScrapedConsole("PC (1)"), "PC", "PC isn't PC Engine");
        checkEq(getFolderForScrapedConsole("Sega Pico (SP) (63)"), "PICO", "Pico isn't PSP");
        checkEq(getFolderForScrapedConsole("Wang VS ROMs"), "@wangvs", "unknown console: own folder");
        checkEq(getFolderForScrapedConsole("GBA ROMs"), "GBA", "known consoles unchanged");
        checkEq(ArchiveScraper::GuessFolder("Sony - PlayStation 2/Game.iso", "Redump PS2", ""), "PS2", "IA: PS2 pack");
        checkEq(ArchiveScraper::GuessFolder("Game.nsp", "", ""), "SWITCH", "IA: Switch file");
        checkEq(ArchiveScraper::GuessFolder("Nintendo - GameCube/Game.iso", "", ""), "GAMECUBE", "IA: GameCube isn't Neo Geo Pocket Color");
        Blacklist::SetEnabled(true);   // the Trimui build
        checkEq(ArchiveScraper::GuessFolder("Sony - PlayStation 2/Game.iso", "Redump PS2", ""), "", "Trimui: PS2 not playable");
        checkEq(getFolderForScrapedConsole("Wang VS ROMs"), "", "Trimui: no folder for unknown consoles");
        checkEq(getFolderForScrapedConsole("Apple II (A2) (1264)"), "APPLE2", "Trimui: Apple II still not Atari 2600");
    });


    // ---- Internet Archive (JSON API) ---------------------------------------------------
    ArchiveScraper archive;
    const std::string ia = "https://archive.org";
    test("archive: console search results", [&] {
        auto parsed = archive.parseSearch(fixture("archive/search_gba.json"), false);
        checkCount(parsed.first.size(), 48, "one page of games");
        check(parsed.second == 494, "total matches", std::to_string(parsed.second));
        if (parsed.first.empty()) return;
        const ListItem& g = parsed.first[0];
        checkEq(g.label, "Pok\xC3\xA9mon FireRed Version", "title keeps accents");
        checkEq(g.downloadUrl, ia + "/details/pokemon-fire-red-version_202308", "game url");
        checkEq(g.imagePath, ia + "/services/img/pokemon-fire-red-version_202308", "cover");
        checkEq(g.console, "Game Boy Advance", "console label from the emulator tag");
    });
    test("archive: one game", [&] {
        ArchiveScraper::Item item;
        check(ArchiveScraper::ParseItem(fixture("archive/item_game.json"), item), "item parsed");
        checkCount(item.files.size(), 1, "only the ROM is kept (screenshot, metadata dropped)");
        GameDetails d = ArchiveScraper::ItemDetails(item, false);
        checkEq(d.title, "Pok\xC3\xA9mon FireRed Version", "title");
        checkEq(d.downloadUrl, ia + "/download/pokemon-fire-red-version_202308/PokemonFireRedVersion.gba", "download url");
        checkEq(d.mappedFolder, "GBA", "folder from the emulator tag");
        checkEq(d.fileSize, "16 MB", "size");
        checkEq(d.releaseDate, "2004", "year");
        check(d.downloadNote.empty(), "free item: nothing blocks the download");
        check(item.hasTorrent, "the item lists its torrent");
        checkEq(d.torrentUrl, ia + "/download/pokemon-fire-red-version_202308/pokemon-fire-red-version_202308_archive.torrent",
                "torrent beside the download");
        checkEq(d.torrentFile, "PokemonFireRedVersion.gba", "the ROM's path in the torrent");
        checkPrefix(d.about, "Pok\xC3\xA9mon FireRed takes the player into the world of Kanto on a mission to catch all of the 350",
                    "HTML description: line breaks inside a paragraph become spaces");
    });
    test("archive: Android-only consoles", [&] {
        ArchiveScraper archive;
        auto labels = [&] {
            std::vector<std::string> out;
            for (const ListItem& c : archive.fetchConsoles()) out.push_back(c.label);
            return out;
        };
        auto has = [](const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); };
        std::vector<std::string> trimui = labels();   // blacklist on, Android-only off
        checkCount(trimui.size(), 26, "Trimui: packs + 25 consoles");
        check(!has(trimui, "Windows") && !has(trimui, "DOS"), "Trimui: no Windows / DOS");
        Blacklist::SetEnabled(false);
        checkCount(labels().size(), 26, "Knulli: the same 26");
        check(Blacklist::Hides("Internet Archive", "Windows"), "Knulli hides Windows (catalog too)");
        Blacklist::SetAndroidOnlyShown(true);
        std::vector<std::string> android = labels();
        checkCount(android.size(), 42, "Android: 16 more");
        check(has(android, "Windows") && has(android, "Commodore 64") && has(android, "Flash"), "Android: Windows, C64, Flash");
        check(!Blacklist::Hides("Internet Archive", "Windows"), "Android shows Windows");
        check(!Blacklist::Hides("Hexrom", "Amiga ROMs"), "Android-only lines never hide other sites' consoles");
        for (const ListItem& c : archive.fetchConsoles())
            if (c.label == "Windows") checkPrefix(Url::QueryParam(c.downloadUrl, "query"), "subject:(\"windows game\"", "Windows: by subject");

        ArchiveScraper::Item item;
        check(ArchiveScraper::ParseItem(fixture("archive/item_windows.json"), item), "Windows item parsed");
        GameDetails d = ArchiveScraper::ItemDetails(item, false);
        checkEq(d.consoleName, "Windows", "console from its subjects");
        checkEq(d.mappedFolder, "PC", "PC folder (\"windows\" on Android)");
        checkEq(d.downloadUrl, ia + "/download/HeroesofMightandMagicIITheSuccessionWars_1020/h2demo.zip", "the game's zip");

        Blacklist::SetAndroidOnlyShown(false);
        d = ArchiveScraper::ItemDetails(item, false);
        check(d.mappedFolder.empty() && !d.downloadUrl.empty(), "elsewhere: no folder, the page asks which console");
        Blacklist::SetEnabled(true);
    });
    test("archive: rom pack (free, one file per game)", [&] {
        ArchiveScraper::Item item;
        check(ArchiveScraper::ParseItem(fixture("archive/item_pack_neogeo.json"), item), "item parsed");
        auto entries = ArchiveScraper::PackEntries(item);
        checkCount(entries.size(), 119, "game files");
        if (entries.empty()) return;
        checkEq(entries[0].label, "2020bb · 4.3 MB", "sorted by name, size shown");
        checkEq(entries[0].downloadUrl, ia + "/download/neo-geo-aes-romset/2020bb.zip", "file url");
        check(!archive.opensList(entries[0].downloadUrl), "a game file opens its details");
        GameDetails d = ArchiveScraper::FileDetails(item, "kof2003.zip", 85700000, ia + "/download/neo-geo-aes-romset/kof2003.zip", false);
        checkEq(d.mappedFolder, "NEOGEO", "console from the pack title");
        checkEq(d.downloadUrl, ia + "/download/neo-geo-aes-romset/kof2003.zip", "download url");
        checkEq(d.torrentUrl, ia + "/download/neo-geo-aes-romset/neo-geo-aes-romset_archive.torrent", "pack file: the pack's torrent");
        checkEq(d.torrentFile, "kof2003.zip", "pack file: its path in the torrent");
    });
    test("archive: rom pack (login-only, one zip per console)", [&] {
        ArchiveScraper::Item item;
        check(ArchiveScraper::ParseItem(fixture("archive/item_pack_1g1r.json"), item), "item parsed");
        check(item.restricted, "login-only");
        auto entries = ArchiveScraper::PackEntries(item);
        checkCount(entries.size(), 64, "console zips");
        const ListItem* gba = nullptr;
        for (const auto& e : entries) if (e.label.find("Nintendo - Game Boy Advance") == 0) gba = &e;
        check(gba != nullptr, "GBA zip listed");
        if (gba) {
            checkEq(gba->label, "Nintendo - Game Boy Advance · 7.5 GB · open zip", "big zip can be opened");
            checkEq(gba->downloadUrl, ia + "/download/hearto-1g1r-collection/hearto_1g1r_collection/Nintendo%20-%20Game%20Boy%20Advance.zip/", "zip contents url");
            check(archive.opensList(gba->downloadUrl), "opens a list");
        }
        const std::string zip = "hearto_1g1r_collection/Nintendo - Game Boy Advance.zip";
        GameDetails out = ArchiveScraper::FileDetails(item, zip, 1, ia + "/download/x", false);
        check(out.downloadUrl.empty() && out.downloadNote.find("Log in") == 0, "logged out: login needed", out.downloadNote);
        GameDetails in = ArchiveScraper::FileDetails(item, zip, 1, ia + "/download/x", true);
        checkEq(in.downloadUrl, ia + "/download/x", "logged in: downloadable");
        check(in.torrentUrl.empty(), "login-only: no torrent");
        checkEq(in.mappedFolder, "GBA", "console from the zip name");
        GameDetails member = ArchiveScraper::FileDetails(item, zip + "/Metroid Fusion (USA).zip", 1, ia + "/download/y", true);
        checkEq(member.mappedFolder, "GBA", "file inside the GBA zip");
        checkEq(member.title, "Metroid Fusion (USA)", "title from the file name");
        check(member.torrentUrl.empty(), "a file inside a zip: no torrent");
        GameDetails zeebo = ArchiveScraper::FileDetails(item, "hearto_1g1r_collection/Zeebo - Zeebo.zip", 1, ia + "/download/z", true);
        check(zeebo.mappedFolder.empty() && !zeebo.downloadNote.empty(), "unknown console: no folder, says so", zeebo.downloadNote);
        checkEq(zeebo.downloadUrl, ia + "/download/z", "unknown console: still downloadable once a console is picked");
    });
    test("archive: files inside a zip", [&] {
        auto members = ArchiveScraper::ParseZipListing(fixture("archive/zip_listing.html"));
        checkCount(members.size(), 38, "games (the two .txt files skipped)");
        if (members.empty()) return;
        checkEq(members[0].first.name, "688 Attack Sub.zip", "name");
        check(members[0].first.size == 625851, "size");
        checkEq(members[0].second, ia + "/download/cylums-sega-genesis-rom-collection/Cylum%27s%20Sega%20Genesis%20ROM%20Collection%20%2802-16-2021%29.zip/688%20Attack%20Sub.zip", "member url");
    });
    test("archive: console guessing", [&] {
        checkEq(ArchiveScraper::GuessFolder("Pokemon Emerald.gba", "", ""), "GBA", "extension");
        checkEq(ArchiveScraper::GuessFolder("ROMs/Nintendo - Super Nintendo Entertainment System.zip", "", ""), "SFC", "No-Intro name");
        checkEq(ArchiveScraper::GuessFolder("Nintendo - Game Boy.zip", "", ""), "GB", "Game Boy (not Color/Advance)");
        checkEq(ArchiveScraper::GuessFolder("Riven.pbp", "Cylum's PlayStation ROM Collection", ""), "PS", "extension wins");
        checkEq(ArchiveScraper::GuessFolder("Some Game.chd", "Cylum's PlayStation ROM Collection", ""), "PS", "pack title");
        checkEq(ArchiveScraper::GuessFolder("Game.iso", "Redump - Sony Playstation 2 - USA", ""), "", "PS2 isn't playable");
        checkEq(ArchiveScraper::GuessFolder("Atari - 2600.zip", "", ""), "ATARI2600", "Atari 2600");
        checkEq(ArchiveScraper::GuessFolder("Sega - Mega Drive - Genesis.zip", "", ""), "MD", "Mega Drive");
        checkEq(ArchiveScraper::GuessFolder("game.bin", "", "snes"), "SFC", "emulator tag");
        checkEq(ArchiveScraper::GuessFolder("Project EGG.zip", "1g1r", ""), "", "unknown");
    });
    test("archive: urls and filters", [&] {
        check(archive.listsCollections(ia + "/search?query=" + Url::EncodeQuery("x")) == false, "a console isn't a pack list");
        check(!archive.opensList(ia + "/details/abc"), "a game page isn't a list");
        check(archive.opensList(ia + "/download/abc/?text=zelda"), "a filtered pack list is a list");
        checkEq(ArchiveScraper::FolderForEmulator("megadriv"), "MD", "megadriv tag");
        checkEq(ArchiveScraper::FolderForEmulator("genesis"), "MD", "genesis tag");
        checkEq(ArchiveScraper::FolderForEmulator("dosbox"), "", "PC games aren't listed");
    });
    test("archive: login responses", [&] {
        std::string cookies, name, error;
        check(!ArchiveAccount::ParseLoginResponse(R"({"success":false,"values":{"reason":"account_not_found"},"version":1})", cookies, name, error),
              "unknown account fails");
        checkEq(error, "No Internet Archive account uses that email.", "message");
        error.clear();
        check(ArchiveAccount::ParseLoginResponse(
                  R"({"success":true,"values":{"cookies":{"logged-in-user":"me%40x.com; expires=Sat, 01-Jan-2028 00:00:00 GMT; path=/; domain=.archive.org","logged-in-sig":"abc123"},"screenname":"Me","s3":{"access":"a","secret":"b"}},"version":1})",
                  cookies, name, error), "success parsed", error);
        checkEq(name, "Me", "screen name");
        check(cookies.find(".archive.org\tTRUE\t/\tTRUE\t0\tlogged-in-user\tme%40x.com\n") != std::string::npos, "user cookie, attributes dropped", cookies);
        check(cookies.find("logged-in-sig\tabc123\n") != std::string::npos, "signature cookie");
        check(cookies.find("secret") == std::string::npos && cookies.find("\tb\n") == std::string::npos, "S3 keys not stored");
        checkEq(ArchiveAccount::CookieFileFor("https://hexrom.com/x"), "", "never sent to other sites");
        checkEq(ArchiveAccount::CookieFileFor("https://evilarchive.org/x"), "", "look-alike host");
    });

    // ---- Vimm's Lair ----------------------------------------------------------------------
    VimmScraper vimm;
    test("vimm: consoles", [&] {
        auto consoles = vimm.parseConsoles(fixture("vimm/consoles.html"));
        checkCount(consoles.size(), 25, "consoles and handhelds a Trimui can play (39 on the page)");
        check(find(consoles, "PlayStation 2") == nullptr, "PS2 hidden on the Trimui");
        const ListItem* gba = find(consoles, "Game Boy Advance");
        check(gba != nullptr, "GBA listed under its full name");
        if (gba) checkEq(gba->downloadUrl, "https://vimm.net/vault/GBA", "GBA url");
        check(find(consoles, "Nintendo Entertainment System") != nullptr, "the site's \"Nintendo\" is the NES");
        // Every console maps to a ROM folder.
        for (const auto& c : consoles) check(!getFolderForScrapedConsole(c.label).empty(), "folder for " + c.label);
        checkEq(getFolderForScrapedConsole("Game Boy Advance"), "GBA", "GBA folder");
        checkEq(getFolderForScrapedConsole("Nintendo Entertainment System"), "FC", "NES folder");
        checkEq(getFolderForScrapedConsole("PlayStation"), "PS", "PS1 folder");
        checkEq(getFolderForScrapedConsole("PlayStation Portable"), "PSP", "PSP folder (not PS1)");
        checkEq(getFolderForScrapedConsole("TurboGrafx-CD"), "TURBODUO", "TurboGrafx-CD folder");
        // Knulli / Android: all 39, each in its own folder.
        Blacklist::SetEnabled(false);
        auto all = vimm.parseConsoles(fixture("vimm/consoles.html"));
        checkCount(all.size(), 39, "every console on Knulli / Android");
        for (const auto& c : all) check(!getFolderForScrapedConsole(c.label).empty(), "folder for " + c.label);
        checkEq(getFolderForScrapedConsole("PlayStation 2"), "PS2", "PS2 folder (not PS1)");
        checkEq(getFolderForScrapedConsole("PlayStation 3"), "PS3", "PS3 folder");
        checkEq(getFolderForScrapedConsole("Xbox 360 (Digital)"), "XBOX360", "Xbox 360 digital");
        checkEq(getFolderForScrapedConsole("New Nintendo 3DS"), "3DS", "New 3DS");
        checkEq(getFolderForScrapedConsole("WiiWare"), "WII", "WiiWare");
        Blacklist::SetEnabled(true);
    });
    test("vimm: game list (one letter)", [&] {
        auto page = vimm.parseList(fixture("vimm/list_gba_a.html"));
        checkCount(page.first.size(), 44, "games on the A page");
        if (!page.first.empty()) {
            checkEq(page.first[0].label, "Ace Combat Advance", "first game");
            checkEq(page.first[0].downloadUrl, "https://vimm.net/vault/5033", "game page");
            checkEq(page.first[0].imagePath, "https://dl.vimm.net/image.php?type=box&id=5033", "box art");
            checkEq(page.first[0].rating, "7.7", "rating");
            checkEq(page.first[0].console, "", "no console column in a console's list");
        }
        const ListItem* ags = find(page.first, "AGS Aging Cartridge (Test Program)");
        check(ags != nullptr, "version links (?v=9.0) are games too");
        if (ags) checkEq(ags->downloadUrl, "https://vimm.net/vault/48160?v=9.0", "version link kept");
        auto sections = VimmScraper::SectionUrls("https://vimm.net/vault/GBA");
        checkCount(sections.size(), 27, "# and A-Z");
        checkEq(sections[0], "https://vimm.net/vault/?p=list&system=GBA&section=number", "# page");
        checkEq(sections[1], "https://vimm.net/vault/GBA/A", "A page");
    });
    test("vimm: search", [&] {
        auto page = vimm.parseList(fixture("vimm/search_mario.html"));
        check(page.first.size() > 50, "results", std::to_string(page.first.size()));
        checkCount(page.second, 4, "pages");
        if (!page.first.empty()) {
            checkEq(page.first[0].label, "2 Games in 1: Dr. Mario + Puzzle League", "first result");
            checkEq(page.first[0].console, "Game Boy Advance", "console from the System column");
        }
    });
    test("vimm: human check page", [&] {
        bool needsCheck = false;
        GameDetails d = vimm.parseDetails(fixture("vimm/details_check.html"), needsCheck);
        check(needsCheck, "recognized");
        checkEq(d.downloadUrl, "", "no link");
    });
    test("vimm: game details", [&] {
        bool needsCheck = true;
        GameDetails d = vimm.parseDetails(fixture("vimm/details_acecombat.html"), needsCheck);
        check(!needsCheck, "a real game page");
        checkEq(d.title, "Ace Combat Advance", "title");
        checkEq(d.consoleName, "Game Boy Advance", "console");
        checkEq(d.language, "USA, Europe", "regions");
        checkEq(d.releaseDate, "2005", "year");
        checkEq(d.fileSize, "1.94 MB", "size");
        checkEq(d.iconUrl, "https://dl.vimm.net/image.php?type=box&id=5033", "cover");
        checkEq(d.downloadUrl, "https://dl3.vimm.net/?mediaId=3868&token=TESTTOKEN%2B%2F%3D", "download link with the page's token");
        checkCount(d.moreDownloads.size(), 0, "one file");
        check(d.downloadNote.empty(), "nothing blocks the download", d.downloadNote);
    });
    test("vimm: multi-disc game", [&] {
        bool needsCheck = true;
        GameDetails d = vimm.parseDetails(fixture("vimm/details_ff7.html"), needsCheck);
        checkEq(d.title, "Final Fantasy VII", "title");
        checkEq(d.consoleName, "PlayStation", "console");
        checkEq(d.downloadUrl, "https://dl3.vimm.net/?mediaId=43962&token=TESTTOKEN%2B%2F%3D", "disc 1");
        checkCount(d.moreDownloads.size(), 2, "discs 2 and 3");
        if (d.moreDownloads.size() == 2) {
            checkEq(d.moreDownloads[0].url, "https://dl3.vimm.net/?mediaId=43963&token=TESTTOKEN%2B%2F%3D", "disc 2");
            checkEq(d.moreDownloads[1].url, "https://dl3.vimm.net/?mediaId=43964&token=TESTTOKEN%2B%2F%3D", "disc 3");
        }
        checkEq(d.fileSize, "1.28 GB", "all discs together");
    });
    test("vimm: session", [&] {
        checkEq(VimmAccount::ParseSessionId("0123456789abcdef0123456789abcdef"), "0123456789abcdef0123456789abcdef", "bare code");
        checkEq(VimmAccount::ParseSessionId(" PHPSESSID=0123456789abcdef0123456789abcdef; counted=1 "), "0123456789abcdef0123456789abcdef", "cookie line");
        checkEq(VimmAccount::ParseSessionId("PHPSESSID 0123456789abcdef0123456789abcdef"), "0123456789abcdef0123456789abcdef", "copied from a cookie table");
        checkEq(VimmAccount::ParseSessionId("hello"), "", "too short");
        checkEq(VimmAccount::ParseSessionId("0123456789abcdef0123456789abcdef\";rm"), "", "odd characters");
        check(VimmAccount::IsVimmUrl("https://dl3.vimm.net/?mediaId=1"), "download server");
        check(!VimmAccount::IsVimmUrl("https://notvimm.net/"), "look-alike host");
        check(!VimmAccount::IsVimmUrl("http://vimm.net/"), "https only");
        checkEq(VimmAccount::CookieFileFor("https://hexrom.com/x"), "", "never sent to other sites");
        checkEq(Http::DispositionFileName("attachment; filename=\"Final Fantasy VII (Europe) (Disc 1).7z\""),
                "Final Fantasy VII (Europe) (Disc 1).7z", "file name from Content-Disposition");
        checkEq(Http::DispositionFileName(" attachment; filename=\"../../evil.zip\""), "evil.zip", "no folders in the name");
        checkEq(Http::DispositionFileName("attachment; filename=a.zip; size=3"), "a.zip", "unquoted");
    });


    // ---- ConsoleRoms ----------------------------------------------------------------------
    ConsoleRomsScraper consoleroms;
    test("consoleroms: consoles (sitemap)", [&] {
        auto consoles = consoleroms.parseConsoleSitemap(fixture("consoleroms/consoles.xml"));
        checkCount(consoles.size(), 42, "consoles after blacklist (51 in the sitemap)");
        check(find(consoles, "PlayStation 2") == nullptr, "PS2 blacklisted");
        Blacklist::SetEnabled(false);
        checkCount(consoleroms.parseConsoleSitemap(fixture("consoleroms/consoles.xml")).size(), 51, "every console on Knulli/Android");
        Blacklist::SetEnabled(true);
        const ListItem* gba = find(consoles, "Game Boy Advance");
        check(gba != nullptr, "GBA listed");
        if (gba) checkEq(gba->downloadUrl, "https://www.consoleroms.com/roms/gba", "GBA url");
        check(find(consoles, "Neo Geo") != nullptr, "'new-geo' (sic) named Neo Geo");
        for (const ListItem& c : consoles)
            check(!getFolderForScrapedConsole(c.label).empty(), "ROM folder for " + c.label);
        checkEq(getFolderForScrapedConsole("Sega Genesis"), "MD", "Genesis -> MD");
        checkEq(getFolderForScrapedConsole("Famicom"), "FC", "Famicom -> FC");
        checkEq(getFolderForScrapedConsole("PlayStation"), "PS", "PlayStation -> PS");
        checkEq(getFolderForScrapedConsole("PlayStation Portable"), "PSP", "PSP -> PSP");
    });
    test("consoleroms: game list", [&] {
        auto page = consoleroms.parseCards(fixture("consoleroms/list_gba.html"), consoleroms.definition().games);
        checkCount(page.first.size(), 16, "games on the page");
        checkCount(page.second, 120, "highest page linked");
        const ListItem* em = find(page.first, "Pokemon Emerald");
        check(em != nullptr, "Emerald listed");
        if (em) {
            checkEq(em->downloadUrl, "https://www.consoleroms.com/roms/gba/pokemon-emerald", "Emerald page");
            checkEq(em->imagePath, "https://www.consoleroms.com/img/roms/thumbs/pokemon-emerlad-thumb.jpg", "cover");
        }
        auto& d = consoleroms.definition();
        checkEq(d.pageUrl("https://www.consoleroms.com/roms/gba", 3), "https://www.consoleroms.com/roms/gba/page/3", "page 3");
        checkEq(d.pageUrl("https://www.consoleroms.com/search?search_term_string=mario", 2),
                "https://www.consoleroms.com/search?search_term_string=mario&currentpage=2", "search page 2");
    });
    test("consoleroms: site search", [&] {
        auto results = consoleroms.parseCards(fixture("consoleroms/search_mario.html"), consoleroms.definition().search).first;
        checkCount(results.size(), 14, "results");
        if (!results.empty()) {
            checkEq(results[0].label, "Super Mario World", "first result");
            checkEq(results[0].console, "SNES", "console tag");
            checkEq(results[0].downloadUrl, "https://www.consoleroms.com/roms/snes/super-mario-world", "game page");
        }
    });
    test("consoleroms: game details", [&] {
        GameDetails d = consoleroms.parseDetails(fixture("consoleroms/details_emerald.html"));
        checkEq(d.title, "Pokemon Emerald", "title");
        checkEq(d.consoleName, "GBA", "console");
        checkEq(d.fileSize, "6.65MB", "size");
        checkEq(d.genre, "Role-Playing", "genre");
        checkEq(d.language, "Japanese", "region");
        checkEq(d.releaseDate, "2004", "year");
        check(!d.downloads.empty(), "downloads");
        check(d.about.size() > 100, "description", std::to_string(d.about.size()) + " chars");
        checkEq(d.iconUrl, "https://www.consoleroms.com/img/roms/pokemon-emerlad-cover.jpg", "cover");
    });
    test("consoleroms: download link", [&] {
        checkEq(consoleroms.parseDownloadLink(fixture("consoleroms/download_emerald.html")),
                "https://downloads.consoleroms.com/roms/1986%20-%20Pokemon%20Emerald%20(U)(TrashMan).zip", "zip link, spaces encoded");
        checkEq(consoleroms.definition().download.pageUrl("https://www.consoleroms.com/roms/gba/pokemon-emerald"),
                "https://www.consoleroms.com/roms/gba/pokemon-emerald/download", "download page url");
    });
    // ---- FitGirl Repacks ------------------------------------------------------------------
    FitGirlScraper fitgirl;
    const std::string fgHome = fixture("fitgirl/home.html");
    const std::string fgKingdom = "https://fitgirl-repacks.site/kingdom-two-crowns/";
    test("fitgirl: list", [&] {
        auto items = fitgirl.parseList(fgHome);
        for (const auto& i : items) check(i.label.compare(0, 16, "Upcoming Repacks") != 0, "no announcement", i.label);
        check(find(items, "Metaphor: ReFantazio Repack Updated") == nullptr, "update notice (no repack size) dropped");
        const ListItem* k = find(items, "Kingdom Two Crowns: Pharaoh Edition");
        check(k != nullptr, "Kingdom Two Crowns listed");
        if (k) {
            checkEq(k->downloadUrl, fgKingdom, "post url");
            checkEq(k->console, "Windows", "console");
            checkEq(k->imagePath, "https://i6.imageban.ru/out/2025/02/24/fd66e01754c24e949e87260a8e41e55e.jpg", "cover");
        }
        checkCount(items.size(), 3, "Metaphor, Kingdom, Guns of Eschaton");
        // Version and DLC suffixes are cut from labels ("&#8211; v..." and ", v... + DLC").
        check(find(items, "Guns of Eschaton: Pay to Lose Edition") != nullptr, "dash-version label cleaned");
        check(find(items, "Metaphor: ReFantazio \xE2\x80\x93 Atlus 35th Digital Anniversary Edition") != nullptr,
              "a dash not followed by a version stays");
        checkCount((size_t)fitgirl.parsePageCount(fgHome), 831, "pages");
    });
    test("fitgirl: search urls", [&] {
        // The list's own search (Y) runs the site's search, page by page.
        checkEq(FitGirlScraper::SearchUrl("journey home", 1), "https://fitgirl-repacks.site/?s=journey+home", "first page");
        checkEq(FitGirlScraper::SearchUrl("journey home", 3), "https://fitgirl-repacks.site/page/3/?s=journey+home", "later page");
    });
    test("fitgirl: search covers", [&] {
        // Search pages carry no pictures: each result's cover comes from its own post.
        std::vector<ListItem> items(2);
        items[0].downloadUrl = fgKingdom;
        items[1].downloadUrl = "https://fitgirl-repacks.site/has-a-cover/";
        items[1].imagePath = "https://example.com/kept.jpg";
        std::vector<std::string> asked;
        std::mutex m;
        fitgirl.fillCovers(items, [&](const std::string& url) {
            std::lock_guard<std::mutex> l(m);
            asked.push_back(url);
            return url == fgKingdom ? fgHome : std::string();
        });
        checkEq(items[0].imagePath, "https://i6.imageban.ru/out/2025/02/24/fd66e01754c24e949e87260a8e41e55e.jpg", "cover from the post");
        checkEq(items[1].imagePath, "https://example.com/kept.jpg", "a cover it has is kept");
        checkCount(asked.size(), 1, "only posts without a cover are fetched");
    });
    test("fitgirl: search", [&] {
        auto items = fitgirl.parseList(fixture("fitgirl/search.html"));
        check(!items.empty(), "results");
        if (!items.empty()) checkEq(items[0].downloadUrl, "https://fitgirl-repacks.site/hollow-knight-silksong/", "first result");
        if (!items.empty()) checkEq(items[0].label, "Hollow Knight: Silksong", "version cut from the label");
        for (const auto& i : items) {
            check(i.label.compare(0, 14, "Updates Digest") != 0, "no digest", i.label);
            check(i.label.compare(0, 12, "Updates List") != 0, "no updates list", i.label);
            checkEq(i.console, "Windows", "console");
        }
    });
    test("fitgirl: game", [&] {
        GameDetails d = fitgirl.parseGame(fgHome, fgKingdom);
        checkEq(d.title, "Kingdom Two Crowns: Pharaoh Edition", "title");
        checkEq(d.fileSize, "1.3 GB", "repack size");
        checkEq(d.downloadUrl, "https://fuckingfast.co/n9ppgxae4ldr#Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar", "first part");
        checkEq(d.downloadFileName, "Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar", "file name");
        checkCount(d.moreDownloads.size(), 0, "optional files left out");
        checkEq(d.downloadNote, "Extras not included (+0.5 GB)", "note");
        check(d.unpackTogether, "unpack together");
        checkEq(d.hostCheckUrl, d.downloadUrl, "host check");
        checkEq(d.consoleName, "Windows", "console");
        checkEq(d.iconUrl, "https://i6.imageban.ru/out/2025/02/24/fd66e01754c24e949e87260a8e41e55e.jpg", "cover");
        auto field = [&](const std::string& label) {
            for (const auto& f : d.fields) if (f.label == label) return f.value;
            return std::string("(missing)");
        };
        checkEq(field("Companies"), "Licorice, Noio, Raw Fury Games", "Companies");
        checkEq(field("Version"), "v2.4.6 + 9 DLCs/Bonuses", "Version");
        checkEq(field("Languages"), "RUS/ENG/MULTI11", "Languages");
        checkEq(field("Original size"), "6.6 GB", "Original size");
        checkEq(field("Repack size"), "1.3/1.8 GB", "Repack size");
        checkEq(field("Genres"), "Management, Strategy, Side, 2D, Retro look, Real-time", "Genres");
        // The torrent: the post's first magnet (1337x's), its &#038; read as &; FitGirl's optional files left out.
        checkPrefix(d.torrentUrl, "magnet:?xt=urn:btih:4324A0B144AF98947D340C0BCBFA07A45407DC9F&dn=Kingdom", "magnet");
        check(d.torrentUrl.find("&#038;") == std::string::npos && d.torrentUrl.find("&tr=") != std::string::npos, "trackers kept",
              d.torrentUrl.substr(0, 120));
        check(d.torrentSkip.size() == 1 && d.torrentSkip[0] == "fg-optional-", "optional files skipped");
    });
    test("fitgirl: multi-part game", [&] {
        GameDetails d = fitgirl.parseGame(fgHome, "https://fitgirl-repacks.site/metaphor-refantazio/");
        checkEq(d.title, "Metaphor: ReFantazio \xE2\x80\x93 Atlus 35th Digital Anniversary Edition", "title");
        checkEq(d.fileSize, "23.6 GB", "repack size");
        checkEq(d.downloadFileName, "Metaphor_ReFantazio_Changed_Setup_Files_Only_--_fitgirl-repacks.site_--_.rar", "first");
        checkCount(d.moreDownloads.size(), 13, "parts after the first");
        if (!d.moreDownloads.empty())
            checkEq(d.moreDownloads[0].fileName, "Metaphor_ReFantazio_--_fitgirl-repacks.site_--_.part01.rar", "second file");
        check(d.downloadUrl.find("fg-optional-") == std::string::npos, "first not optional");
        for (const auto& m : d.moreDownloads) {
            check(m.fileName.compare(0, 12, "fg-optional-") != 0, "no optional part", m.fileName);
            checkPrefix(m.url, "https://fuckingfast.co/", "part host");
        }
        check(d.downloadNote.empty(), "no extras note", d.downloadNote);
        // 1337x's magnet has no address here: RuTor's is used.
        checkPrefix(d.torrentUrl, "magnet:?xt=urn:btih:6f738737139564ae9afce750c0c5fea5f362fbd0", "the first magnet with an address");
    });
    test("fitgirl: only FuckingFast's own host", [&] {
        for (const char* host : {"https://fuckingfast.co.evil.tld/", "https://www.fuckingfast.com/", "http://fuckingfast.co/"}) {
            std::string html = fgHome;
            const std::string real = "https://fuckingfast.co/n9ppgxae4ldr#";
            size_t at = html.find(real);
            check(at != std::string::npos, "fixture link");
            if (at != std::string::npos) html.replace(at, real.size(), std::string(host) + "n9ppgxae4ldr#");
            GameDetails d = fitgirl.parseGame(html, fgKingdom);
            checkEq(d.downloadUrl, "", std::string("rejected: ") + host);
        }
    });
    test("fitgirl: no FuckingFast mirror", [&] {
        GameDetails d = fitgirl.parseGame(fixture("fitgirl/game_nofuckingfast.html"), fgKingdom);
        checkEq(d.title, "Kingdom Two Crowns: Pharaoh Edition", "title");
        checkEq(d.downloadUrl, "", "no download");
        checkEq(d.downloadNote, "No direct download (torrent only)", "note");
        checkPrefix(d.torrentUrl, "magnet:?xt=urn:btih:4324A0B144AF98947D340C0BCBFA07A45407DC9F", "torrent");
        check(d.hostCheckUrl.empty() && !d.unpackTogether, "no check, no unpack");
    });

    // ---- 1337x ------------------------------------------------------------------------------
    X1337Scraper x1337;
    const std::string xSearch = fixture("1337x/search.html"), xTorrent = fixture("1337x/torrent.html");
    const std::string xGame = "https://1337x.to/torrent/4773907/Super-Mario-3D-World-Bowser-s-Fury-v1-1-0-Yuzu-Emu-for-PC-MULTi11-FitGirl-Repack/";
    test("1337x: consoles", [&] {
        auto consoles = x1337.fetchConsoles();
        checkCount(consoles.size(), 14, "game systems (not Other)");
        if (!consoles.empty()) {
            checkEq(consoles[0].label, "Windows", "PC games first, as FitGirl's");
            checkEq(consoles[0].downloadUrl, "https://1337x.to/sub/10/1/", "its list");
        }
        // Each system's games go to its ROM folder.
        const std::pair<const char*, const char*> folders[] = {
            {"Switch", "SWITCH"}, {"3DS", "3DS"}, {"Nintendo DS", "NDS"}, {"Wii", "WII"}, {"GameCube", "GAMECUBE"},
            {"PlayStation", "PS"}, {"PlayStation 2", "PS2"}, {"PlayStation 3", "PS3"}, {"PSP", "PSP"},
            {"Xbox", "XBOX"}, {"Xbox 360", "XBOX360"}, {"Dreamcast", "DC"}};
        for (const auto& f : folders) {
            check(find(consoles, f.first) != nullptr, "listed", f.first);
            checkEq(getFolderForScrapedConsole(f.first), f.second, std::string("folder of ") + f.first);
        }
        check(find(consoles, "PS4") != nullptr, "PS4 listed (its page asks for the folder)");
        checkEq(X1337Scraper::ConsoleOfSub(82), "Switch", "sub 82");
        checkEq(X1337Scraper::ConsoleOfSub(17), "", "Other: not listed");
        checkEq(X1337Scraper::ConsoleOfSub(70), "", "not a game");
    });
    test("1337x: card labels", [&] {
        checkEq(X1337Scraper::CardLabel("Super Mario 3D World + Bowser's Fury (v1.1.0 + Yuzu Emu for PC, MULTi11) [FitGirl Repack]"),
                "Super Mario 3D World + Bowser's Fury (FitGirl)", "repack: version cut, repacker kept");
        checkEq(X1337Scraper::CardLabel("Elden Ring [DODI Repack]"), "Elden Ring (DODI)", "DODI");
        checkEq(X1337Scraper::CardLabel("Hell.Blood.Inferno.Retroshooter-EDGE"), "Hell Blood Inferno Retroshooter (EDGE)", "scene name");
        checkEq(X1337Scraper::CardLabel("Hollow_Knight_Silksong-RUNE"), "Hollow Knight Silksong (RUNE)", "underscores");
        checkEq(X1337Scraper::CardLabel("Sword.of.the.Sea.v1.6-RUNE"), "Sword of the Sea (RUNE)", "scene: version cut");
        checkEq(X1337Scraper::CardLabel("Virtue.and.a.Sledgehammer.Update.v1.0.1-RUNE"), "Virtue and a Sledgehammer (RUNE)", "scene: update cut");
        checkEq(X1337Scraper::CardLabel("The.Legend.of.Zelda.Breath.of.the.Wild.LL.REPACK-EDGE"), "The Legend of Zelda Breath of the Wild LL (EDGE)", "scene: REPACK cut");
        checkEq(X1337Scraper::CardLabel("Hades.II.Build.20251010-TENOKE"), "Hades II (TENOKE)", "scene: build cut");
        checkEq(X1337Scraper::CardLabel("Super Mario Bros. Wonder [SWITCH["), "Super Mario Bros. Wonder", "broken bracket");
        checkEq(X1337Scraper::CardLabel("Pok\xC3\xA9mon Legends: Z-A [SWITCH]"), "Pok\xC3\xA9mon Legends: Z-A", "a dash inside a spaced title stays");
        checkEq(X1337Scraper::CardLabel("[Tag] Only"), "[Tag] Only", "nothing before the bracket: kept");
    });
    test("1337x: list", [&] {
        auto items = x1337.parseList(xSearch);
        checkCount(items.size(), 3, "game torrents (the movie left out)");
        const ListItem* mario = find(items, "Super Mario 3D World + Bowser's Fury (FitGirl)");
        check(mario != nullptr, "repack listed");
        if (mario) {
            checkEq(mario->downloadUrl, xGame, "torrent page");
            checkEq(mario->console, "Windows", "console");
            checkEq(mario->size, "1.4 GB", "size (not the hidden seeders)");
        }
        const ListItem* zelda = find(items, "The Legend of Zelda Breath of the Wild LL (EDGE)");
        check(zelda != nullptr, "scene release listed");
        if (zelda) checkEq(zelda->console, "Switch", "its system");
        checkCount(x1337.parseList(xSearch, 82).size(), 2, "only Switch");
        checkCount((size_t)x1337.parsePageCount(xSearch), 50, "pages");
        checkCount(x1337.parseList(fixture("1337x/challenge.html")).size(), 0, "check page: nothing");
        check(X1337Scraper::IsChallenge(fixture("1337x/challenge.html")), "check page seen");
        check(!X1337Scraper::IsChallenge(xSearch), "a list isn't one");
        checkEq(X1337Scraper::SearchUrl("mario kart", 2), "https://1337x.to/category-search/mario+kart/Games/2/", "search url");
    });
    test("1337x: game", [&] {
        GameDetails d = x1337.parseGame(xTorrent, xGame);
        checkEq(d.title, "Super Mario 3D World + Bowser's Fury (v1.1.0 + Yuzu Emu for PC, MULTi11) [FitGirl Repack]", "full title (not the cut heading)");
        checkPrefix(d.torrentUrl, "magnet:?xt=urn:btih:2D27E4C5BAF1A0B3C2D1E0F9A8B7C6D5E4F3A2B1&dn=", "magnet, &amp; read as &");
        check(d.downloadUrl.empty() && d.verifyUrl.empty(), "torrent only");
        checkEq(d.fileSize, "1.4 GB", "size");
        checkEq(d.consoleName, "Windows", "console from its type");
        checkEq(d.iconUrl, "https://i111.fastpic.ru/big/2021/0214/d3/7d1018621812a3cdeab2e7937f485ed3.jpg", "cover: FitGirl's banner skipped");
        check(d.about.find("Release Date: February 12, 2021") != std::string::npos, "description", d.about.substr(0, 200));
        check(d.about.find("fg-01.bin (905.0 MB)") != std::string::npos, "files listed", d.about);
        auto field = [&](const std::string& label) {
            for (const auto& f : d.fields) if (f.label == label) return f.value;
            return std::string("(missing)");
        };
        checkEq(field("Uploader"), "FitGirl", "uploader");
        checkEq(field("Seeders"), "1312", "seeders");
        checkEq(field("Leechers"), "47", "leechers");
        checkEq(field("Uploaded"), "5 years ago", "uploaded");
        checkEq(field("Language"), "(missing)", "language: once, as the page's Region");
        checkEq(d.language, "English", "language");
        checkEq(d.releaseDate, "", "the upload date isn't the release date");
        check(d.showFields, "the page shows these");
        check(!d.fields.empty() && d.fields[0].label == "Seeders", "seeders first");
        check(d.torrentSkip.size() == 1 && d.torrentSkip[0] == "fg-optional-", "FitGirl's optional files skipped");
    });
    test("1337x: fetching", [&] {
        std::vector<std::string> asked;
        X1337Scraper::SetFetcher([&](const std::string& url) {
            asked.push_back(url);
            return url.find("/torrent/") != std::string::npos ? xTorrent : url.find("/sub/") != std::string::npos ? xSearch : std::string();
        });
        auto page = x1337.fetchGames("https://1337x.to/sub/82/1/", 2);
        checkEq(asked.empty() ? "" : asked.back(), "https://1337x.to/sub/82/2/", "page 2 of Switch");
        checkCount(page.first.size(), 2, "that system's torrents");
        checkCount((size_t)page.second.totalPages, 50, "pages");
        x1337.filterGames("https://1337x.to/sub/82/1/", "mario kart", {}, 1);
        checkEq(asked.empty() ? "" : asked.back(), "https://1337x.to/category-search/mario+kart/Games/1/", "search within games");
        GameDetails d = x1337.fetchGameDetails(xGame);
        checkEq(d.consoleName, "Windows", "game page fetched");
        // Covers: asked for each card without one, with its console.
        std::mutex coverMutex;
        std::vector<std::string> coverAsks;
        X1337Scraper::SetCoverFinder([&](const std::string& console, const std::string& label) {
            std::lock_guard<std::mutex> l(coverMutex);
            coverAsks.push_back(console + "|" + label);
            return label.rfind("The Legend of Zelda", 0) == 0 ? std::string("https://example.com/zelda.jpg") : std::string();
        });
        auto withCovers = x1337.fetchGames("https://1337x.to/sub/82/1/", 1).first;
        const ListItem* z = find(withCovers, "The Legend of Zelda Breath of the Wild LL (EDGE)");
        check(z && z->imagePath == "https://example.com/zelda.jpg", "cover found");
        const ListItem* w = find(withCovers, "Super Mario Bros. Wonder");
        check(w && w->imagePath.empty(), "no cover: none");
        checkCount(coverAsks.size(), 2, "one ask per card");
        check(std::find(coverAsks.begin(), coverAsks.end(), "Switch|Super Mario Bros. Wonder") != coverAsks.end(), "asked with the console");
        check(std::find(coverAsks.begin(), coverAsks.end(), "Switch|The Legend of Zelda Breath of the Wild LL") != coverAsks.end(),
              "asked without the release group");
        X1337Scraper::SetCoverFinder(nullptr);
        // The same game uploaded many times: one card, the most seeded upload; the rest on its page.
        checkEq(X1337Scraper::MergeKeys("Grand Theft Auto V / GTA 5"), "grandtheftauto5|gta5", "merge keys: either name");
        checkEq(X1337Scraper::MergeKeys("GTA Grand Theft Auto V PC"), "grandtheftauto5", "merge keys: abbreviation, PC");
        checkEq(X1337Scraper::MergeKeys("Grand Theft Auto V + Online"), "grandtheftauto5", "merge keys: + extras");
        checkEq(X1337Scraper::MergeKeys("Grand Theft Auto V Enhanced"), "grandtheftauto5", "merge keys: Enhanced");
        checkEq(X1337Scraper::MergeKeys("Potion Permit - Complete Edition"), "potionpermit", "merge keys: edition");
        checkEq(X1337Scraper::MergeKeys("Cyberpunk 2077 Ultimate Edition MULTi18"), "cyberpunk2077", "merge keys: MULTi");
        checkEq(X1337Scraper::MergeKeys("Assassin's Creed - Unity"), "assassinscreedunity", "merge keys: subtitles kept");
        checkEq(X1337Scraper::MergeKeys("PC"), "pc", "merge keys: never empty from tags alone");
        // Real uploads of one game (the PC Game section, emulator bundles).
        for (const char* name : {"The Legend of Zelda: Breath of the Wild (v1.5.0/v208 + DLC 3.0 Pack + Cemu v1.22.7, MULTi12)",
                                 "The Legend of Zelda Breath of the Wild v1.5.0 + DLCs + Extras",
                                 "The Legend of Zelda Breath of the Wild v1.5.0 + DLC + HD Shader Pack",
                                 "The Legend of Zelda Breath of the Wild v1.5 Incl DLC",
                                 "The Legend of Zelda: Breath of the Wild v1.3.0",
                                 "The Legend of Zelda: Breath of the Wild (PC + Emulator, v1.1.0)",
                                 "The Legend of Zelda : Breath of the Wild (v1.6 + 2 DLCs + MULTi8) \xE2\x80\x93 Yuzu PC Emulator \xE2\x80\x93 No Install",
                                 "The Legend of Zelda: Breath of The Wild *2017* - V1.4.0 (+Cemu V1.11.1)"})
            checkEq(X1337Scraper::MergeKeys(X1337Scraper::CardLabel(name)), "legendofzeldabreathofthewild", std::string("merge keys: ") + name);
        checkEq(X1337Scraper::MergeTitle("The Legend of Zelda Breath of the Wild v1.5.0 + DLCs + Extras"), "The Legend of Zelda Breath of the Wild",
                "merged card title: tags cut");
        checkEq(X1337Scraper::MergeTitle("GTA 5 / Grand Theft Auto V Legacy"), "GTA 5", "merged card title: the first name");
        checkEq(X1337Scraper::MergeKeys(X1337Scraper::CardLabel("Legend of Zelda: Ocarina of Time (v1.1.1 + Switch 2 Emulator, MULTi14) [FitGirl Repack]")),
                "legendofzeldaocarinaoftime", "merge keys: Ocarina apart");
        int searchPage = 1;
        X1337Scraper::SetFetcher([&](const std::string& url) {
            if (url.find("/category-search/") == std::string::npos) return std::string();
            return fixture(url.find("/Games/2/") != std::string::npos ? "1337x/gta2.html" : "1337x/gta.html");
        });
        auto gta = x1337.filterGames("https://1337x.to/sub/10/1/", "Grand Theft Auto V", {}, searchPage).first;
        checkCount(gta.size(), 2, "GTA V once, San Andreas apart (the Xbox 360 one isn't PC)");
        const ListItem* v = find(gta, "Grand Theft Auto V");
        check(v != nullptr, "merged card named after the game");
        check(find(gta, "Grand Theft Auto: San Andreas") != nullptr, "another game keeps its card");
        if (v) {
            checkEq(v->downloadUrl, "https://1337x.to/torrent/1002/gta-dodi/", "opens the most seeded");
            checkEq(v->size, "70.2 GB", "its size");
            auto ups = x1337.uploads(v->downloadUrl);
            checkCount(ups.size(), 8, "its uploads");
            if (ups.size() == 8) {
                checkEq(ups[0].downloadUrl, "https://1337x.to/torrent/1002/gta-dodi/", "most seeded first");
                checkEq(ups[0].label, "Grand Theft Auto V [DODI Repack] \xC2\xB7 70.2 GB \xC2\xB7 900 seeders", "upload line");
                checkEq(ups[7].downloadUrl, "https://1337x.to/torrent/1009/gta-online/", "least seeded last");
            }
            checkCount(x1337.uploads("https://1337x.to/torrent/1007/gta-5-legacy/").size(), 8, "any upload finds the group");
        }
        checkCount(x1337.uploads("https://1337x.to/torrent/1010/gta-sa/").size(), 0, "a single upload: no others");
        // The next page: its GTA V upload joins the card already shown.
        auto more = x1337.filterGames("https://1337x.to/sub/10/1/", "Grand Theft Auto V", {}, 2).first;
        checkCount(more.size(), 1, "page 2: only the new game");
        check(find(more, "Red Dead Redemption 2 (FitGirl)") != nullptr, "page 2: its own card");
        checkCount(x1337.uploads("https://1337x.to/torrent/1002/gta-dodi/").size(), 9, "page 2's upload joined");
        // A list opened again starts over.
        x1337.filterGames("https://1337x.to/sub/10/1/", "Grand Theft Auto V", {}, 1);
        checkCount(x1337.uploads("https://1337x.to/torrent/1002/gta-dodi/").size(), 8, "page 1 again: starts over");
        X1337Scraper::SetFetcher([](const std::string&) { return std::string(); });   // check not passed
        checkCount(x1337.fetchGames("https://1337x.to/sub/82/1/", 1).first.size(), 0, "no page: no games");
        X1337Scraper::SetFetcher(nullptr);
    });
    // FitGirl needs a browser for its file host's check: listed on Android and Linux only (this
    // build has neither macro, like Trimui's; tests/SitesLinuxTests.cpp checks Linux).
    test("sites: no FitGirl without a browser", [&] {
        const std::vector<std::string> ids = Sites::Ids();
        check(std::find(ids.begin(), ids.end(), "FitGirl") == ids.end(), "FitGirl not listed");
        check(std::find(ids.begin(), ids.end(), "Hexrom") != ids.end(), "Hexrom listed");
    });

    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
