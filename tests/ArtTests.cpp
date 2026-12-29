// Cover art pack tests: title matching, pack install/lookup, screen state logic.
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "art/ArtMatch.h"
#include "art/MediaStore.h"
#include "art/SteamMedia.h"
#include "art/ArtPacks.h"
#include "art/CoverShape.h"
#include "art/ArtworkState.h"

#include <sys/stat.h>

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
    // libretro file names can't hold "&": they write "_" ("Mario _ Luigi - Superstar Saga (USA)").
    checkEq(Key("Mario _ Luigi - Superstar Saga (USA)"), Key("Mario & Luigi - Superstar Saga"), "libretro _ = &");
    checkEq(Key("Sonic_Knuckles"), Key("Sonic Knuckles"), "_ inside a word is a space");
    checkEq(Key("Advance Wars GBA"), Key("Advance Wars"), "trailing console word");
    checkEq(Key("Mario Kart DS"), Key("Mario Kart"), "trailing DS");
    checkEq(Key("Metal Slug Disc 2"), Key("Metal Slug"), "bare Disc N");
    check(!Key("Tetris").empty(), "plain title has a key");
    checkEq(Key("Super Mario Bros."), "supermariobros", "shape of a key");
}

void testRetailAndChoice() {
    std::printf("art: retail and choosing covers\n");
    check(Art::IsRetail("Metroid Fusion (USA)"), "retail");
    for (const char* n : {"Metroid Fusion (USA) (Beta)", "Tetris (World) (Unl)", "Game (Proto)", "Game (Demo)",
                          "Game (Kiosk)", "Game (Pirate)", "Game (Hack)", "Game (Sample)", "Game (USA) (Beta 2)",
                          "Zelda (USA) (DPAD)", "Game (Japan) (Translated En)", "Game (World) (Aftermarket)", "Game (Homebrew)", "Game (USA) (Patched)"})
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
    {   // A media index: a "#repo" line, and rows with several columns kept whole.
        const std::string path = "build/tests/media_index.tsv";
        std::ofstream(path) << "#plunder-art\tkeyVersion\t1\n#repo\tlibretro-thumbnails/X\n"
                            << "goldensun\tGolden Sun (USA, Europe)\tts\tAbCdEfGhIjK\n";
        Art::Index ix;
        check(ix.Load(path), "media: load");
        checkEq(ix.Get("#repo"), "libretro-thumbnails/X", "media: #repo line");
        checkEq(ix.Get("nothere"), "", "media: missing key");
        checkEq(ix.Find("Golden Sun"), "Golden Sun (USA, Europe)\tts\tAbCdEfGhIjK", "media: row kept whole");
        checkEq(ix.Find("#repo"), "", "media: Find never returns # lines");
    }
}


bool exists(const std::string& p) { struct stat st{}; return stat(p.c_str(), &st) == 0; }
std::string tempRoot(const std::string& name) {
    std::string dir = "build/tests/art_" + name;
    std::system(("rm -rf '" + dir + "'").c_str());
    mkdir("build/tests", 0755);
    mkdir(dir.c_str(), 0755);
    return dir;
}

void testManifest() {
    std::printf("art: manifest\n");
    auto m = Art::ParseManifest(R"({"format":1,"keyVersion":1,"generated":"2026-12-13","packs":[
        {"key":"GBA","name":"Game Boy Advance","covers":2140,"bytes":34512345,"sha256":"ab","version":"2026-12-13",
         "url":"https://github.com/x/plunder-art/releases/download/packs-2026-12-13/GBA.zip"},
        {"key":"NES","name":"NES"}]})");
    check(m.ok, "parses", m.error);
    check(m.keyVersion == 1, "key version");
    check(m.packs.size() == 2, "two packs");
    if (m.packs.size() == 2) {
        checkEq(m.packs[0].key, "GBA", "key");
        checkEq(m.packs[0].name, "Game Boy Advance", "name");
        check(m.packs[0].covers == 2140 && m.packs[0].bytes == 34512345, "numbers");
        checkEq(m.packs[0].version, "2026-12-13", "version");
        check(m.packs[1].bytes == 0 && m.packs[1].url.empty(), "missing fields default");
    }
    auto bad = Art::ParseManifest("<html>not json");
    check(!bad.ok && !bad.error.empty(), "bad JSON: not ok, with a reason");
    auto nopacks = Art::ParseManifest(R"({"format":1})");
    check(!nopacks.ok, "no packs list: not ok");
    // Folder keys are the same on every OS (Knulli renames folders, not keys): packs use them as-is.
    checkEq(Art::PackKeyFor("SFC"), "SFC", "SFC is the SNES key");
    checkEq(Art::PackKeyFor("FC"), "FC", "FC is the NES key");
    checkEq(Art::PackKeyFor("NGC"), "NGC", "NGC is Neo Geo Pocket Color, not GameCube");
    checkEq(Art::PackKeyFor("GBA"), "GBA", "GBA");
}

