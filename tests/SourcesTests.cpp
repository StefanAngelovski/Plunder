// Sources: one game across sites, and which one to download from.
#include <cstdio>
#include <string>
#include <vector>

#include "catalog/include/Catalog.h"
#include "sources/Sources.h"
#include "downloads/SiteStats.h"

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
}

void testMergeKey() {
    std::printf("sources: merge keys\n");
    checkEq(Sources::MergeKey("GBA", "Golden Sun (USA)"), Sources::MergeKey("GBA", "Golden Sun"), "regions merge");
    check(Sources::MergeKey("GBA", "Golden Sun") != Sources::MergeKey("SFC", "Golden Sun"), "other console");
    checkEq(Sources::MergeKey("GBA", "Golden Sun (Beta)"), "", "beta never merges");
    checkEq(Sources::MergeKey("", "Golden Sun"), "", "unknown console never merges");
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
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://h/mmx", "Mega Man X")), "https://h/mmx", "Mega Man X alone");
    checkEq(urls(Catalog::SourcesFor("Hexrom", "https://nowhere", "Golden Sun")), "https://nowhere", "unknown page: only itself");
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

int main() {
    testSiteStats();
    testRank();
    testRegion();
    testMergeKey();
    testSourcesFor();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
