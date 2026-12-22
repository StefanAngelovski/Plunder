// RetroAchievements: console ids, matching a page's title to RetroAchievements' games, the
// server's answers, the sign-in file and ROM hashes. Offline (answers are inline JSON).
#include "../src/retro/RetroAchievements.h"
#include "../src/retro/RetroAccount.h"
#include "../src/retro/RetroHash.h"

#include <archive.h>
#include <archive_entry.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

using namespace Retro;

static void testConsoles() {
    CHECK(ConsoleFor("GBA") == 5);
    CHECK(ConsoleFor("FC") == 7);
    CHECK(ConsoleFor("SFC") == 3);
    CHECK(ConsoleFor("PS") == 12);
    CHECK(ConsoleFor("PS2") == 21);
    CHECK(ConsoleFor("MD") == 1);
    CHECK(ConsoleFor("PSP") == 41);
    CHECK(ConsoleFor("NDS") == 18);
    CHECK(ConsoleFor("PC") == 0);       // no achievements for Windows games
    CHECK(ConsoleFor("") == 0);
}

static void testFold() {
    CHECK(FoldTitle("Pokemon - Emerald Version (USA, Europe)") == "pokemonemeraldversion");
    CHECK(FoldTitle("Pokemon Emerald Version") == "pokemonemeraldversion");
    CHECK(FoldTitle("Legend of Zelda, The - A Link to the Past (USA)") == FoldTitle("Legend of Zelda, The: A Link to the Past"));
    CHECK(FoldTitle("The Legend of Zelda: A Link to the Past [!]") == FoldTitle("Legend of Zelda, The: A Link to the Past"));
    CHECK(FoldTitle("Pok\xC3\xA9mon Ruby") == "pokemonruby");   // é folds to e
    CHECK(FoldTitle("Reloaded (USA)") == "reloaded");
}

static const char* kSystemGames = R"({"Success":true,"Response":[
 {"ID":515,"Title":"Pokemon Emerald Version","ImageIcon":"/Images/1.png","NumAchievements":101,"NumLeaderboards":0,"Points":930},
 {"ID":24905,"Title":"~Hack~ Pokemon Emerald Version","NumAchievements":40,"Points":300},
 {"ID":9,"Title":"Legend of Zelda, The: A Link to the Past","NumAchievements":60,"Points":500},
 {"ID":77,"Title":"Empty Game","NumAchievements":0,"Points":0}]})";

static void testSystemGamesAndMatch() {
    const auto games = ParseSystemGames(kSystemGames);
    CHECK(games.size() == 4);
    CHECK(!games.empty() && games[0].id == 515 && games[0].title == "Pokemon Emerald Version" && games[0].achievements == 101 && games[0].points == 930);
    auto m = MatchByName("Pokemon - Emerald Version (USA, Europe)", games);
    CHECK(m && m->id == 515);                                   // never the ~Hack~ one
    m = MatchByName("The Legend of Zelda - A Link to the Past (Europe)", games);
    CHECK(m && m->id == 9);
    CHECK(!MatchByName("Empty Game (USA)", games));            // no achievements: nothing to show
    m = MatchByName("Pokemon Emerald (Japan)", games);         // sites leave out "Version"
    CHECK(m && m->id == 515);
    CHECK(!MatchByName("Pokemon", games));                     // not the same name
    m = MatchByName("~Hack~ Pokemon Emerald Version", games);   // a hack's own page finds the hack
    CHECK(m && m->id == 24905);
    CHECK(ParseSystemGames("not json").empty());
}

static const char* kPatch = R"({"Success":true,"PatchData":{"ID":515,"Title":"Pokemon Emerald Version","ConsoleID":5,
 "ImageIconURL":"https://media.retroachievements.org/Images/1.png","Achievements":[
 {"ID":1001,"Title":"Champion","Description":"Defeat the Elite Four","Flags":3,"Points":25,"BadgeName":"12345","Rarity":12.5,"RarityHardcore":8.25},
 {"ID":1002,"Title":"Unofficial","Description":"x","Flags":5,"Points":5,"BadgeName":"1"},
 {"ID":1003,"Title":"First Steps","Description":"Choose a starter","Flags":3,"Points":1,"BadgeName":"00042","Rarity":90}]}})";