void testStore() {
    std::printf("art: installing and looking up packs\n");
    const std::string root = tempRoot("store");
    Art::Store store(root);
    checkEq(store.CoverPath("GBA", "Golden Sun"), "", "nothing installed");
    auto r = store.Install("tests/fixtures/art/GBA.zip", "GBA", "2026-12-13");
    check(r.ok, "install ok", r.text);
    std::string path = store.CoverPath("GBA", "Golden Sun (EU)");
    check(!path.empty() && path.find("/GBA/covers/Golden Sun (USA, Europe).webp") != std::string::npos, "cover path", path);
    check(exists(path), "cover file exists");
    check(path[0] == '/', "absolute path", path);
    checkEq(store.CoverPath("GBA", "Golden Sun 2"), "", "miss");
    checkEq(store.CoverPath("NES", "Golden Sun"), "", "other console");
    checkEq(store.CoverPath("SFC", "x"), "", "another console's pack");
    check(store.Installed().count("GBA") && store.Installed().at("GBA") == "2026-12-13", "installed version");

    // A broken download leaves the installed pack alone.
    { std::ofstream(root + "/broken.zip") << "not a zip"; }
    auto bad = store.Install(root + "/broken.zip", "GBA", "2026-12-20");
    check(!bad.ok, "corrupt zip: fails");
    check(!store.CoverPath("GBA", "Golden Sun").empty(), "corrupt zip: old pack still answers");
    checkEq(store.Installed()["GBA"], "2026-12-13", "corrupt zip: version unchanged");
    check(!exists(root + "/.staging-GBA"), "corrupt zip: staging cleaned");

    // A pack built with another key version isn't installed (and isn't used).
    auto other = store.Install("tests/fixtures/art/GBA-v2.zip", "GBA", "2026-12-27");
    check(!other.ok, "other key version: refused");
    check(!store.CoverPath("GBA", "Golden Sun").empty(), "other key version: old pack kept");

    // Update in place.
    auto again = store.Install("tests/fixtures/art/GBA.zip", "GBA", "2026-12-20");
    check(again.ok, "update ok", again.text);
    checkEq(store.Installed()["GBA"], "2026-12-20", "updated version");
    check(!exists(root + "/.old-GBA"), "old copy removed");

    // A pack the builder carried over from an earlier week says so in its own
    // "version" file; that wins over the release tag in the download URL, or the
    // pack would show "Update" forever.
    auto carried = store.Install("tests/fixtures/art/GBA-carried.zip", "GBA", "2026-12-27");
    check(carried.ok, "carried-over pack ok", carried.text);
    checkEq(store.Installed()["GBA"], "2026-12-06", "carried-over pack keeps its own version");

    // A new Store (app restart) finds it.
    Art::Store reopened(root);
    check(!reopened.CoverPath("GBA", "Advance Wars").empty(), "found after restart");

    // A pack folder whose index has another key version is ignored on load.
    mkdir((root + "/NES").c_str(), 0755);
    { std::ofstream(root + "/NES/index.tsv") << "#plunder-art\tkeyVersion\t9\nsmb\tsmb.webp\n"; }
    reopened.Reload();
    checkEq(reopened.CoverPath("NES", "SMB"), "", "unknown key version ignored");
    check(!reopened.Installed().count("NES"), "unknown key version not listed as installed");

    check(store.Remove("GBA"), "remove");
    checkEq(store.CoverPath("GBA", "Golden Sun"), "", "removed: no cover");
    check(!exists(root + "/GBA"), "removed: folder gone");
}

void testFolderHasGames() {
    std::printf("art: folders with games\n");
    const std::string root = tempRoot("folders");
    check(!Art::FolderHasGames(root + "/missing"), "missing folder");
    check(!exists(root + "/missing"), "missing folder not created");
    check(!Art::FolderHasGames(root), "empty folder");
    { std::ofstream(root + "/.hidden") << "x"; }
    mkdir((root + "/.plunder-downloads").c_str(), 0755);
    { std::ofstream(root + "/.plunder-downloads/a.part") << "x"; }
    check(!Art::FolderHasGames(root), "only hidden files");
    mkdir((root + "/sub").c_str(), 0755);
    { std::ofstream(root + "/sub/Game.bin") << "x"; }
    check(Art::FolderHasGames(root), "game one folder down");
    { std::ofstream(root + "/Game.gba") << "x"; }
    check(Art::FolderHasGames(root), "game file");

    // Firmware files in empty system folders aren't games (Knulli/Batocera, Trimui).
    const std::string fw = tempRoot("firmware");
    { std::ofstream(fw + "/_info.txt") << "x"; }
    { std::ofstream(fw + "/gamelist.xml") << "x"; }
    { std::ofstream(fw + "/notes.cfg") << "x"; }
    { std::ofstream(fw + "/cover.png") << "x"; }
    for (const char* sub : {"/Imgs", "/images", "/media", "/_extra"}) {
        mkdir((fw + sub).c_str(), 0755);
        { std::ofstream(fw + sub + "/Game.gba") << "x"; }
    }
    check(!Art::FolderHasGames(fw), "only firmware files: no games");
    { std::ofstream(fw + "/Game.zip") << "x"; }
    check(Art::FolderHasGames(fw), "a zip next to firmware files is a game");
}

