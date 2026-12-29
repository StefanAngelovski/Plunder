#include <set>
// Sources: one game across sites, and which one to download from.
#include <cstdio>
#include <string>
#include <vector>

#include "catalog/include/Catalog.h"
#include "sources/Sources.h"
#include "downloads/SiteStats.h"
#include "utils/include/NameMatch.h"
#include "art/SteamMedia.h"
#include "scraper/engine/Blacklist.h"
#include "app/consolePolicies/ConsoleFolderMap.h"
#include "catalog/SiteCrawl.h"
#include "scraper/SiteScraper.h"

#include <map>
#include <unistd.h>

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const std::string& what, const std::string& detail = "") {
    ++g_checks;
    if (!ok) { ++g_failed; std::printf("  FAIL %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str()); }
}
static void checkEq(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what, "expected \"" + want + "\", got \"" + got + "\"");
}

static std::string urls(const std::vector<Catalog::Source>& v) {
    std::string s;
    for (const auto& x : v) s += (s.empty() ? "" : " ") + x.url;
    return s;
}

void testRegion() {
    std::printf("sources: regions\n");
    checkEq(Sources::RegionOf("Golden Sun (USA)"), "USA", "USA");
    checkEq(Sources::RegionOf("Golden Sun (USA, Europe)"), "USA", "first region wins");
    checkEq(Sources::RegionOf("Golden Sun (Europe) (En,Fr,De)"), "Europe", "Europe");
    checkEq(Sources::RegionOf("Golden Sun (EU)"), "Europe", "EU");
    checkEq(Sources::RegionOf("Biohazard (J)"), "Japan", "J");
    checkEq(Sources::RegionOf("Golden Sun [U]"), "USA", "[U]");
    checkEq(Sources::RegionOf("Tetris (World)"), "World", "World");
    checkEq(Sources::RegionOf("Golden Sun"), "", "no tag");
    checkEq(Sources::RegionOf("Golden Sun (UK)"), "Europe", "UK is Europe");
    // GoodTools country codes: other-language releases, ranked after the main regions.
    checkEq(Sources::RegionOf("Golden Sun (S)"), "Spain", "S");
    checkEq(Sources::RegionOf("Golden Sun (I)"), "Italy", "I");
    checkEq(Sources::RegionOf("Golden Sun (Koma) (G)"), "Germany", "G after a group tag");
    checkEq(Sources::RegionOf("Golden Sun (Moleia) (F)"), "France", "F");
    checkEq(Sources::RegionOf("Golden Sun (K)"), "Korea", "K");
    checkEq(Sources::RegionOf("Golden Sun (Spain)"), "Spain", "Spain spelled out");
}

void testFitGirlConsole() {
    std::printf("sources: fitgirl console\n");
    // Knulli / Android (Windows has no folder on the Trimui build, where it is hidden)
    Blacklist::SetEnabled(false);
    const std::string key = Catalog::ConsoleKeyFor("Windows");
    checkEq(getFolderForScrapedConsole("Windows"), "@windows", "folder");
    checkEq(key, "@windows", "console key");
    check(Art::UsesSteam(key), "Windows uses Steam art");
    check(!Sources::MergeKey(key, "Kingdom Two Crowns: Pharaoh Edition").empty(), "Windows games merge");
    // FitGirl's list label (version and DLC suffix cut off) merges with another site's plain title.
    checkEq(Sources::MergeKey(key, "Kingdom Two Crowns: Pharaoh Edition"), Sources::MergeKey(key, "Kingdom Two Crowns Pharaoh Edition"),
            "FitGirl label merges with a plain title");
    Blacklist::SetEnabled(true);
}

void testMergeKey() {
    std::printf("sources: merge keys\n");
    checkEq(Sources::MergeKey("GBA", "Golden Sun (USA)"), Sources::MergeKey("GBA", "Golden Sun"), "regions merge");
    check(Sources::MergeKey("GBA", "Golden Sun") != Sources::MergeKey("SFC", "Golden Sun"), "other console");
    checkEq(Sources::MergeKey("GBA", "Golden Sun (Beta)"), "", "beta never merges");
    checkEq(Sources::MergeKey("", "Golden Sun"), "", "unknown console never merges");
    check(!Sources::MergeKey("@windows", "Hollow Knight Silksong GOG. 7z").empty() &&
          Sources::MergeKey("@windows", "Hollow Knight Silksong GOG. 7z") == Sources::MergeKey("@windows", "Hollow Knight Silksong v1.0.30000 (GOG)"),
          "windows uploads: file-name clutter doesn't split a game");
    checkEq(Sources::MergeKey("SWITCH", "Hollow Knight Silksong [0100A1B2C3D4E000][v0] NSP"), Sources::MergeKey("SWITCH", "Hollow Knight Silksong"),
            "switch: tags and file type don't split a game");
    check(Sources::MergeKey("@windows", "Hollow Knight Silksong") != Sources::MergeKey("@windows", "Hollow Knight"), "windows: a sequel stays apart");
    check(Sources::MergeKey("GBA", "Mega Man X") != Sources::MergeKey("GBA", "Mega Man 10"), "X is not 10");
    // A disc, disk side or tape of a game isn't the whole game: never merged.
    checkEq(Sources::MergeKey("ZXS", "Very Big Cave Adventure, The (1986)(CRL Group)(Side B)"), "", "disk side");
    checkEq(Sources::MergeKey("PS", "Resident Evil 2 - Disc #1"), "", "disc number");
    checkEq(Sources::MergeKey("PS", "Resident Evil 2 (Disc 1)"), "", "disc in tags");
    checkEq(Sources::MergeKey("PS", "Final Fantasy VII CD2"), "", "CD2");
    check(!Sources::MergeKey("PS", "Silent Hill [SLUS-00707]").empty(), "serial tag is fine");
    // Home computers: many different games share a name (TOSEC lists): never merged.
    checkEq(Sources::MergeKey("ZXS", "Marooned (1992)(Zenobi Software)"), "", "ZX Spectrum");
    checkEq(Sources::MergeKey("C64", "Battleship"), "", "C64");
    checkEq(Sources::MergeKey("AMIGA", "Lemmings"), "", "Amiga");
    check(!Sources::MergeKey("MD", "Battleship").empty(), "consoles merge");
    // GoodTools flags: translations, hacks, bad / over dumps, pirates, fixes, trainers.
    checkEq(Sources::MergeKey("MD", "Gunstar Heroes (U) [T+Fre Terminus]"), "", "[T+Fre] translation");
    checkEq(Sources::MergeKey("MD", "Gunstar Heroes (E) [o1]"), "", "[o1] overdump");
    checkEq(Sources::MergeKey("MD", "Gunstar Heroes [h1C]"), "", "[h1C] hack");
    checkEq(Sources::MergeKey("MD", "Gunstar Heroes [b1]"), "", "[b1] bad dump");
    checkEq(Sources::MergeKey("MD", "Gunstar Heroes [t1]"), "", "[t1] trainer");
    check(!Sources::MergeKey("MD", "Gunstar Heroes (U) [!]").empty(), "[!] verified dump merges");
    check(!Sources::MergeKey("MD", "Gunstar Heroes (U) [a1]").empty(), "[a1] alternate merges");
}

void testSourcesFor() {
    std::printf("sources: one game across sites\n");
    check(Catalog::LoadForTest("tests/fixtures/sources/catalog.tsv.gz"), "fixture catalog loads");
    auto v = Catalog::SourcesFor("Hexrom", "https://h/gs", "Golden Sun (USA)");
    checkEq(urls(v), "https://h/gs https://r/gs https://v/gs", "same game on three sites, tapped one first");
    if (v.size() == 3) {
        checkEq(v[1].site, "Romspedia", "site");
        checkEq(v[2].site, "Vimm's Lair", "site with apostrophe");
    }
    checkEq(urls(Catalog::SourcesFor("Romspedia", "https://r/gs", "Golden Sun")), "https://r/gs https://h/gs https://v/gs", "from another site");
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://h/gsbeta", "Golden Sun (Beta)")), "https://h/gsbeta", "beta: only itself");
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://h/gs", "Golden Sun GBA ROM Download")),
            "https://h/gs https://r/gs https://v/gs", "a known page matches by its catalog title");
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://h/mmx", "Mega Man X")), "https://h/mmx", "Mega Man X alone");
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://nowhere", "Golden Sun")), "https://nowhere", "unknown page: only itself");

    // A console the catalog lists without its games (not crawled) isn't covered: the site's own
    // list is fetched instead of showing an empty one.
    std::vector<ListItem> games;
    check(Catalog::Games("Hexrom", "https://h/gba/", games) && games.size() == 5, "a crawled console's games");
    check(!Catalog::Games("Hexrom", "https://h/uncrawled/", games), "a console without games: not covered");
    check(!Catalog::Search("Hexrom", "https://h/uncrawled/", "lemmings", games), "searching it: not covered");
}

