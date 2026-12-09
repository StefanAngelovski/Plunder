// Cover art pack tests: title matching, pack install/lookup, screen state logic.
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "art/ArtMatch.h"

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

void testKeys() {
    std::printf("art: keys\n");
    using Art::Key;
    checkEq(Key("The Legend of Zelda - A Link to the Past (USA)"), Key("Legend of Zelda, The - A Link to the Past"), "the: leading vs trailing");
    checkEq(Key("Final Fantasy III"), Key("Final Fantasy 3"), "roman III = 3");
    check(Key("Final Fantasy II") != Key("Final Fantasy III"), "II != III");
    checkEq(Key("Pokemon - Emerald Version (USA, Europe)"), Key("Pokémon Emerald Version"), "accents and dash");
    checkEq(Key("Crash Bandicoot (Disc 1) [SCUS-94900]"), Key("Crash Bandicoot"), "disc and serial");
    checkEq(Key("Sonic & Knuckles"), Key("Sonic and Knuckles"), "& = and");
    checkEq(Key("Advance Wars GBA"), Key("Advance Wars"), "trailing console word");
    checkEq(Key("Metal Slug Disc 2"), Key("Metal Slug"), "bare Disc N");
    check(!Key("Tetris").empty(), "plain title has a key");
    checkEq(Key("Super Mario Bros."), "supermariobros", "shape of a key");
}

void testRetailAndChoice() {
    std::printf("art: retail and choosing covers\n");
    check(Art::IsRetail("Metroid Fusion (USA)"), "retail");
    for (const char* n : {"Metroid Fusion (USA) (Beta)", "Tetris (World) (Unl)", "Game (Proto)", "Game (Demo)",
                          "Game (Kiosk)", "Game (Pirate)", "Game (Hack)", "Game (Sample)", "Game (USA) (Beta 2)"})
        check(!Art::IsRetail(n), std::string("not retail: ") + n);
    check(Art::RegionRank("X (USA)") < Art::RegionRank("X (World)"), "USA before World");
    check(Art::RegionRank("X (World)") < Art::RegionRank("X (Europe)"), "World before Europe");
    check(Art::RegionRank("X (Europe)") < Art::RegionRank("X (Japan)"), "Europe before Japan");
    check(Art::RegionRank("X (USA, Europe)") == Art::RegionRank("X (USA)"), "USA, Europe counts as USA");

    auto c = Art::ChooseCovers({"Advance Wars (Europe)", "Advance Wars (USA)", "Advance Wars (USA) (Beta)"});
    check(c.size() == 1, "one key");
    checkEq(c[Art::Key("Advance Wars")], "Advance Wars (USA)", "USA chosen");
    c = Art::ChooseCovers({"Zoo (Europe)", "Zoo (World)"});
    checkEq(c[Art::Key("Zoo")], "Zoo (World)", "World beats Europe");
    c = Art::ChooseCovers({"Pong (USA) (Rev 1)", "Pong (USA)"});
    checkEq(c[Art::Key("Pong")], "Pong (USA)", "shortest among equal regions");
    c = Art::ChooseCovers({"Beta Only (USA) (Beta)"});
    check(c.empty(), "only non-retail: nothing");
    checkEq(Art::CoverFileName("Ys I & II (Japan)"), "Ys I _ II (Japan).webp", "file name");
    checkEq(Art::CoverFileName("A/B: C?"), "A_B_ C_.webp", "unsafe characters");
}

void testIndex() {
    std::printf("art: index lookups\n");
    {
        Art::Index ix;
        ix.Add(Art::Key("Golden Sun"), "a.webp");
        checkEq(ix.Find("Golden Sun (EU)"), "a.webp", "layer 1");
        checkEq(ix.Find("Golden Sun 2"), "", "no match");
    }
    {
        Art::Index ix;
        ix.Add(Art::Key("Castlevania"), "c.webp");
        checkEq(ix.Find("Castlevania - Aria of Sorrow"), "c.webp", "layer 2 when the full title isn't known");
        ix.Add(Art::Key("Castlevania - Aria of Sorrow"), "d.webp");
        checkEq(ix.Find("Castlevania - Aria of Sorrow"), "d.webp", "full title wins");
        checkEq(ix.Find("Castlevania: Aria of Sorrow"), "d.webp", "colon subtitle");
    }
    {
        Art::Index ix;
        ix.Add(Art::Key("Final Fantasy"), "ff.webp");
        checkEq(ix.Find("Final Fantasy II"), "", "sequel never matches");
        checkEq(ix.Find("Final Fantasy 2: Dawn"), "", "sequel with subtitle never matches");
        checkEq(Art::BeforeSubtitle("Final Fantasy 2: Dawn"), "Final Fantasy 2", "before subtitle");
        checkEq(Art::BeforeSubtitle("Tetris"), "", "no subtitle");
    }
    {
        const std::string path = "build/tests/art_index.tsv";
        std::ofstream(path) << "#plunder-art\tkeyVersion\t1\n" << Art::Key("Golden Sun") << "\tgs.webp\n";
        Art::Index ix;
        check(ix.Load(path), "load");
        check(ix.KeyVersion() == 1, "key version read");
        check(ix.Size() == 1, "one entry");
        checkEq(ix.Find("Golden Sun"), "gs.webp", "loaded lookup");
        std::ofstream(path) << Art::Key("Golden Sun") << "\tgs.webp\n";
        Art::Index old;
        old.Load(path);
        check(old.KeyVersion() == 0, "no header: version 0");
    }
}

}  // namespace

int main() {
    testKeys();
    testRetailAndChoice();
    testIndex();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