void testApplyCovers() {
    std::printf("art: covers in lists\n");
    const std::string root = tempRoot("apply");
    Art::Store store(root);
    check(store.Install("tests/fixtures/art/GBA.zip", "GBA", "v1").ok, "apply: pack installed");
    std::vector<ListItem> items(4);
    items[0].label = "Golden Sun";     items[0].imagePath = "https://site/gs.webp";
    items[1].label = "Unknown Game";   items[1].imagePath = "https://site/u.webp";
    items[2].label = "Advance Wars";   items[2].imagePath = "https://site/aw.webp"; items[2].console = "Nintendo GBA ROMs";
    items[3].label = "Advance Wars";   items[3].imagePath = "https://site/aw2.webp"; items[3].console = "NES ROMs";
    auto keyFor = [](const std::string& label) { return label.find("GBA") != std::string::npos ? std::string("GBA") : std::string("NES"); };
    Art::ApplyCovers(items, 0, "GBA", keyFor, store);
    check(items[0].imagePath.find("/GBA/covers/Golden Sun") != std::string::npos, "default console: pack cover", items[0].imagePath);
    checkEq(items[1].imagePath, "https://site/u.webp", "miss keeps the site cover");
    check(items[2].imagePath.find("/GBA/covers/Advance Wars") != std::string::npos, "item console used", items[2].imagePath);
    checkEq(items[3].imagePath, "https://site/aw2.webp", "item console without a pack keeps the site cover");

    std::vector<ListItem> more(2);
    more[0].label = "Golden Sun"; more[0].imagePath = "https://site/1";
    more[1].label = "Golden Sun"; more[1].imagePath = "https://site/2";
    Art::ApplyCovers(more, 1, "GBA", keyFor, store);
    checkEq(more[0].imagePath, "https://site/1", "items before 'from' untouched");
    check(more[1].imagePath.find("/covers/") != std::string::npos, "items from 'from' updated");

    std::vector<ListItem> consoles(1);
    consoles[0].label = "Golden Sun"; consoles[0].imagePath = "images/x.png";
    Art::ApplyCovers(consoles, 0, "", keyFor, store);
    checkEq(consoles[0].imagePath, "images/x.png", "no console: untouched (console lists)");
}

void testCoverShape() {
    std::printf("art: cover shape\n");
    using Art::CoverShape;
    const std::string dir = tempRoot("shape");
    const std::string path = dir + "/cover_shape";
    check(Art::LoadCoverShape(path) == CoverShape::Wide, "missing file: wide");
    check(Art::SaveCoverShape(path, CoverShape::Portrait), "save");
    check(Art::LoadCoverShape(path) == CoverShape::Portrait, "round trip portrait");
    Art::SaveCoverShape(path, CoverShape::Square);
    check(Art::LoadCoverShape(path) == CoverShape::Square, "round trip square");
    { std::ofstream(path) << "banana"; }
    check(Art::LoadCoverShape(path) == CoverShape::Wide, "garbage: wide");
    check(Art::NextCoverShape(CoverShape::Wide) == CoverShape::Square, "next: square");
    check(Art::NextCoverShape(CoverShape::Square) == CoverShape::Portrait, "next: portrait");
    check(Art::NextCoverShape(CoverShape::Portrait) == CoverShape::Wide, "next: wide");
    checkEq(Art::CoverShapeName(CoverShape::Portrait), "Portrait", "name");

    // The game page's cover box follows the setting: the largest box of the
    // shape that fits (Wide 3:2, Square 1:1, Portrait 2:3).
    int w = 0, h = 0;
    Art::FitCover(CoverShape::Portrait, 312, 300, w, h);
    check(w == 200 && h == 300, "portrait fits by height", std::to_string(w) + "x" + std::to_string(h));
    Art::FitCover(CoverShape::Portrait, 200, 600, w, h);
    check(w == 200 && h == 300, "portrait fits by width", std::to_string(w) + "x" + std::to_string(h));
    Art::FitCover(CoverShape::Square, 312, 436, w, h);
    check(w == 312 && h == 312, "square", std::to_string(w) + "x" + std::to_string(h));
    Art::FitCover(CoverShape::Wide, 312, 436, w, h);
    check(w == 312 && h == 208, "wide", std::to_string(w) + "x" + std::to_string(h));

    using Art::CardSize;
    // Each shape's default size keeps the layout it had before Card Size existed.
    auto wide = Art::LayoutFor(CoverShape::Wide, Art::DefaultCardSize(CoverShape::Wide), 1184, 24);
    check(wide.columns == 4 && wide.cardH == 254, "wide at 1184: today's layout",
          std::to_string(wide.columns) + " cols, h " + std::to_string(wide.cardH));
    check(wide.artH == wide.cardH - 16 - 58, "wide: art height");
    auto sq = Art::LayoutFor(CoverShape::Square, Art::DefaultCardSize(CoverShape::Square), 1184, 24);
    check(std::abs((sq.cardW - 16) - sq.artH) <= 1, "square art is square", std::to_string(sq.cardW) + "x" + std::to_string(sq.artH));
    check(sq.columns == 5, "square: 5 columns by default", std::to_string(sq.columns));
    auto pt = Art::LayoutFor(CoverShape::Portrait, Art::DefaultCardSize(CoverShape::Portrait), 1184, 24);
    const float ratio = (float)pt.artH / (pt.cardW - 16);
    check(ratio > 1.45f && ratio < 1.55f, "portrait art is 2:3", std::to_string(ratio));
    check(pt.columns == 6, "portrait: 6 columns by default", std::to_string(pt.columns));
    for (auto shape : {CoverShape::Wide, CoverShape::Square, CoverShape::Portrait}) {
        // Card Size: 4 / 5 / 6 per row on 16:9, whatever the shape.
        check(Art::LayoutFor(shape, CardSize::Big, 1184, 24).columns == 4, "big: 4 per row");
        check(Art::LayoutFor(shape, CardSize::Medium, 1184, 24).columns == 5, "medium: 5 per row");
        check(Art::LayoutFor(shape, CardSize::Small, 1184, 24).columns == 6, "small: 6 per row");
        for (auto size : {CardSize::Small, CardSize::Medium, CardSize::Big}) {
            auto small = Art::LayoutFor(shape, size, 600, 24);
            check(small.columns >= 2 && small.columns <= 8, "columns 2-8 at 600 px");
            check(small.columns * small.cardW + (small.columns - 1) * 24 <= 600, "fits 600 px");
            check(small.cardH == small.artH + 16 + 58, "card = art + strip");
        }
    }
    const std::string sizePath = dir + "/card_size";
    check(Art::LoadCardSize(sizePath, CoverShape::Portrait) == CardSize::Small, "no size saved: the shape's old size");
    check(Art::SaveCardSize(sizePath, CardSize::Medium), "save size");
    check(Art::LoadCardSize(sizePath, CoverShape::Wide) == CardSize::Medium, "round trip medium");
    check(Art::NextCardSize(CardSize::Big) == CardSize::Medium && Art::NextCardSize(CardSize::Small) == CardSize::Big, "next size");
    checkEq(Art::CardSizeName(CardSize::Big), "Big", "size name");
}