void testSiteStats() {
    std::printf("sources: site speeds\n");
    char tmpl[] = "/tmp/sitestatsXXXXXX";
    const std::string dir = mkdtemp(tmpl);
    const std::string path = dir + "/site_stats.json";
    {
        Downloads::SiteStats st(path);
        check(!st.Known("Hexrom"), "unknown at first");
        check(st.Speed("Hexrom") == 0, "no speed yet");
        st.Record("Hexrom", 1000000, true);
        check(st.Speed("Hexrom") == 1000000, "first sample is the speed");
        st.Record("Hexrom", 2000000, true);
        check(st.Speed("Hexrom") > 1000000 && st.Speed("Hexrom") < 2000000, "smoothed");
        st.Record("Romspedia", 0, false);
        check(st.Failures("Romspedia") == 1 && st.Successes("Romspedia") == 0, "failure counted");
        check(st.Speed("Romspedia") == 0, "a failure has no speed");
    }
    Downloads::SiteStats again(path);
    check(again.Known("Hexrom") && again.Speed("Hexrom") > 1000000, "saved and loaded");
    check(again.Successes("Hexrom") == 2 && again.Failures("Romspedia") == 1, "counts saved");
    { std::FILE* f = std::fopen(path.c_str(), "w"); std::fputs("not json", f); std::fclose(f); }
    Downloads::SiteStats broken(path);
    check(!broken.Known("Hexrom"), "corrupt file: starts empty");
}