static void testPatch() {
    GameSet set;
    std::string error;
    bool badToken = true;
    CHECK(ParsePatch(kPatch, set, error, badToken));
    CHECK(!badToken);
    CHECK(set.id == 515 && set.title == "Pokemon Emerald Version");
    CHECK(set.achievements.size() == 2);                       // core only
    CHECK(!set.achievements.empty() && set.achievements[0].id == 1001 && set.achievements[0].title == "Champion" &&
          set.achievements[0].description == "Defeat the Elite Four" && set.achievements[0].points == 25 &&
          set.achievements[0].badge == "12345" && set.achievements[0].rarity > 12.4f && set.achievements[0].rarityHardcore > 8.2f);
    CHECK(BadgeUrl("12345", false) == "https://media.retroachievements.org/Badge/12345.png");
    CHECK(BadgeUrl("12345", true) == "https://media.retroachievements.org/Badge/12345_lock.png");
    CHECK(AchievementUrl(1001) == "https://retroachievements.org/achievement/1001");
    CHECK(TotalPoints(set) == 26);

    GameSet none;
    CHECK(!ParsePatch(R"({"Success":false,"Status":401,"Code":"invalid_credentials","Error":"Invalid user/token combination."})", none, error, badToken));
    CHECK(badToken);
    CHECK(!ParsePatch(R"({"Success":false,"Error":"Unknown game"})", none, error, badToken));
    CHECK(!badToken && error == "Unknown game");
}

static void testLoginUnlocksGameId() {
    std::string user, token, error;
    int score = 0;
    CHECK(ParseLogin(R"({"Success":true,"User":"Phys","Token":"abc123","Score":1200,"SoftcoreScore":40})", user, token, score, error));
    CHECK(user == "Phys" && token == "abc123" && score == 1200);
    CHECK(!ParseLogin(R"({"Success":false,"Error":"Invalid User/Password combination. Please try again"})", user, token, score, error));
    CHECK(error == "Invalid User/Password combination. Please try again");
    CHECK(!ParseLogin("", user, token, score, error) && !error.empty());

    const auto u = ParseUnlocks(R"({"Success":true,"UserUnlocks":[1001,1003],"GameID":515,"HardcoreMode":false})");
    CHECK(u.size() == 2 && u[0] == 1001 && u[1] == 1003);
    CHECK(ParseUnlocks(R"({"Success":false})").empty());
    CHECK(ParseGameId(R"({"Success":true,"GameID":515})") == 515);
    CHECK(ParseGameId(R"({"Success":true,"GameID":0})") == 0);
    CHECK(ParseGameId("oops") == 0);
}

static std::string tempDir() {
    char tmpl[] = "/tmp/plunder-retro-XXXXXX";
    return mkdtemp(tmpl) ? tmpl : "/tmp";
}

static void testAccountFile() {
    const std::string dir = tempDir();
    const std::string file = dir + "/retroachievements_login.txt";
    CHECK(SaveAccount(file, {"Phys", "tok\nen", 1200}) == false);   // a token with a line break is refused
    CHECK(SaveAccount(file, {"Phys", "abc123", 1200}));
    Account a;
    CHECK(LoadAccount(file, a) && a.user == "Phys" && a.token == "abc123" && a.score == 1200);
    std::remove(file.c_str());
    CHECK(!LoadAccount(file, a));
}

static void testHashes() {
    const std::string dir = tempDir();
    std::string rom(64 * 1024, '\0');
    for (size_t i = 0; i < rom.size(); ++i) rom[i] = (char)(i * 7 + 3);
    const std::string raw = dir + "/Game (USA).gba";
    std::ofstream(raw, std::ios::binary).write(rom.data(), (std::streamsize)rom.size());
    const std::string h = HashRom(5, raw);
    CHECK(h.size() == 32);
    // The same ROM zipped: the file inside is hashed, not the zip.
    const std::string zip = dir + "/Game (USA).zip";
    {
        archive* a = archive_write_new();
        archive_write_set_format_zip(a);
        archive_write_open_filename(a, zip.c_str());
        archive_entry* e = archive_entry_new();
        archive_entry_set_pathname(e, "Game (USA).gba");
        archive_entry_set_size(e, (la_int64_t)rom.size());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_write_header(a, e);
        archive_write_data(a, rom.data(), rom.size());
        archive_entry_free(e);
        archive_write_close(a);
        archive_write_free(a);
    }
    CHECK(HashRom(5, zip) == h);
    CHECK(HashRom(5, dir + "/missing.gba").empty());
    CHECK(HashRom(0, raw).empty());
    // The page's installed files: the first one that hashes (a folder's .cue before its .bin).
    CHECK(HashInstalled(5, {dir + "/missing.gba", raw}) == h);
}

int main() {
    testConsoles();
    testFold();
    testSystemGamesAndMatch();
    testPatch();
    testLoginUnlocksGameId();
    testAccountFile();
    testHashes();
    if (failures) { std::printf("retro tests: %d failed\n", failures); return 1; }
    std::printf("retro tests passed\n");
    return 0;
}