void testArtworkState() {
    std::printf("art: artwork screen states\n");
    using Art::RowState;
    using DS = Downloads::State;
    Art::PackInfo gba;
    gba.key = "GBA"; gba.version = "2026-12-13";
    std::map<std::string, std::string> none, installed{{"GBA", "2026-12-13"}}, older{{"GBA", "2026-12-06"}};
    check(Art::StateFor(gba, none, 1, std::nullopt) == RowState::Download, "not installed: Download");
    check(Art::StateFor(gba, installed, 1, std::nullopt) == RowState::Installed, "same version: Installed");
    check(Art::StateFor(gba, older, 1, std::nullopt) == RowState::Update, "older: Update");
    check(Art::StateFor(gba, none, 2, std::nullopt) == RowState::NeedsNewerApp, "other key version: needs newer app");
    check(Art::StateFor(gba, installed, 2, std::nullopt) == RowState::NeedsNewerApp, "other key version even if installed");
    check(Art::StateFor(gba, none, 1, DS::Queued) == RowState::Queued, "queued");
    check(Art::StateFor(gba, none, 1, DS::Paused) == RowState::Queued, "paused counts as queued");
    check(Art::StateFor(gba, none, 1, DS::Downloading) == RowState::Downloading, "downloading");
    check(Art::StateFor(gba, none, 1, DS::Finishing) == RowState::Downloading, "finishing counts as downloading");
    check(Art::StateFor(gba, none, 1, DS::Failed) == RowState::Download, "failed: Download again");
    check(Art::StateFor(gba, installed, 1, DS::Done) == RowState::Installed, "done + installed: Installed");

    std::vector<Art::PackInfo> packs(4);
    packs[0].key = "NES"; packs[1].key = "GBA"; packs[2].key = "PS"; packs[3].key = "SNES";
    auto mine = Art::MyConsoles(packs, [](const std::string& k) { return k == "GBA" || k == "SNES"; });
    check(mine == std::vector<std::string>{"GBA", "SNES"}, "my consoles: only with games, manifest order");
    check(Art::MyConsoles(packs, [](const std::string&) { return false; }).empty(), "no games: none");
}
}  // namespace