static Catalog::Source src(const std::string& site, const std::string& title) {
    return {title, site, "GBA", "https://" + site + "/" + title, ""};
}
static std::string order(const std::vector<Sources::Ranked>& v) {
    std::string s;
    for (const auto& r : v) s += (s.empty() ? "" : ", ") + r.source.site;
    return s;
}

void testRank() {
    std::printf("sources: best source\n");
    Downloads::SiteStats none("");
    std::vector<Catalog::Source> langs{src("A", "Golden Sun (S)"), src("B", "Golden Sun"), src("C", "Golden Sun (Japan)")};
    checkEq(order(Sources::Rank(langs, none, "", true)), "B, C, A", "other languages after Japan");
    Downloads::SiteStats st("");
    std::vector<Catalog::Source> v{src("Hexrom", "Golden Sun"), src("Romspedia", "Golden Sun (EU)"), src("Vimm's Lair", "Golden Sun (USA)")};
    // No history: region decides (tapped "" = no preference -> USA first), then the tapped one.
    checkEq(order(Sources::Rank(v, st, "", true)), "Vimm's Lair, Hexrom, Romspedia", "region first, untagged next, then Europe");
    // The tapped listing's region is the preference.
    checkEq(order(Sources::Rank(v, st, "Europe", true)), "Romspedia, Hexrom, Vimm's Lair", "Europe preferred");
    // Vimm needs its check, which this device can't do: it drops behind the direct sites.
    checkEq(order(Sources::Rank(v, st, "", false)), "Hexrom, Romspedia, Vimm's Lair", "no human check here");
    // Learned speeds: same region tier, the faster site wins.
    std::vector<Catalog::Source> w{src("Hexrom", "Golden Sun"), src("Romspedia", "Golden Sun"), src("ConsoleRoms", "Golden Sun")};
    checkEq(order(Sources::Rank(w, st, "", true)), "Hexrom, Romspedia, ConsoleRoms", "no history: tapped order");
    st.Record("Romspedia", 5000000, true);
    st.Record("Hexrom", 300000, true);
    auto r = Sources::Rank(w, st, "", true);
    checkEq(order(r), "Romspedia, ConsoleRoms, Hexrom", "fastest first; unknown sites get the default speed");
    if (!r.empty()) checkEq(r.front().reason, "fastest for you", "reason");
    // A site that keeps failing goes last, whatever its speed.
    st.Record("Romspedia", 0, false); st.Record("Romspedia", 0, false); st.Record("Romspedia", 0, false);
    checkEq(order(Sources::Rank(w, st, "", true)), "ConsoleRoms, Hexrom, Romspedia", "unreliable last");
    std::vector<Catalog::Source> one{src("Hexrom", "Golden Sun")};
    auto o = Sources::Rank(one, st, "", true);
    check(o.size() == 1 && o[0].reason == "only source", "single source");
}

