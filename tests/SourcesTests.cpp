// Sources: one game across sites, and which one to download from.
#include <cstdio>
#include <string>
#include <vector>

#include "catalog/include/Catalog.h"
#include "sources/Sources.h"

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

int main() {
    testRegion();
    testMergeKey();
    testSourcesFor();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