void testMediaStore() {
    std::printf("art: media store\n");
    const std::string root = tempRoot("media");
    const std::string gz = root + "/fixture.tsv.gz";
    std::system(("printf '#plunder-art\\tkeyVersion\\t1\\n#repo\\tlibretro-thumbnails/Nintendo_-_Game_Boy_Advance\\n"
                 "goldensun\\tGolden Sun (USA, Europe)\\tts\\tAbCdEfGhIjK\\n"
                 "advancewars\\tAdvance Wars (USA)\\tt\\thttps://cdn.example/movie480.mp4\\n"
                 "megamanzero\\tMega Man Zero (Europe)\\ts\\t\\n"
                 "tetrisanddrmario\\tTetris & Dr. Mario (USA)\\ts\\t\\n' | gzip > '" + gz + "'").c_str());
    std::vector<std::string> fetched;
    bool serve = true;
    auto fetch = [&](const std::string& url, const std::string& path) {
        fetched.push_back(url);
        if (!serve) return false;
        return std::system(("cp '" + gz + "' '" + path + "'").c_str()) == 0;
    };
    long long now = 1000000;
    Art::MediaStore store(root + "/cache", fetch, [&] { return now; }, /*async=*/false);
    bool pending = true;
    auto m = store.Find("GBA", "Golden Sun", &pending);
    check(m.has_value() && !pending, "media: fetched on first use, then found");
    check(fetched.size() == 1 && fetched[0] == "https://github.com/StefanAngelovski/plunder-art/releases/latest/download/media-GBA.tsv.gz",
          "media: the console's index URL", fetched.empty() ? "" : fetched[0]);
    if (m) {
        checkEq(m->titleUrl, "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master/Named_Titles/Golden%20Sun%20%28USA%2C%20Europe%29.png", "media: title URL");
        checkEq(m->snapUrl, "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master/Named_Snaps/Golden%20Sun%20%28USA%2C%20Europe%29.png", "media: snap URL");
        checkEq(m->trailer, "https://www.youtube.com/watch?v=AbCdEfGhIjK", "media: YouTube ID made a link");
        checkEq(m->youtubeId, "AbCdEfGhIjK", "media: YouTube ID");
    }
    auto aw = store.Find("GBA", "Advance Wars (USA)", nullptr);
    check(aw && aw->snapUrl.empty() && !aw->titleUrl.empty(), "media: title only");
    check(aw && aw->trailer == "https://cdn.example/movie480.mp4" && aw->youtubeId.empty(), "media: video file trailer");
    auto mm = store.Find("GBA", "Mega Man Zero", nullptr);
    check(mm && mm->titleUrl.empty() && mm->trailer.empty(), "media: snap only, no trailer");
    auto td = store.Find("GBA", "Tetris & Dr. Mario", nullptr);
    check(td && td->snapUrl.find("Tetris%20%26%20Dr.%20Mario") != std::string::npos, "media: & encoded", td ? td->snapUrl : "");
    check(!store.Find("GBA", "Not A Game", nullptr), "media: unknown title");
    check(fetched.size() == 1, "media: cached, not fetched again");
    // A week later it refreshes, but keeps answering from the cached copy.
    now += 8LL * 24 * 3600;
    check(store.Find("GBA", "Golden Sun", nullptr).has_value(), "media: stale copy still answers");
    check(fetched.size() == 2, "media: stale copy refreshed");
    // Offline: nothing cached -> nothing, no hang; not retried at once.
    serve = false;
    pending = false;
    check(!store.Find("SFC", "Golden Sun", &pending), "media: offline, nothing");
    check(!pending, "media: a failed fetch isn't pending");
    const size_t tries = fetched.size();
    store.Find("SFC", "Golden Sun", nullptr);
    check(fetched.size() == tries, "media: failed fetch not retried at once");
    now += 3600;
    store.Find("SFC", "Golden Sun", nullptr);
    check(fetched.size() == tries + 1, "media: retried later");
    check(!store.Find("", "Golden Sun", nullptr) && fetched.size() == tries + 1, "media: no console, no fetch");
    // A new store (next app start) reads the cache from disk.
    serve = false;
    Art::MediaStore again(root + "/cache", fetch, [&] { return now; }, false);
    check(again.Find("GBA", "Golden Sun", nullptr).has_value(), "media: cache survives restarts");
}