static Sources::Ranked ranked(const std::string& site) {
    Sources::Ranked r;
    r.source = src(site, "Golden Sun");
    return r;
}

void testUploads() {
    std::printf("sources: one site's uploads\n");
    std::vector<Sources::Ranked> v{ranked("1337x"), ranked("1337x")};
    check(Sources::OneSite(v), "all from one site");
    v.push_back(ranked("Hexrom"));
    check(!Sources::OneSite(v), "two sites");
    check(!Sources::OneSite({}), "none");
    auto row = Sources::UploadRow("Zelda v1.5 Incl DLC \xC2\xB7 9.6 GB \xC2\xB7 72 seeders");
    checkEq(row.first, "Zelda v1.5 Incl DLC", "upload row: its name");
    checkEq(row.second, "9.6 GB \xC2\xB7 72 seeders", "upload row: size and seeders");
    checkEq(Sources::UploadRow("Plain").second, "", "upload row: nothing after");
}

void testHasDownload() {
    std::printf("sources: what counts as a download\n");
    GameDetails d;
    check(!Sources::HasDownload(d, true), "nothing");
    d.downloadNote = "No link.";
    check(!Sources::HasDownload(d, true), "a note isn't one");
    d.verifyUrl = "https://v";
    check(Sources::HasDownload(d, true) && !Sources::HasDownload(d, false), "a check, where it can be done");
    d = GameDetails{};
    d.torrentUrl = "magnet:?xt=urn:btih:abc";
    check(Sources::HasDownload(d, false), "a torrent (1337x uploads)");
    d = GameDetails{};
    d.downloadUrl = "https://c/gs.zip";
    check(Sources::HasDownload(d, false), "a link");
}

void testPickUsable() {
    std::printf("sources: switching to the best source\n");
    std::vector<Sources::Ranked> v{ranked("Romspedia"), ranked("ConsoleRoms"), ranked("Hexrom"), ranked("Vimm's Lair")};
    std::vector<std::string> asked;
    std::map<std::string, GameDetails> pages;
    pages["https://Romspedia/Golden Sun"].downloadNote = "No download link.";   // broken page
    pages["https://ConsoleRoms/Golden Sun"].downloadUrl = "https://c/gs.zip";
    auto fetch = [&](const Catalog::Source& s) { asked.push_back(s.site); return pages[s.url]; };
    auto r = Sources::PickUsable(v, "https://Hexrom/Golden Sun", fetch, true);
    check(r.has_value() && r->index == 1, "skips a source without a download");
    if (r) checkEq(r->details.downloadUrl, "https://c/gs.zip", "the usable source's details");
    checkEq(std::to_string(asked.size()), "2", "stops at the first usable one");
    // The tapped page ranks above the rest: nothing to fetch.
    asked.clear();
    check(!Sources::PickUsable(v, "https://Romspedia/Golden Sun", fetch, true), "tapped one is best: keep it");
    check(asked.empty(), "tapped one best: no fetch");
    // Reaching the tapped one stops the search (it's better than what's below).
    asked.clear();
    pages["https://ConsoleRoms/Golden Sun"].downloadUrl = "";
    check(!Sources::PickUsable(v, "https://Hexrom/Golden Sun", fetch, true), "nothing better than the tapped one");
    checkEq(std::to_string(asked.size()), "2", "tried only the ones above it");
    // At most 3 tries.
    asked.clear();
    std::vector<Sources::Ranked> many{ranked("A"), ranked("B"), ranked("C"), ranked("D"), ranked("E")};
    pages["https://D/Golden Sun"].downloadUrl = "https://d/x.zip";
    check(!Sources::PickUsable(many, "https://E/Golden Sun", fetch, true), "gives up after 3");
    checkEq(std::to_string(asked.size()), "3", "3 tries");
    // A human check counts only where it can be done.
    std::vector<Sources::Ranked> vimm{ranked("Vimm's Lair"), ranked("Hexrom")};
    pages["https://Vimm's Lair/Golden Sun"].verifyUrl = "https://vimm/check";
    check(Sources::PickUsable(vimm, "https://Hexrom/Golden Sun", fetch, true).has_value(), "check usable on Android");
    check(!Sources::PickUsable(vimm, "https://Hexrom/Golden Sun", fetch, false), "check not usable elsewhere");
}

void testMergeDetails() {
    std::printf("sources: page keeps the tapped game's look\n");
    GameDetails tapped;
    tapped.title = "Golden Sun"; tapped.about = "An RPG."; tapped.iconUrl = "https://h/gs.jpg";
    tapped.consoleName = "GBA ROMs"; tapped.mappedFolder = "GBA"; tapped.genre = "RPG"; tapped.fileSize = "8 MB";
    tapped.downloadUrl = "https://h/gs.zip";
    GameDetails best;
    best.title = "Golden Sun (USA)"; best.downloadUrl = "https://c/gs.zip"; best.fileSize = "7.9 MB";
    best.consoleName = "Game Boy Advance"; best.language = "English";
    GameDetails m = Sources::MergeDetails(tapped, best);
    checkEq(m.title, "Golden Sun", "title kept");
    checkEq(m.about, "An RPG.", "about kept");
    checkEq(m.iconUrl, "https://h/gs.jpg", "cover kept");
    checkEq(m.mappedFolder, "GBA", "ROM folder kept");
    checkEq(m.consoleName, "GBA ROMs", "console kept");
    checkEq(m.downloadUrl, "https://c/gs.zip", "download from the best source");
    checkEq(m.fileSize, "7.9 MB", "its size");
    checkEq(m.language, "English", "its region");
    checkEq(m.genre, "RPG", "missing facts filled from the tapped page");
    best.about = "Other text.";
    checkEq(Sources::MergeDetails(tapped, best).about, "An RPG.", "about never replaced");
}