void testSteamMedia() {
    std::printf("art: steam media\n");
    check(Art::UsesSteam("PC") && Art::UsesSteam("SWITCH") && Art::UsesSteam("PS4"), "steam: PC and modern consoles");
    check(!Art::UsesSteam("GBA") && !Art::UsesSteam("DOS") && !Art::UsesSteam(""), "steam: not retro consoles");
    check(Art::UsesSteam("@windows") && Art::UsesSteam("@Windows") && Art::UsesSteam("@pc"), "steam: Windows filed under its own name");
    check(!Art::UsesSteam("@amiga"), "steam: other unknown consoles");

    checkEq(Art::SteamSearchTerm("Hollow Knight Silksong v1.0.30"), "Hollow Knight Silksong", "steam term: version");
    checkEq(Art::SteamSearchTerm("Hollow Knight Silksong GOG. 7z"), "Hollow Knight Silksong", "steam term: GOG archive");
    checkEq(Art::SteamSearchTerm("Hollow Knight Silksong [0100A1B2C3D4E000][v0] NSP"), "Hollow Knight Silksong", "steam term: Switch tags");
    checkEq(Art::SteamSearchTerm("Hollow Knight Silksong.nsp"), "Hollow Knight Silksong", "steam term: file extension");
    checkEq(Art::SteamSearchTerm("The Walking Dead: Michonne - A Telltale Miniseries (GOG)"),
            "The Walking Dead: Michonne - A Telltale Miniseries", "steam term: subtitle kept");
    checkEq(Art::SteamSearchTerm("UK Truck Simulator (PC ISO)"), "UK Truck Simulator", "steam term: (PC ISO)");
    checkEq(Art::SteamSearchTerm("Hydro Thunder [PC]"), "Hydro Thunder", "steam term: [PC]");
    checkEq(Art::SteamSearchTerm("Tzar: The Burden of the Crown | \xE6\xB2\x99\xE7\x9A\x87"), "Tzar: The Burden of the Crown", "steam term: other script");
    checkEq(Art::SteamSearchTerm("Some Game Build 12345 Repack"), "Some Game", "steam term: build and repack");
    checkEq(Art::SteamSearchTerm("FIFA 13"), "FIFA 13", "steam term: a number in the name stays");
    checkEq(Art::SteamSearchTerm("Grand. Theft. Auto. V.v 1.0.3179.zip"), "Grand Theft Auto V", "steam term: dotted words, v + version");
    checkEq(Art::SteamSearchTerm("Some.Game.v1.2.3"), "Some Game", "steam term: scene dots");
    checkEq(Art::SteamSearchTerm("Dr. Mario 64"), "Dr. Mario 64", "steam term: a dot in the name stays");
    // A site's edition Steam doesn't list under that name: the game's own name, tried next.
    checkEq(Art::SteamBaseName("Warhammer 40,000: Rogue Trader \xE2\x80\x93 Voidfarer Edition"), "Warhammer 40,000: Rogue Trader", "steam base: '- X Edition'");
    checkEq(Art::SteamBaseName("The Witcher 3: Wild Hunt - Game of the Year Edition"), "The Witcher 3: Wild Hunt", "steam base: '- GOTY Edition'");
    checkEq(Art::SteamBaseName("Fallout 4: Game of the Year Edition"), "Fallout 4", "steam base: ': X Edition'");
    checkEq(Art::SteamBaseName("Cyberpunk 2077 Ultimate Edition"), "Cyberpunk 2077", "steam base: 'X Edition' at the end");
    checkEq(Art::SteamBaseName("Dark Souls Remastered"), "", "steam base: no edition");
    checkEq(Art::SteamBaseName("Hollow Knight"), "", "steam base: a plain name");
    checkEq(Art::SteamBaseName("Edition"), "", "steam base: nothing left");

    const std::string search = R"({"total":3,"items":[
        {"type":"app","name":"Hollow Knight: Silksong - Official Soundtrack","id":3928720},
        {"type":"app","name":"Hollow Knight: Silksong™","id":1030300},
        {"type":"app","name":"Hollow Knight","id":367520}]})";
    check(Art::SteamPickApp(search, "Hollow Knight Silksong") == 1030300, "steam: exact name, not the soundtrack");
    check(Art::SteamPickApp(search, "Hollow Knight") == 367520, "steam: the first game");
    check(Art::SteamPickApp(R"({"total":1,"items":[{"type":"app","name":"DOOM Eternal","id":782330}]})", "Doom") == 0,
          "steam: a near match doesn't count");
    check(Art::SteamPickApp("not json", "Doom") == 0, "steam: bad reply");
    const std::string gta = R"({"total":2,"items":[
        {"type":"app","name":"Grand Theft Auto V Enhanced","id":3240220},
        {"type":"app","name":"Grand Theft Auto: Vice City \u2013 The Definitive Edition","id":1546990}]})";
    check(Art::SteamPickApp(gta, "Grand Theft Auto V") == 3240220, "steam: the name + an edition (Enhanced)");
    {
        bool edition = false;
        Art::SteamPickApp(gta, "Grand Theft Auto V", &edition);
        check(edition, "steam: tells it's an edition");
        Art::SteamPickApp(search, "Hollow Knight", &edition);
        check(!edition, "steam: tells it's the game itself");
    }
    check(Art::SteamPickApp(gta, "Grand Theft Auto Vice City") == 1546990, "steam: the name + The Definitive Edition");
    checkEq(Art::SteamSearchTerm("Grand Theft Auto Vice City. 7z"), "Grand Theft Auto Vice City", "steam term: 'Name. 7z'");
    check(Art::SteamPickApp(R"STEAM({"total":1,"items":[{"type":"app","name":"Grand Theft Auto: Vice City – The Definitive Edition","id":1546990,"price":{"currency":"USD","initial":5999,"final":5999},"tiny_image":"https:\/\/shared.akamai.steamstatic.com\/store_item_assets\/steam\/apps\/1546990\/capsule_231x87.jpg?t=1781138647","metascore":"","platforms":{"windows":true,"mac":false,"linux":false},"streamingvideo":false,"controller_support":"full"}]})STEAM", Art::SteamSearchTerm("Grand Theft Auto Vice City. 7z")) == 1546990,
          "steam: Vice City from Steam's real reply");
    check(Art::SteamPickApp(R"({"total":2,"items":[{"type":"app","name":"Doom Remastered","id":2},{"type":"app","name":"DOOM","id":1}]})", "Doom") == 1,
          "steam: an exact name beats an edition");
    check(Art::SteamPickApp(R"({"total":1,"items":[{"type":"app","name":"Hollow Knight Silksong","id":3}]})", "Hollow Knight") == 0,
          "steam: a sequel isn't an edition");

    const std::string details = R"({"1030300":{"success":true,"data":{
        "screenshots":[
          {"id":0,"path_thumbnail":"https://cdn/ss_a.600x338.jpg","path_full":"https://cdn/ss_a.1920x1080.jpg"},
          {"id":1,"path_thumbnail":"https://cdn/ss_b.600x338.jpg","path_full":"https://cdn/ss_b.1920x1080.jpg"},
          {"id":2,"path_thumbnail":"https://cdn/ss_c.600x338.jpg"},
          {"id":3,"path_thumbnail":"https://cdn/ss_d.600x338.jpg"},
          {"id":4,"path_thumbnail":"https://cdn/ss_e.600x338.jpg"}],
        "movies":[
          {"id":1,"name":"Teaser","hls_h264":"https://video/1/hls.m3u8","highlight":false},
          {"id":2,"name":"Release Trailer","hls_h264":"https://video/2/hls.m3u8","highlight":true}],
        "short_description":"Discover a vast, haunted kingdom &amp; ascend to the peak of a land ruled by &quot;silk and song&quot;.",
        "genres":[{"id":"1","description":"Action"},{"id":"25","description":"Adventure"}],
        "developers":["Team Cherry"]}}})";
    auto d = Art::SteamParseDetails(details, 1030300);
    check(d.has_value(), "steam: details parsed");
    if (d) {
        check(d->shots.size() == 4 && d->shots[0] == "https://cdn/ss_a.1920x1080.jpg" && d->shots[1] == "https://cdn/ss_b.1920x1080.jpg" &&
              d->shots[2] == "https://cdn/ss_c.600x338.jpg", "steam: 4 screenshots, full size where there is one");
        checkEq(d->trailer, "https://video/2/hls.m3u8", "steam: highlighted trailer");
        check(d->youtubeId.empty() && d->titleUrl.empty() && d->snapUrl.empty(), "steam: no libretro fields");
        check(d->heroUrls.size() == 2 &&
              d->heroUrls[0] == "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/1030300/library_hero.jpg" &&
              d->heroUrls[1] == "https://cdn/ss_a.1920x1080.jpg", "steam: hero art, then the first big screenshot");
        checkEq(d->logoUrl, "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/1030300/logo.png", "steam: logo");
        checkEq(d->summary, "Discover a vast, haunted kingdom & ascend to the peak of a land ruled by \"silk and song\".", "steam: summary, entities decoded");
        checkEq(d->genres, "Action, Adventure", "steam: genres");
        checkEq(d->developer, "Team Cherry", "steam: developer");
    }
    check(!Art::SteamParseDetails(R"({"5":{"success":false}})", 5), "steam: unknown app");
    check(!Art::SteamParseDetails(R"({"5":{"success":true,"data":{}}})", 5), "steam: nothing to show");
    auto noMovie = Art::SteamParseDetails(R"({"5":{"success":true,"data":{"screenshots":[{"path_thumbnail":"https://x/a.jpg"}]}}})", 5);
    check(noMovie && noMovie->trailer.empty() && noMovie->shots.size() == 1, "steam: screenshots without a trailer");

    // Lookups: two requests, then the cache; "not on Steam" cached; failures not.
    const std::string root = tempRoot("steam");
    std::vector<std::string> urls;
    bool online = true;
    auto fetch = [&](const std::string& url) -> std::optional<std::string> {
        urls.push_back(url);
        if (!online) return std::nullopt;
        if (url.find("storesearch") != std::string::npos)
            return url.find("Nothing") != std::string::npos || url.find("Edition") != std::string::npos ? std::string(R"({"total":0,"items":[]})")
                 : url.find("Rogue%20Trader") != std::string::npos ? std::string(R"({"total":1,"items":[{"type":"app","name":"Rogue Trader","id":77}]})")
                 : url.find("Old%20Game") != std::string::npos ? std::string(R"({"total":1,"items":[{"type":"app","name":"Old Game Remastered","id":42}]})")
                 : search;
        // The details reply is keyed by the app asked for.
        const size_t at = url.find("appids=");
        std::string reply = details;
        if (at != std::string::npos) {
            const std::string id = url.substr(at + 7, url.find('&', at) - at - 7);
            reply.replace(reply.find("1030300"), 7, id);
        }
        return reply;
    };
    long long now = 5000000;
    Art::SteamMedia steam(root, fetch, [&] { return now; });
    auto m = steam.Find("Hollow Knight Silksong v1.0.30");
    check(m && m->shots.size() == 4 && m->trailer == "https://video/2/hls.m3u8", "steam: found");
    check(urls.size() == 2 && urls[0].find("term=Hollow%20Knight%20Silksong&") != std::string::npos &&
          urls[1].find("appids=1030300") != std::string::npos, "steam: search then details", urls.empty() ? "" : urls[0]);
    auto again = steam.Find("Hollow Knight Silksong GOG. 7z");
    check(again && again->shots == m->shots && again->trailer == m->trailer && urls.size() == 2, "steam: cached (same game, other title)");
    check(again && again->heroUrls == m->heroUrls && again->logoUrl == m->logoUrl && again->summary == m->summary &&
          again->genres == m->genres && again->developer == m->developer, "steam: cached page details");
    check(m && m->steamAppId == 1030300 && again && again->steamAppId == 1030300, "steam: the app id, fresh and cached");
    // The portrait cover: its real (hashed) file from the store's items service.
    const std::string items = R"({"response":{"store_items":[{"appid":3650210,"assets":{"asset_url_format":"steam/apps/3650210/${FILENAME}?t=1795627082","header":"3dd3/header.jpg","library_capsule":"1784/library_capsule.jpg","library_capsule_2x":"1784/library_capsule_2x.jpg"}}]}})";
    check(Art::SteamParseCover(items) == "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/3650210/1784/library_capsule_2x.jpg?t=1795627082",
          "steam cover: the 2x library capsule", Art::SteamParseCover(items));
    check(Art::SteamParseCover(R"({"response":{"store_items":[{"appid":5,"assets":{"asset_url_format":"steam/apps/5/${FILENAME}","library_capsule":"a/library_capsule.jpg"}}]}})") ==
          "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/5/a/library_capsule.jpg", "steam cover: 1x when no 2x");
    check(Art::SteamParseCover(R"({"response":{"store_items":[{"appid":5,"assets":{"asset_url_format":"steam/apps/5/${FILENAME}","header":"h.jpg"}}]}})").empty(),
          "steam cover: none without a library capsule");
    check(Art::SteamParseCover("nope").empty(), "steam cover: not json");
    std::vector<std::string> coverUrls;
    Art::SteamMedia covers(root, [&](const std::string& url) -> std::optional<std::string> {
        coverUrls.push_back(url);
        return url.find("3650210") != std::string::npos ? std::optional<std::string>(items) : std::optional<std::string>(R"({"response":{}})");
    }, [&] { return now; });
    check(covers.Cover(3650210).find("library_capsule_2x.jpg") != std::string::npos && coverUrls.size() == 1 &&
          coverUrls[0].find("IStoreBrowseService/GetItems") != std::string::npos && coverUrls[0].find("3650210") != std::string::npos, "steam cover: fetched",
          coverUrls.empty() ? "" : coverUrls[0]);
    check(covers.Cover(3650210).find("library_capsule_2x.jpg") != std::string::npos && coverUrls.size() == 1, "steam cover: cached");
    check(covers.Cover(77).empty() && covers.Cover(77).empty() && coverUrls.size() == 2, "steam cover: none, cached too");
    check(covers.Cover(0).empty() && coverUrls.size() == 2, "steam cover: no app, no request");
    check(!steam.Find("Nothing Like It") && urls.size() == 3, "steam: not on Steam");
    check(!steam.Find("Nothing Like It") && urls.size() == 3, "steam: not on Steam, cached");
    online = false;
    check(!steam.Find("Hollow Knight") && urls.size() == 4, "steam: offline");
    check(!steam.Find("Hollow Knight") && urls.size() == 5, "steam: a failure isn't cached");
    check(!steam.Find("") && !steam.Find("(GOG)") && urls.size() == 5, "steam: no name, no request");
    now += 8LL * 24 * 3600;
    online = true;
    check(steam.Find("Hollow Knight Silksong").has_value() && urls.size() == 7, "steam: refreshed after a week");
    Art::SteamMedia restarted(root, fetch, [&] { return now; });
    check(restarted.Find("Hollow Knight Silksong").has_value() && urls.size() == 7, "steam: cache survives restarts");
    // A cache file from before the page details (no format version): fetched again.
    {
        std::ofstream old(root + "/steam-" + Art::Key("Hollow Knight") + ".txt", std::ios::trunc);
        old << now << '\t' << 367520 << "\ns\thttps://cdn/old.jpg\n";
    }
    auto refreshed = restarted.Find("Hollow Knight");
    check(refreshed && urls.size() == 9 && !refreshed->summary.empty(), "steam: old cache format refetched");
    // Only a re-release on Steam: its art and text, but not its logo (it names the other edition).
    auto remaster = restarted.Find("Old Game");
    check(remaster && !remaster->heroUrls.empty() && remaster->logoUrl.empty(), "steam: an edition's logo isn't used");
    auto remaster2 = restarted.Find("Old Game");
    check(remaster2 && remaster2->logoUrl.empty() && urls.size() == 11, "steam: ... nor from the cache");
    // Not on Steam under the site's edition name: the game's own name instead.
    auto voidfarer = restarted.Find("Rogue Trader - Voidfarer Edition");
    check(voidfarer && !voidfarer->heroUrls.empty() && urls.size() == 14 && urls[11].find("Voidfarer") != std::string::npos &&
          urls[12].find("term=Rogue%20Trader&") != std::string::npos && urls[13].find("appids=77") != std::string::npos,
          "steam: an edition found under the game's name", urls.size() > 12 ? urls[12] : "");
    check(voidfarer && voidfarer->logoUrl.empty(), "steam: ... without the logo (it doesn't name the edition)");
    check(restarted.Find("Rogue Trader - Voidfarer Edition") && urls.size() == 14, "steam: ... cached");
}

int main() {
    testMediaStore();
    testSteamMedia();
    testKeys();
    testRetailAndChoice();
    testIndex();
    testManifest();
    testStore();
    testFolderHasGames();
    testApplyCovers();
    testCoverShape();
    testArtworkState();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