void testSearchMerge() {
    std::printf("sources: one search result per game\n");
    check(Catalog::LoadForTest("tests/fixtures/sources/catalog.tsv.gz"), "fixture catalog loads");
    Catalog::GlobalQuery q;
    q.text = "golden sun";
    auto results = Catalog::GlobalSearch(q);
    int gsGba = 0;
    size_t sites = 0;
    std::string all;
    for (const auto& r : results) {
        all += r.title + "[" + r.consoleKey + "," + std::to_string(r.sources.size()) + "] ";
        if (r.consoleKey == "GBA" && Sources::MergeKey("GBA", r.title) == Sources::MergeKey("GBA", "Golden Sun")) {
            ++gsGba;
            sites = r.sources.size();
        }
    }
    check(gsGba == 1, "Golden Sun (GBA) listed once", all);
    check(sites == 3, "with its 3 sites", all);
    // The merged result opens the best-region listing (USA), not whichever title is shortest.
    for (const auto& r : results)
        if (r.consoleKey == "GBA" && r.sources.size() == 3) {
            checkEq(r.title, "Golden Sun (USA)", "merged result shows the USA listing");
            checkEq(r.sources.front().site, "Hexrom", "and opens it");
        }
    check(all.find("Golden Sun (Beta)") != std::string::npos, "the beta stays its own result", all);
    check(all.find("[SFC,1]") != std::string::npos, "the SNES listing stays apart", all);
    q.site = "Romspedia";
    for (const auto& r : Catalog::GlobalSearch(q))
        for (const auto& s : r.sources) check(s.site == "Romspedia", "site filter still applies", s.site);
}

void testSwitchAllowed() {
    std::printf("sources: when the page may change source\n");
    using Downloads::State;
    check(Sources::SwitchAllowed(std::nullopt, false, false), "nothing queued: yes");
    check(Sources::SwitchAllowed(State::Failed, false, false), "a failed download: yes (another site may work)");
    check(Sources::SwitchAllowed(State::Canceled, false, false), "a canceled one: yes");
    for (State st : {State::Queued, State::Downloading, State::Finishing, State::Paused, State::NeedsCheck, State::Done})
        check(!Sources::SwitchAllowed(st, false, false), "active or installed: no", std::to_string((int)st));
    check(!Sources::SwitchAllowed(std::nullopt, true, false), "user pressed Download or picked: no");
    check(!Sources::SwitchAllowed(std::nullopt, false, true), "human check / page reload running: no");
    check(Sources::QueueStateCounts(State::Downloading) && !Sources::QueueStateCounts(State::Failed) &&
          !Sources::QueueStateCounts(State::Canceled), "another site's failed entry doesn't stand for this game");
}

void testBrowse() {
    std::printf("sources: browsing every game (All Sites)\n");
    check(Catalog::LoadForTest("tests/fixtures/sources/catalog.tsv.gz"), "fixture catalog loads");
    auto gba = Catalog::Browse("GBA");
    check(gba != nullptr, "GBA list");
    if (!gba) return;
    check(Catalog::BrowseCount(*gba) == 6, "6 GBA games (Golden Sun once)", std::to_string(Catalog::BrowseCount(*gba)));
    std::string titles;
    for (const auto& r : Catalog::BrowsePage(*gba, 0, 100)) titles += r.title + "[" + std::to_string(r.sources.size()) + "] ";
    checkEq(titles, "Golden Sun (USA)[3] Golden Sun (Beta)[1] Golden Sun 2[1] Golden Sun - The Lost Age[1] Mega Man 10[1] Mega Man X[1] ",
            "A-Z (tags ignored), one per game, best region shown");
    auto page = Catalog::BrowsePage(*gba, 4, 10);
    check(page.size() == 2 && page[0].title == "Mega Man 10", "a later page", page.empty() ? "" : page[0].title);
    check(Catalog::BrowsePage(*gba, 6, 10).empty(), "past the end: nothing");
    auto first = Catalog::BrowsePage(*gba, 0, 1);
    check(first.size() == 1 && first[0].sources.front().site == "Hexrom" && first[0].consoleKey == "GBA",
          "opens the shown listing first");
    auto all = Catalog::Browse("");
    check(all && Catalog::BrowseCount(*all) == 7, "every console: 7 games");
    std::string consoles;
    for (const auto& c : Catalog::BrowseConsoles()) consoles += c.key + "=" + std::to_string(c.games) + " ";
    check(consoles.find("GBA=6") != std::string::npos && consoles.find("SFC=1") != std::string::npos,
          "console list counts each game once", consoles);
    check(Catalog::Browse("NOPE") && Catalog::BrowseCount(*Catalog::Browse("NOPE")) == 0, "unknown console: empty");
}

// All games' default order: games with a cover, recognised as a retail game (they merge:
// no betas or hacks) and with screenshots or a trailer come first; then the rest. A-Z in each.
void testBrowseFeatured() {
    std::printf("sources: All games puts covered, recognised games with media first\n");
    check(Catalog::LoadForTest("tests/fixtures/sources/catalog-featured.tsv.gz"), "featured fixture loads");
    const std::set<std::string> withMedia{"Golden Sun (USA)", "Golden Sun 2", "Golden Sun (Beta)", "Mega Man 10"};
    std::string keys;
    auto hasMedia = [&](const std::string& consoleKey, const std::string& title) {
        if (keys.find(consoleKey) == std::string::npos) keys += consoleKey + " ";
        return withMedia.count(title) > 0;
    };
    auto gba = Catalog::Browse("GBA", hasMedia);
    check(gba != nullptr, "GBA list");
    if (!gba) return;
    std::string titles;
    for (const auto& r : Catalog::BrowsePage(*gba, 0, 100)) titles += r.title + " | ";
    // Golden Sun 2 and Golden Sun: cover + retail + media. Beta: not retail. Mega Man X: no media.
    // Mega Man 10: only Hexrom's "nocover" placeholder. The Lost Age: no cover at all.
    checkEq(titles, "Golden Sun (USA) | Golden Sun 2 | Golden Sun (Beta) | Golden Sun - The Lost Age | Mega Man 10 | Mega Man X | ",
            "featured first, then the rest, A-Z in each");
    checkEq(keys, "GBA ", "asks by the console's key");
    std::string plain;
    for (const auto& r : Catalog::BrowsePage(*Catalog::Browse("GBA"), 0, 100)) plain += r.title + " | ";
    checkEq(plain, "Golden Sun (USA) | Golden Sun (Beta) | Golden Sun 2 | Golden Sun - The Lost Age | Mega Man 10 | Mega Man X | ",
            "no media check: plain A-Z");
}

void testNameMatch() {
    std::printf("sources: searching console names\n");
    using NameMatch::Matches;
    const std::vector<std::string> gba{"Game Boy Advance", "GBA"}, snes{"Super Nintendo Entertainment System", "SNES"},
        sfc{"Super Famicom", "SFC"}, n64{"Nintendo 64", "N64"}, psx{"PlayStation", "PSX"}, gb{"Game Boy", "GB"};
    check(Matches("", gba), "empty query: everything");
    check(Matches("   ", gba), "spaces only: everything");
    check(Matches("game boy", gba) && Matches("gameboy", gba) && Matches("GAME-BOY adv", gba), "words, spacing, case");
    check(Matches("boy game", gba), "words in any order");
    check(Matches("gba", gba) && Matches("gb", gb) && Matches("psx", psx), "folder keys");
    check(Matches("snes", {"Super Nintendo Entertainment System"}), "initials");
    check(Matches("n64", {"Nintendo 64"}) && Matches("n6", {"Nintendo 64"}), "initials keep numbers whole");
    check(!Matches("snes", sfc), "no match");
    check(!Matches("game boy color", gba), "every word must match");
    check(Matches("station", psx), "inside a word");
    check(!Matches("xbox", n64), "unrelated");
}

// A site with two systems, served page by page (page 3 of B repeats page 2).
struct CrawlFake : SiteScraper {
    std::vector<int> asked;   // pages asked, in order
    std::string getName() const override { return "Fake"; }
    std::vector<ListItem> fetchConsoles() override {
        ListItem a; a.label = "Windows"; a.downloadUrl = "https://x/sub/10/";
        ListItem b; b.label = "PS4\tGames"; b.downloadUrl = "https://x/sub/43/";
        ListItem none; none.label = "Empty";
        return {a, b, none};
    }
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& url, int page) override {
        asked.push_back(page);
        PaginationInfo p;
        std::vector<ListItem> v;
        auto add = [&](const std::string& t, const std::string& u, const std::string& img) {
            ListItem it; it.label = t; it.downloadUrl = u; it.imagePath = img; v.push_back(it);
        };
        if (url == "https://x/sub/10/") {
            if (page == 1) { add("Hades II (TENOKE)", "https://x/t/1/", "https://img/1.jpg"); add("GTA V", "https://x/t/2/", ""); }
            else if (page == 2) add("Sword of the Sea", "https://x/t/3/", "");
        } else {
            if (page <= 3) add(page == 1 ? "Bloodborne" : "Demon's\tSouls", page == 1 ? "https://x/t/4/" : "https://x/t/5/", "");
        }
        return {v, p};
    }
    GameDetails fetchGameDetails(const std::string&) override { return {}; }
};

void testSiteCrawl() {
    std::printf("sources: crawling a site for the catalog\n");
    CrawlFake s;
    std::vector<std::string> logs;
    const std::string tsv = SiteCrawl::Crawl(s, "1337x", 100, [&](const std::string& l) { logs.push_back(l); });
    checkEq(tsv,
            "C\t1337x\tWindows\thttps://x/sub/10/\n"
            "G\t1337x\thttps://x/sub/10/\tHades II (TENOKE)\thttps://x/t/1/\thttps://img/1.jpg\n"
            "G\t1337x\thttps://x/sub/10/\tGTA V\thttps://x/t/2/\t\n"
            "G\t1337x\thttps://x/sub/10/\tSword of the Sea\thttps://x/t/3/\t\n"
            "C\t1337x\tPS4 Games\thttps://x/sub/43/\n"
            "G\t1337x\thttps://x/sub/43/\tBloodborne\thttps://x/t/4/\t\n"
            "G\t1337x\thttps://x/sub/43/\tDemon's Souls\thttps://x/t/5/\t\n",
            "every system, page by page, in order; tabs cleaned; a repeated page ends it");
    std::string order;
    for (int p : s.asked) order += std::to_string(p);
    checkEq(order, "123123", "pages asked one at a time, in order (the site merges uploads across pages)");
    check(logs.size() == 2, "one progress line per system", std::to_string(logs.size()));
    CrawlFake capped;
    const std::string one = SiteCrawl::Crawl(capped, "1337x", 1, nullptr);
    check(one.find("Sword of the Sea") == std::string::npos && one.find("GTA V") != std::string::npos, "maxPages caps each system");
    CrawlFake only;
    const std::string ps4 = SiteCrawl::Crawl(only, "1337x", 100, nullptr, "PS4\tGames");
    check(ps4.find("Windows") == std::string::npos && ps4.find("Bloodborne") != std::string::npos, "only: one system");
    checkEq(SiteCrawl::Header("2026-12-29T10:00:00Z"), "#plunder-catalog\t1\t2026-12-29T10:00:00Z\n", "the catalog's first line");
}

int main() {
    testNameMatch();
    testBrowse();
    testBrowseFeatured();
    testSwitchAllowed();
    testSearchMerge();
    testUploads();
    testHasDownload();
    testPickUsable();
    testMergeDetails();
    testSiteStats();
    testRank();
    testRegion();
    testMergeKey();
    testFitGirlConsole();
    testSourcesFor();
    testSiteCrawl();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
