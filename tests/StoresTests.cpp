// PC store libraries (src/stores): Steam's files, Heroic's caches, Lutris's database, merging
// and the launch URIs. Builds its fixtures in a temporary folder (no real launcher needed).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <sqlite3.h>

#include "../src/stores/HeroicStore.h"
#include "../src/stores/LutrisStore.h"
#include "../src/stores/SteamAppInfo.h"
#include "../src/stores/SteamStore.h"
#include "../src/stores/StoreLibrary.h"
#include "../src/stores/Vdf.h"
#include "../src/stores/WindowsStores.h"
#include "../src/stores/StoreCatalog.h"
#include "../src/stores/EpicStorePage.h"
#include "../src/app/libraryScreen/LibraryModel.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

using namespace Stores;

static void mkdirs(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur += path[i];
        if (path[i] == '/' && i > 0) mkdir(cur.c_str(), 0755);
    }
    mkdir(path.c_str(), 0755);
}
static void write(const std::string& path, const std::string& text) {
    mkdirs(path.substr(0, path.find_last_of('/')));
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}
static const StoreGame* find(const std::vector<StoreGame>& games, const std::string& store, const std::string& id) {
    for (const auto& g : games) if (g.store == store && g.id == id) return &g;
    return nullptr;
}

// ---- A binary appinfo.vdf (format 0x28 inline keys, or 0x29 with a string table) ----
struct AppInfoWriter {
    bool table;
    std::vector<std::string> strings;
    std::string body;
    explicit AppInfoWriter(bool t) : table(t) {}
    void u32(std::string& o, uint32_t v) { for (int i = 0; i < 4; ++i) o += (char)((v >> (8 * i)) & 0xff); }
    void key(std::string& o, const std::string& k) {
        if (!table) { o += k; o += '\0'; return; }
        size_t i = 0;
        while (i < strings.size() && strings[i] != k) ++i;
        if (i == strings.size()) strings.push_back(k);
        u32(o, (uint32_t)i);
    }
    // appinfo { appid <int>, common { name, type }, extended { developer } }
    void app(uint32_t id, const std::string& name, const std::string& type) {
        std::string kv;
        kv += '\x00'; key(kv, "appinfo");
        kv += '\x02'; key(kv, "appid"); u32(kv, id);
        kv += '\x00'; key(kv, "common");
        kv += '\x01'; key(kv, "name"); kv += name; kv += '\0';
        kv += '\x01'; key(kv, "type"); kv += type; kv += '\0';
        kv += '\x07'; key(kv, "gameid"); kv += std::string(8, '\x01');
        kv += '\x08';
        kv += '\x00'; key(kv, "extended");
        kv += '\x01'; key(kv, "developer"); kv += "Someone"; kv += '\0';
        kv += '\x08';
        kv += '\x08';
        kv += '\x08';
        std::string head(4 + 4 + 8 + 20 + 4 + 20, '\x02');   // info state .. binary SHA-1
        u32(body, id);
        u32(body, (uint32_t)(head.size() + kv.size()));
        body += head + kv;
    }
    std::string file() {
        std::string out;
        u32(out, table ? 0x07564429 : 0x07564428);
        u32(out, 1);
        std::string end;
        u32(end, 0);   // the last app id
        if (!table) return out + body + end;
        const uint64_t off = out.size() + 8 + body.size() + end.size();
        for (int i = 0; i < 8; ++i) out += (char)((off >> (8 * i)) & 0xff);
        out += body + end;
        u32(out, (uint32_t)strings.size());
        for (const auto& s : strings) { out += s; out += '\0'; }
        return out;
    }
};

static void testVdf() {
    const VdfNode n = ParseVdf(
        "// comment\n\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"/home/u/.local/share/Steam\"\n"
        "\t\t\"apps\" { \"620\" \"123\" }\n\t}\n\t\"1\" { \"path\" \"/mnt/Games \\\"SSD\\\"\" }\n}\n");
    const VdfNode* lf = n.get("LibraryFolders");   // keys compare case-insensitively
    CHECK(lf && lf->children.size() == 2);
    CHECK(lf && lf->get("0") && lf->get("0")->str("path") == "/home/u/.local/share/Steam");
    CHECK(lf && lf->get("1") && lf->get("1")->str("PATH") == "/mnt/Games \"SSD\"");
    CHECK(lf && lf->get("0")->get("apps") && lf->get("0")->get("apps")->str("620") == "123");
    // A cut file keeps what came before.
    const VdfNode cut = ParseVdf("\"AppState\" { \"appid\" \"10\" \"name\" \"Counter");
    CHECK(cut.get("AppState") && cut.get("AppState")->str("appid") == "10");
    CHECK(ParseVdf("").children.empty());
}

static void testAppInfo(const std::string& tmp) {
    for (bool table : {false, true}) {
        AppInfoWriter w(table);
        w.app(620, "Portal 2", "Game");
        w.app(1493710, "Proton Experimental", "Tool");
        w.app(323170, "Portal 2 - The Final Hours", "Video");
        const std::string path = tmp + (table ? "/appinfo29.vdf" : "/appinfo28.vdf");
        write(path, w.file());
        const auto all = ReadSteamAppInfo(path);
        CHECK(all.size() == 3);
        CHECK(all.count(620) && all.at(620).name == "Portal 2" && all.at(620).type == "game");
        CHECK(all.count(1493710) && all.at(1493710).type == "tool");
        std::map<uint32_t, bool> wanted{{620, true}};
        const auto some = ReadSteamAppInfo(path, &wanted);
        CHECK(some.size() == 1 && some.count(620));
    }
    write(tmp + "/appinfo-bad.vdf", "not an appinfo file at all");
    CHECK(ReadSteamAppInfo(tmp + "/appinfo-bad.vdf").empty());
    CHECK(ReadSteamAppInfo(tmp + "/missing.vdf").empty());
}

static void testSteam(const std::string& tmp) {
    const std::string home = tmp + "/home";
    const std::string root = home + "/.local/share/Steam";
    const std::string lib2 = tmp + "/ssd/SteamLibrary";
    write(root + "/steamapps/libraryfolders.vdf",
          "\"libraryfolders\" { \"0\" { \"path\" \"" + root + "\" } \"1\" { \"path\" \"" + lib2 + "\" } }");
    write(root + "/steamapps/appmanifest_620.acf",
          "\"AppState\" { \"appid\" \"620\" \"name\" \"Portal 2\" \"StateFlags\" \"4\" \"SizeOnDisk\" \"12884901888\" }");
    write(lib2 + "/steamapps/appmanifest_1493710.acf",
          "\"AppState\" { \"appid\" \"1493710\" \"name\" \"Proton Experimental\" \"StateFlags\" \"4\" }");
    write(lib2 + "/steamapps/appmanifest_400.acf",   // still downloading: not installed yet
          "\"AppState\" { \"appid\" \"400\" \"name\" \"Portal\" \"StateFlags\" \"1026\" }");
    write(lib2 + "/steamapps/appmanifest_70.acf",    // not in appinfo: kept by its manifest's name
          "\"AppState\" { \"appid\" \"70\" \"name\" \"Half-Life\" \"StateFlags\" \"4\" }");
    write(root + "/config/loginusers.vdf",
          "\"users\" { \"76561197960265729\" { \"AccountName\" \"old\" \"MostRecent\" \"0\" }"
          " \"76561198000000000\" { \"AccountName\" \"me\" \"MostRecent\" \"1\" } }");
    // 76561198000000000 - 76561197960265728 = 39734272
    write(root + "/userdata/39734272/config/localconfig.vdf",
          "\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"220\" { \"LastPlayed\" \"1\" }"
          " \"323170\" { } } } } } }");
    write(root + "/userdata/1/config/localconfig.vdf",   // another user's games: not listed
          "\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"8930\" { } } } } } }");
    write(root + "/appcache/librarycache/620/abc123/library_600x900.jpg", "jpg");
    write(root + "/appcache/librarycache/105600_library_600x900.jpg", "jpg");
    AppInfoWriter w(true);
    w.app(620, "Portal 2", "Game");
    w.app(220, "Half-Life 2", "game");
    w.app(105600, "Terraria", "Game");
    w.app(400, "Portal", "Game");
    w.app(323170, "Portal 2 - The Final Hours", "Video");
    w.app(1493710, "Proton Experimental", "Tool");
    w.app(8930, "Civilization V", "Game");
    write(root + "/appcache/appinfo.vdf", w.file());

    const auto roots = SteamRoots(home);
    CHECK(roots.size() == 1 && roots[0] == root);
    const auto games = ReadSteam(root);
    const StoreGame* portal2 = find(games, "steam", "620");
    CHECK(portal2 && portal2->installed && portal2->title == "Portal 2" && portal2->sizeBytes == 12884901888LL);
    CHECK(portal2 && portal2->playUri == "steam://rungameid/620" && portal2->installUri == "steam://install/620");
    CHECK(portal2 && portal2->storeUri == "steam://store/620");
    CHECK(portal2 && portal2->coverPath == root + "/appcache/librarycache/620/abc123/library_600x900.jpg");
    const StoreGame* hl2 = find(games, "steam", "220");
    CHECK(hl2 && !hl2->installed && hl2->title == "Half-Life 2" && hl2->coverPath.empty());
    CHECK(hl2 && hl2->coverUrl.find("/220/library_600x900.jpg") != std::string::npos);
    const StoreGame* terraria = find(games, "steam", "105600");
    CHECK(terraria && !terraria->installed && terraria->coverPath == root + "/appcache/librarycache/105600_library_600x900.jpg");
    const StoreGame* portal = find(games, "steam", "400");
    CHECK(portal && !portal->installed);
    const StoreGame* hl = find(games, "steam", "70");
    CHECK(hl && hl->installed && hl->title == "Half-Life");
    CHECK(!find(games, "steam", "1493710"));   // Proton: a tool
    CHECK(!find(games, "steam", "323170"));    // a video
    CHECK(!find(games, "steam", "8930"));      // another account's
    CHECK(games.size() == 5);
}

static void testHeroic(const std::string& tmp) {
    const std::string home = tmp + "/hhome";
    const std::string dir = home + "/.var/app/com.heroicgameslauncher.hgl/config/heroic";
    write(dir + "/store_cache/legendary_library.json",
          "{\"library\":[{\"app_name\":\"Fortnite\",\"title\":\"Fortnite\",\"runner\":\"legendary\","
          "\"art_square\":\"https://cdn1.epicgames.com/fn.jpg\",\"store_url\":\"https://store.epicgames.com/p/fortnite\"},"
          "{\"app_name\":\"Sugar\",\"title\":\"Hades\",\"art_cover\":\"https://cdn1.epicgames.com/hades.jpg\"},"
          "{\"app_name\":\"dlc1\",\"title\":\"A DLC\",\"install\":{\"is_dlc\":true}},"
          "{\"app_name\":\"bad\",\"title\":\"Bad link\",\"store_url\":\"javascript:alert(1)\"}]}");
    write(dir + "/legendaryConfig/legendary/installed.json",
          "{\"Sugar\":{\"app_name\":\"Sugar\",\"title\":\"Hades\",\"install_path\":\"/g/Hades\",\"install_size\":15000000000}}");
    write(dir + "/store_cache/gog_library.json",
          "{\"games\":[{\"app_name\":\"1207658924\",\"title\":\"The Witcher 3\",\"art_square\":\"https://images.gog.com/w3.jpg\"},"
          "{\"app_name\":\"1207664663\",\"title\":\"Stardew Valley\"}]}");
    write(dir + "/gog_store/installed.json",
          "{\"installed\":[{\"appName\":\"1207664663\",\"install_path\":\"/g/Stardew\",\"platform\":\"linux\"}]}");
    write(dir + "/store_cache/nile_library.json", "{\"library\":[{\"app_name\":\"amzn1.x\",\"title\":\"Amazon Game\"}]}");

    const auto dirs = HeroicConfigDirs(home, nullptr);
    CHECK(dirs.size() == 1 && dirs[0] == dir);
    const auto games = ReadHeroic(dir);
    const StoreGame* hades = find(games, "epic", "Sugar");
    CHECK(hades && hades->installed && hades->title == "Hades" && hades->sizeBytes == 15000000000LL);
    CHECK(hades && hades->playUri == "heroic://launch?appName=Sugar&runner=legendary");
    CHECK(hades && hades->coverUrl == "https://cdn1.epicgames.com/hades.jpg" && hades->installUri.empty());
    const StoreGame* fn = find(games, "epic", "Fortnite");
    CHECK(fn && !fn->installed && fn->storeUri == "https://store.epicgames.com/p/fortnite");
    CHECK(!find(games, "epic", "dlc1"));
    const StoreGame* bad = find(games, "epic", "bad");
    CHECK(bad && bad->storeUri.empty());
    const StoreGame* sdv = find(games, "gog", "1207664663");
    CHECK(sdv && sdv->installed && sdv->playUri == "heroic://launch?appName=1207664663&runner=gog");
    const StoreGame* w3 = find(games, "gog", "1207658924");
    CHECK(w3 && !w3->installed);
    const StoreGame* amzn = find(games, "amazon", "amzn1.x");
    CHECK(amzn && amzn->playUri == "heroic://launch?appName=amzn1.x&runner=nile");
    CHECK(UriEscape("a b&c") == "a%20b%26c");
}

static void exec(sqlite3* db, const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) { std::printf("  sqlite: %s\n", err ? err : "?"); ++failures; }
    sqlite3_free(err);
}

static void testLutris(const std::string& tmp) {
    const std::string home = tmp + "/lhome";
    const std::string dir = home + "/.local/share/lutris";
    mkdirs(dir);
    sqlite3* db = nullptr;
    sqlite3_open((dir + "/pga.db").c_str(), &db);
    // Lutris's columns (0.5.x), more than Plunder reads.
    exec(db, "CREATE TABLE games (id INTEGER PRIMARY KEY, name TEXT, slug TEXT, installer_slug TEXT, parent_slug TEXT,"
             " platform TEXT, runner TEXT, executable TEXT, directory TEXT, updated DATETIME, lastplayed INTEGER,"
             " installed INTEGER, installed_at INTEGER, year INTEGER, configpath TEXT, has_custom_banner INTEGER,"
             " has_custom_icon INTEGER, playtime REAL, service TEXT, service_id TEXT, discord_id TEXT)");
    exec(db, "CREATE TABLE service_games (id INTEGER PRIMARY KEY, service TEXT, appid TEXT, name TEXT, slug TEXT,"
             " icon TEXT, logo TEXT, url TEXT, details TEXT, lutris_slug TEXT)");
    exec(db, "INSERT INTO service_games (service, appid, name, slug, url, details, lutris_slug) VALUES"
             " ('ea_app', 'Origin.OFR.50.0002694', 'Mass Effect Legendary Edition', 'mass-effect-le', '', '{}', 'mass-effect-legendary-edition'),"
             " ('ubisoft', '720', 'Assassin''s Creed Origins', 'ac-origins', '', '', ''),"
             " ('itchio', '1234', 'Celeste Classic', 'celeste-classic', '', '{\"url\":\"https://mattmakesgames.itch.io/celesteclassic\"}', ''),"
             " ('steam', '620', 'Portal 2', 'portal-2', '', '', ''),"
             " ('xdg', 'firefox', 'Firefox', 'firefox', '', '', '')");
    exec(db, "INSERT INTO games (id, name, slug, runner, installed, service, service_id) VALUES"
             " (5, 'Mass Effect Legendary Edition', 'mass-effect-legendary-edition', 'wine', 1, 'ea_app', 'Origin.OFR.50.0002694'),"
             " (6, 'Assassin''s Creed Origins', 'ac-origins', 'wine', 0, 'ubisoft', '720'),"
             " (7, 'Some Setup Game', 'some-setup-game', 'wine', 1, '', ''),"
             " (8, 'Super Metroid', 'super-metroid', 'snes9x', 1, '', ''),"
             " (9, 'Portal 2', 'portal-2', 'steam', 1, 'steam', '620')");
    sqlite3_close(db);
    write(dir + "/coverart/mass-effect-legendary-edition.jpg", "jpg");

    const auto dirs = LutrisDataDirs(home, nullptr);
    CHECK(dirs.size() == 1 && dirs[0] == dir);
    const auto games = ReadLutris(dir, {dir + "/coverart"});
    const StoreGame* me = find(games, "ea", "Origin.OFR.50.0002694");
    CHECK(me && me->installed && me->playUri == "lutris:rungameid/5" && me->via == "Lutris");
    CHECK(me && me->coverPath == dir + "/coverart/mass-effect-legendary-edition.jpg");
    const StoreGame* ac = find(games, "ubisoft", "720");
    CHECK(ac && !ac->installed && ac->title == "Assassin's Creed Origins");
    const StoreGame* cc = find(games, "itch", "1234");
    CHECK(cc && !cc->installed && cc->storeUri == "https://mattmakesgames.itch.io/celesteclassic" && cc->playUri.empty());
    const StoreGame* setup = find(games, "lutris", "7");
    CHECK(setup && setup->installed && setup->playUri == "lutris:rungameid/7");
    CHECK(!find(games, "lutris", "8"));   // an emulated console game: Plunder's own Library has those
    CHECK(!find(games, "", "firefox"));
    const StoreGame* p2 = find(games, "steam", "620");
    CHECK(p2 && p2->installed && p2->playUri == "lutris:rungameid/9");
    CHECK(LutrisStoreOf("egs") == "epic" && LutrisStoreOf("xdg").empty());
}

// A store's library synced into Lutris (Epic, GOG, Ubisoft): covers from Lutris's own cache of
// each service's art, else the art the store's details name; GOG's page from its relative url.
static void testLutrisServiceArt(const std::string& tmp) {
    const std::string home = tmp + "/lshome";
    const std::string dir = home + "/.local/share/lutris";
    const std::string cache = home + "/.cache/lutris";
    mkdirs(dir);
    sqlite3* db = nullptr;
    sqlite3_open((dir + "/pga.db").c_str(), &db);
    exec(db, "CREATE TABLE games (id INTEGER PRIMARY KEY, name TEXT, slug TEXT, runner TEXT, installed INTEGER,"
             " service TEXT, service_id TEXT)");
    exec(db, "CREATE TABLE service_games (id INTEGER PRIMARY KEY, service TEXT, appid TEXT, name TEXT, slug TEXT,"
             " icon TEXT, logo TEXT, url TEXT, details TEXT, lutris_slug TEXT)");
    exec(db, "INSERT INTO service_games (service, appid, name, slug, url, details, lutris_slug) VALUES"
             " ('egs', 'Kinglet', 'Civilization VI', 'sid-meiers-civilization-vi', '', '{\"keyImages\":[{\"type\":\"DieselGameBox\",\"url\":\"https://cdn1.epicgames.com/wide.jpg\"},{\"type\":\"DieselGameBoxTall\",\"url\":\"https://cdn1.epicgames.com/tall.jpg\"}]}', ''),"
             " ('egs', 'Hoki', 'Darksiders II', 'darksiders-ii', '', '{\"keyImages\":[{\"type\":\"DieselGameBox\",\"url\":\"https://cdn1.epicgames.com/ds2-wide.jpg\"}]}', ''),"
             " ('gog', '1136126792', 'Absolute Drift', 'absolute_drift', '', '{\"image\":\"//images-3.gog-statics.com/abc\",\"url\":\"/en/game/absolute_drift\"}', ''),"
             " ('ubisoft', 'ac-unity-space', 'Assassin''s Creed Unity', 'assassins-creed-unity', '', '{\"thumbImage\":\"b72d.jpg\"}', ''),"
             " ('ubisoft', 'fc4-space', 'Far Cry 4 Arena Master', 'far-cry-4-arena-master', '', '{}', '')");
    sqlite3_close(db);
    write(cache + "/egs/game_box_tall/sid-meiers-civilization-vi.jpg", "jpg");
    write(cache + "/ubisoft/covers/far-cry-4-arena-master.jpg", "jpg");

    const auto games = ReadAll(home, nullptr, nullptr);
    const StoreGame* civ = find(games, "epic", "Kinglet");
    CHECK(civ && civ->coverPath == cache + "/egs/game_box_tall/sid-meiers-civilization-vi.jpg");
    const StoreGame* ds2 = find(games, "epic", "Hoki");
    CHECK(ds2 && ds2->coverPath.empty() && ds2->coverUrl == "https://cdn1.epicgames.com/ds2-wide.jpg");
    const StoreGame* drift = find(games, "gog", "1136126792");
    CHECK(drift && drift->coverUrl == "https://images-3.gog-statics.com/abc_392.jpg");
    CHECK(drift && drift->storeUri == "https://www.gog.com/en/game/absolute_drift");
    const StoreGame* acu = find(games, "ubisoft", "ac-unity-space");
    CHECK(acu && acu->coverUrl == "https://ubistatic3-a.akamaihd.net/orbit/uplay_launcher_3_0/assets/b72d.jpg");
    const StoreGame* fc4 = find(games, "ubisoft", "fc4-space");
    CHECK(fc4 && fc4->coverPath == cache + "/ubisoft/covers/far-cry-4-arena-master.jpg");

    // The tall box art wins over the wide one when Lutris hasn't cached either.
    sqlite3_open((dir + "/pga.db").c_str(), &db);
    exec(db, "DELETE FROM service_games WHERE appid != 'Kinglet'");
    sqlite3_close(db);
    std::remove((cache + "/egs/game_box_tall/sid-meiers-civilization-vi.jpg").c_str());
    const auto again = ReadAll(home, nullptr, nullptr);
    const StoreGame* civ2 = find(again, "epic", "Kinglet");
    CHECK(civ2 && civ2->coverPath.empty() && civ2->coverUrl == "https://cdn1.epicgames.com/tall.jpg");
}

static void testMerge() {
    StoreGame steamP2;
    steamP2.store = "steam"; steamP2.id = "620"; steamP2.title = "Portal 2"; steamP2.via = "Steam";
    steamP2.playUri = "steam://rungameid/620"; steamP2.installUri = "steam://install/620"; steamP2.coverPath = "/c.jpg";
    StoreGame lutrisP2 = steamP2;
    lutrisP2.via = "Lutris"; lutrisP2.installed = true; lutrisP2.playUri = "lutris:rungameid/9"; lutrisP2.installUri = ""; lutrisP2.coverPath = "";
    StoreGame ea;
    ea.store = "ea"; ea.id = "x"; ea.title = "alpha";
    StoreGame epicB;
    epicB.store = "epic"; epicB.id = "b"; epicB.title = "Bravo";
    StoreGame epicA = epicB;
    epicA.id = "a"; epicA.title = "alpha";
    const auto merged = Merge({{steamP2, epicB}, {lutrisP2, ea, epicA}});
    CHECK(merged.size() == 4);
    CHECK(merged.size() == 4 && merged[0].store == "steam" && merged[1].id == "a" && merged[2].id == "b" && merged[3].store == "ea");
    CHECK(merged[0].installed && merged[0].playUri == "lutris:rungameid/9" && merged[0].via == "Lutris");
    CHECK(merged[0].installUri == "steam://install/620" && merged[0].coverPath == "/c.jpg");
    CHECK(StoreName("itch") == "itch.io" && StoreName("epic") == "Epic Games");
}

static void testUris() {
    CHECK(LaunchableUri("steam://rungameid/620"));
    CHECK(LaunchableUri("heroic://launch?appName=Sugar&runner=legendary"));
    CHECK(LaunchableUri("lutris:rungameid/5"));
    // The launcher a link needs, and what Plunder says when nothing on the computer opens it.
    CHECK(LauncherScheme("lutris:rungameid/5") == "lutris" && LauncherScheme("steam://install/620") == "steam");
    CHECK(LauncherScheme("heroic://launch?appName=x&runner=gog") == "heroic" && LauncherScheme("https://store.steampowered.com/").empty());
    CHECK(MissingLauncherError("lutris:rungameid/5") == "Lutris isn't installed, so it can't start this game.");
    CHECK(MissingLauncherError("steam://install/620") == "Steam isn't installed, so it can't start this game.");
    CHECK(MissingLauncherError("heroic://launch?appName=x") == "Heroic isn't installed, so it can't start this game.");
    CHECK(LaunchableUri("https://store.epicgames.com/p/fortnite"));
    CHECK(!LaunchableUri("file:///etc/passwd"));
    CHECK(!LaunchableUri("javascript:alert(1)"));
    CHECK(!LaunchableUri("steam://"));
    CHECK(!LaunchableUri("steam://x\nrm"));
    CHECK(!LaunchableUri(""));
}

// Library tabs: All, PC (store games and downloaded PC games), then each console.
static void testTabs() {
    std::vector<LibraryTabGroup> groups = {{"Game Boy Advance", "GBA", false}, {"PC (Windows)", "PC", false},
                                           {"PlayStation", "PS", false}, {"Steam", "", true}, {"Other", "", false}};
    const auto tabs = LibraryTabs(groups);
    CHECK(tabs.size() == 5);
    CHECK(tabs.size() == 5 && tabs[0] == "All" && tabs[1] == "PC" && tabs[2] == "Game Boy Advance" && tabs[3] == "PlayStation" && tabs[4] == "Other");
    CHECK(LibraryGroupInTab(groups[0], "All") && LibraryGroupInTab(groups[3], "All"));
    CHECK(LibraryGroupInTab(groups[1], "PC") && LibraryGroupInTab(groups[3], "PC") && !LibraryGroupInTab(groups[0], "PC"));
    CHECK(LibraryGroupInTab(groups[2], "PlayStation") && !LibraryGroupInTab(groups[3], "PlayStation"));
    // Nothing for PC: no PC tab.
    const auto few = LibraryTabs({{"Game Boy Advance", "GBA", false}});
    CHECK(few.size() == 2 && few[1] == "Game Boy Advance");
    CHECK(LibraryTabs({}).size() == 1);
}

// The Windows launchers' files (WindowsStores.cpp), laid out as on a Windows PC.
static void testWindows(const std::string& tmp) {
    const std::string pd = tmp + "/ProgramData", ad = tmp + "/AppData/Roaming", pf = tmp + "/ProgramFiles86";
    // Epic: a game, a DLC (MainGameAppName is another app), an unfinished install, Unreal Engine.
    const std::string man = pd + "/Epic/EpicGamesLauncher/Data/Manifests";
    write(man + "/A1.item", "{\"FormatVersion\":0,\"bIsIncompleteInstall\":false,\"DisplayName\":\"Hades\",\"AppName\":\"Min\","
                            "\"InstallLocation\":\"C:\\\\Games\\\\Hades\",\"LaunchExecutable\":\"x64\\\\Hades.exe\",\"InstallSize\":15000000000,"
                            "\"MainGameAppName\":\"Min\",\"AppCategories\":[\"public\",\"games\",\"applications\"]}");
    write(man + "/A2.item", "{\"DisplayName\":\"Hades Soundtrack\",\"AppName\":\"MinOST\",\"MainGameAppName\":\"Min\",\"AppCategories\":[\"addons\"]}");
    write(man + "/A3.item", "{\"DisplayName\":\"Half Done\",\"AppName\":\"Half\",\"bIsIncompleteInstall\":true}");
    write(man + "/A4.item", "{\"DisplayName\":\"Unreal Engine\",\"AppName\":\"UE_5.4\"}");
    write(man + "/notes.txt", "x");
    const auto epic = ReadEpicManifests(man);
    CHECK(epic.size() == 1);
    const StoreGame* hades = find(epic, "epic", "Min");
    CHECK(hades && hades->installed && hades->title == "Hades" && hades->sizeBytes == 15000000000LL);
    CHECK(hades && hades->playUri == "com.epicgames.launcher://apps/Min?action=launch&silent=true");
    CHECK(hades && hades->coverUrl.empty());   // no catalog cache: no cover

    // Epic covers: the launcher's catalog cache (base64 JSON, split over lines here), by CatalogItemId.
    // cat1 has a tall and a wide box (tall wins), cat2 only a wide one, cat3 no web address.
    const std::string catcache =
        "W3siaWQiOiJjYXQxIiwidGl0bGUiOiJIYWRlcyIsImtleUltYWdlcyI6W3sidHlwZSI6IkRpZXNlbEdhbWVCb3giLCJ1cmwiOiJodHRwczov\n"
        "L2NkbjEuZXBpY2dhbWVzLmNvbS9oYWRlcy13aWRlLmpwZyJ9LHsidHlwZSI6IkRpZXNlbEdhbWVCb3hUYWxsIiwidXJsIjoiaHR0cHM6Ly9j\n"
        "ZG4xLmVwaWNnYW1lcy5jb20vaGFkZXMtdGFsbC5qcGcifV19LHsiaWQiOiJjYXQyIiwia2V5SW1hZ2VzIjpbeyJ0eXBlIjoiRGllc2VsR2Ft\n"
        "ZUJveCIsInVybCI6Imh0dHBzOi8vY2RuMS5lcGljZ2FtZXMuY29tL29ubHktd2lkZS5qcGcifSx7InR5cGUiOiJUaHVtYm5haWwiLCJ1cmwi\n"
        "OiJodHRwczovL2NkbjEuZXBpY2dhbWVzLmNvbS90aHVtYi5qcGcifV19LHsiaWQiOiJjYXQzIiwia2V5SW1hZ2VzIjpbeyJ0eXBlIjoiRGll\n"
        "c2VsR2FtZUJveFRhbGwiLCJ1cmwiOiJmaWxlOi8vL2V0Yy9wYXNzd2QifV19XQ==\n";
    const auto covers = EpicCatalogCovers(catcache);
    CHECK(covers.size() == 2);
    CHECK(covers.count("cat1") && covers.at("cat1") == "https://cdn1.epicgames.com/hades-tall.jpg?h=480&quality=medium&resize=1&w=360");
    CHECK(covers.count("cat2") && covers.at("cat2") == "https://cdn1.epicgames.com/only-wide.jpg?h=480&quality=medium&resize=1&w=360");
    CHECK(!covers.count("cat3"));
    CHECK(EpicCatalogCovers("").empty() && EpicCatalogCovers("not base64 at all!").empty() && EpicCatalogCovers("e30=").empty());
    const std::string catDir = pd + "/Epic/EpicGamesLauncher/Data/Catalog";
    write(catDir + "/catcache.bin", catcache);
    write(man + "/A1.item", "{\"DisplayName\":\"Hades\",\"AppName\":\"Min\",\"CatalogItemId\":\"cat1\",\"CatalogNamespace\":\"min\","
                            "\"AppCategories\":[\"games\"]}");
    write(man + "/A5.item", "{\"DisplayName\":\"Wide Only\",\"AppName\":\"Wide\",\"CatalogItemId\":\"cat2\",\"AppCategories\":[\"games\"]}");
    write(man + "/A6.item", "{\"DisplayName\":\"Unknown\",\"AppName\":\"Unk\",\"CatalogItemId\":\"nope\",\"AppCategories\":[\"games\"]}");
    const auto withCovers = ReadEpicManifests(man, catDir + "/catcache.bin");
    const StoreGame* hadesC = find(withCovers, "epic", "Min");
    CHECK(hadesC && hadesC->coverUrl == "https://cdn1.epicgames.com/hades-tall.jpg?h=480&quality=medium&resize=1&w=360");
    const StoreGame* wide = find(withCovers, "epic", "Wide");
    CHECK(wide && wide->coverUrl == "https://cdn1.epicgames.com/only-wide.jpg?h=480&quality=medium&resize=1&w=360");
    const StoreGame* unk = find(withCovers, "epic", "Unk");
    CHECK(unk && unk->coverUrl.empty());
    for (const char* f : {"/A5.item", "/A6.item"}) std::remove((man + f).c_str());

    // GOG: Galaxy's database (one owned, one installed) and a registry-only install.
    const std::string gdb = pd + "/GOG.com/Galaxy/storage/galaxy-2.0.db";
    mkdirs(gdb.substr(0, gdb.find_last_of('/')));
    sqlite3* db = nullptr;
    sqlite3_open(gdb.c_str(), &db);
    exec(db, "CREATE TABLE LibraryReleases (id INTEGER PRIMARY KEY, releaseKey TEXT, userId INTEGER, acquisitionDate TEXT)");
    exec(db, "CREATE TABLE LimitedDetails (id INTEGER PRIMARY KEY, productId INTEGER, languageId INTEGER, title TEXT, links TEXT, images TEXT)");
    exec(db, "CREATE TABLE InstalledBaseProducts (productId INTEGER, installationPath TEXT, installationDate TEXT)");
    exec(db, "INSERT INTO LibraryReleases (releaseKey) VALUES ('gog_1207658924'), ('gog_1495134320'), ('steam_620')");
    exec(db, "INSERT INTO LimitedDetails (productId, title) VALUES (1207658924, 'Unreal Gold'), (1495134320, 'The Witcher 3')");
    exec(db, "INSERT INTO InstalledBaseProducts VALUES (1495134320, 'C:\\GOG Games\\The Witcher 3', '')");
    sqlite3_close(db);
    GogInstall reg;
    reg.id = "1440426004"; reg.title = "Disco Elysium"; reg.path = "D:\\GOG\\Disco"; reg.exe = "D:\\GOG\\Disco\\disco.exe";
    const auto gog = ReadGog(gdb, {reg}, "C:\\Program Files (x86)\\GOG Galaxy\\GalaxyClient.exe");
    CHECK(gog.size() == 3);
    const StoreGame* w3 = find(gog, "gog", "1495134320");
    std::string exe, args, dir;
    CHECK(w3 && w3->installed && w3->title == "The Witcher 3" && ParseRunUri(w3->playUri, exe, args, dir));
    CHECK(exe == "C:\\Program Files (x86)\\GOG Galaxy\\GalaxyClient.exe");
    CHECK(args == "/command=runGame /gameId=1495134320 /path=\"C:\\GOG Games\\The Witcher 3\"" && dir.empty());
    const StoreGame* ug = find(gog, "gog", "1207658924");
    CHECK(ug && !ug->installed && ParseRunUri(ug->installUri, exe, args, dir) && args == "/command=installGame /gameId=1207658924");
    CHECK(!find(gog, "gog", "steam_620") && !find(gog, "gog", "620"));
    // Without Galaxy a registry install starts from its own exe.
    const auto gogNoGalaxy = ReadGog("", {reg}, "");
    CHECK(gogNoGalaxy.size() == 1 && ParseRunUri(gogNoGalaxy[0].playUri, exe, args, dir) && exe == reg.exe && dir == reg.path);

    // itch app: an owned game, an installed one, an owned tool (left out).
    const std::string idb = ad + "/itch/db/butler.db";
    mkdirs(idb.substr(0, idb.find_last_of('/')));
    sqlite3_open(idb.c_str(), &db);
    exec(db, "CREATE TABLE games (id INTEGER PRIMARY KEY, url TEXT, user_id INTEGER, title TEXT, short_text TEXT, type TEXT,"
             " classification TEXT, cover_url TEXT, still_cover_url TEXT)");
    exec(db, "CREATE TABLE download_keys (id INTEGER PRIMARY KEY, game_id INTEGER, created_at DATETIME, owner_id INTEGER)");
    exec(db, "CREATE TABLE caves (id TEXT PRIMARY KEY, game_id INTEGER, upload_id INTEGER, installed_size INTEGER,"
             " install_location_id TEXT, install_folder_name TEXT)");
    exec(db, "INSERT INTO games (id, url, title, classification, cover_url) VALUES"
             " (10, 'https://a.itch.io/owned', 'Owned Game', 'game', 'https://img.itch.zone/a.png'),"
             " (11, 'https://b.itch.io/inst', 'Installed Game', 'game', ''),"
             " (12, 'https://c.itch.io/tool', 'A Tool', 'tool', '')");
    exec(db, "INSERT INTO download_keys (id, game_id, owner_id) VALUES (1, 10, 5), (2, 12, 5)");
    exec(db, "INSERT INTO caves VALUES ('c1', 11, 3, 123456, 'loc', 'inst')");
    sqlite3_close(db);
    const auto itch = ReadItchApp(idb);
    CHECK(itch.size() == 2 && !find(itch, "itch", "12"));
    const StoreGame* og = find(itch, "itch", "10");
    CHECK(og && !og->installed && og->installUri == "itch://install?game_id=10" && og->storeUri == "https://a.itch.io/owned");
    CHECK(og && og->coverUrl == "https://img.itch.zone/a.png");
    const StoreGame* ig = find(itch, "itch", "11");
    CHECK(ig && ig->installed && ig->sizeBytes == 123456 && ig->playUri == "itch://install?game_id=11&launch");

    // Ubisoft and EA from what the registry gives.
    const auto ubi = UbisoftGames({{"720", "Assassin's Creed Origins", "C:\\Ubisoft\\ACO"}, {"46", "", "D:\\Games\\Far Cry 3\\"},
                                   {"bad id", "x", "C:\\x"}});
    CHECK(ubi.size() == 2 && find(ubi, "ubisoft", "720") && find(ubi, "ubisoft", "720")->playUri == "uplay://launch/720/0");
    CHECK(find(ubi, "ubisoft", "46") && find(ubi, "ubisoft", "46")->title == "Far Cry 3");
    const std::string xml = "<?xml version=\"1.0\"?><DiPManifest><contentIDs>\n  <contentID>Origin.OFR.50.0002694</contentID>\n"
                            "  <contentID>Origin.OFR.50.0002695</contentID></contentIDs></DiPManifest>";
    CHECK(EaOfferId(xml) == "Origin.OFR.50.0002694" && EaOfferId("<x/>").empty());
    const auto ea = EaGames({{"Mass Effect Legendary Edition", "C:\\EA\\MELE", xml}, {"No Manifest", "C:\\EA\\x", ""}});
    CHECK(ea.size() == 1 && ea[0].playUri == "origin2://game/launch?offerIds=Origin.OFR.50.0002694&autoDownload=1");

    // run: URIs keep spaces, quotes and backslashes; control characters are refused.
    const std::string ru = RunUri("C:\\A B\\g.exe", "/x \"y\"", "C:\\A B");
    CHECK(ParseRunUri(ru, exe, args, dir) && exe == "C:\\A B\\g.exe" && args == "/x \"y\"" && dir == "C:\\A B");
    CHECK(!ParseRunUri("run:%0Aevil", exe, args, dir) && !ParseRunUri("steam://x", exe, args, dir));

    // All of them: Steam from the registry's path (and Program Files, once), Heroic's Windows build.
    write(pf + "/Steam/steamapps/appmanifest_620.acf", "\"AppState\" { \"appid\" \"620\" \"name\" \"Portal 2\" \"StateFlags\" \"4\" \"SizeOnDisk\" \"100\" }");
    write(ad + "/heroic/store_cache/legendary_library.json", "{\"library\":[{\"app_name\":\"Min\",\"title\":\"Hades\",\"is_game\":true}]}");
    WindowsDirs wd;
    wd.programData = pd; wd.appData = ad; wd.programFilesX86 = pf;
    WindowsRegistry wr;
    wr.steamPath = pf + "/Steam/";   // the same folder, spelled with a slash at the end
    wr.galaxyExe = "C:\\GalaxyClient.exe";
    wr.ubisoft = {{"720", "Assassin's Creed Origins", "C:\\Ubisoft\\ACO"}};
    const auto sources = ReadWindowsSources(wd, wr);
    const auto all = Merge(sources);
    CHECK(find(all, "steam", "620") && find(all, "steam", "620")->installed);
    int steamCopies = 0;
    for (const auto& src : sources) for (const auto& g : src) if (g.store == "steam" && g.id == "620") ++steamCopies;
    CHECK(steamCopies == 1);
    const StoreGame* mh = find(all, "epic", "Min");
    CHECK(mh && mh->installed && mh->playUri.rfind("com.epicgames.launcher://", 0) == 0);
    CHECK(mh && mh->coverUrl == "https://cdn1.epicgames.com/hades-tall.jpg?h=480&quality=medium&resize=1&w=360");   // ProgramData's catalog cache
    CHECK(find(all, "gog", "1495134320") && find(all, "itch", "11") && find(all, "ubisoft", "720"));
    CHECK(ReadWindowsRegistry().steamPath.empty());   // not Windows: no registry

    // The new Epic Games Launcher (com.epicgames.eglv2): installs, the account's library, the catalog.
    const std::string lad = tmp + "/AppData/Local", eg = lad + "/com.epicgames.eglv2";
    write(eg + "/installations.jsonl",
          "{\"version\":1,\"writtenAt\":\"2026-12-23T20:16:02Z\",\"entries\":3}\n"
          "{\"installationId\":\"AA\",\"complete\":false,\"dir\":\"C:\\\\Program Files\\\\Epic Games\\\\Fortnite\",\"platform\":\"Windows\","
          "\"namespace\":\"fn\",\"itemId\":\"cosm\",\"artifactId\":\"94bc5ec1\",\"version\":\"1\",\"parentInstallationId\":\"BB\"}\n"
          "{\"installationId\":\"BB\",\"complete\":false,\"dir\":\"C:\\\\Program Files\\\\Epic Games\\\\Fortnite\",\"platform\":\"Windows\","
          "\"namespace\":\"fn\",\"itemId\":\"4fe75bbc\",\"artifactId\":\"Fortnite\",\"version\":\"++Fortnite+Release-43.11\",\"pendingVersion\":\"44.10\"}\n"
          "{\"installationId\":\"CC\",\"complete\":false,\"dir\":\"D:\\\\Games\\\\New\",\"platform\":\"Windows\",\"namespace\":\"nw\",\"itemId\":\"new1\","
          "\"artifactId\":\"NewGame\",\"version\":\"\"}\n"
          "not json\n");
    write(eg + "/cache/prod/catalog-cache.json",
          "{\"items\":{\"4fe75bbc\":{\"item\":{\"id\":\"4fe75bbc\",\"title\":\"Fortnite\",\"categories\":[{\"path\":\"games\"}],\"mainGameItem\":null,"
          "\"keyImages\":[{\"type\":\"DieselGameBox\",\"url\":\"https://cdn1/fn-wide.jpg\"},{\"type\":\"DieselGameBoxTall\",\"url\":\"https://cdn1/fn-tall.jpg\"}]}},"
          "\"cosm\":{\"item\":{\"title\":\"Fortnite Cosmetics\",\"categories\":[{\"path\":\"addons\"}]}},"
          "\"dlc1\":{\"item\":{\"title\":\"Hades OST\",\"categories\":[{\"path\":\"games\"}],\"mainGameItem\":{\"id\":\"min1\"}}},"
          "\"min1\":{\"item\":{\"title\":\"Hades\",\"categories\":[{\"path\":\"games\"},{\"path\":\"applications\"}],"
          "\"keyImages\":[{\"type\":\"OfferImageWide\",\"url\":\"https://cdn1/hades-wide.jpg\"}]}}},\"schemaVersion\":1}");
    write(eg + "/cache/prod/whole-build-size-cache.json",
          "{\"schemaVersion\":1,\"entries\":{\"fn:4fe75bbc:Fortnite\":{\"installSize\":104857600000.0},\"min:min1:Min\":{\"installSize\":15.0}}}");
    write(eg + "/cache/prod/account/acct1/library-cache.json",
          "{\"items\":[{\"appId\":{\"namespaceId\":\"min\",\"itemId\":\"min1\",\"appName\":\"Min\"},\"recordType\":\"APPLICATION\",\"title\":\"Hades\",\"owned\":true},"
          "{\"appId\":{\"namespaceId\":\"fn\",\"itemId\":\"4fe75bbc\",\"appName\":\"Fortnite\"},\"recordType\":\"APPLICATION\",\"title\":\"Fortnite\",\"owned\":true},"
          "{\"appId\":{\"namespaceId\":\"min\",\"itemId\":\"dlc1\",\"appName\":\"MinOST\"},\"recordType\":\"APPLICATION\",\"title\":\"Hades OST\",\"owned\":true},"
          "{\"appId\":{\"namespaceId\":\"ut\",\"itemId\":\"ut1\",\"appName\":\"UnrealTournamentEditor\"},\"recordType\":\"APPLICATION\",\"title\":\"UT Editor\",\"owned\":true},"
          "{\"appId\":{\"namespaceId\":\"q\",\"itemId\":\"q1\",\"appName\":\"Quiet\"},\"recordType\":\"APPLICATION\",\"title\":\"Uncatalogued Game\",\"owned\":true},"
          "{\"appId\":{\"namespaceId\":\"x\",\"itemId\":\"x1\",\"appName\":\"Gone\"},\"recordType\":\"APPLICATION\",\"title\":\"Refunded\",\"owned\":false}]}");
    const auto v2 = ReadEpicV2(eg);
    CHECK(v2.size() == 3);   // Fortnite (installed), Hades and the uncatalogued game (owned); no add-ons, DLC, editors
    const StoreGame* fn = find(v2, "epic", "Fortnite");
    CHECK(fn && fn->installed && fn->title == "Fortnite" && fn->sizeBytes == 104857600000LL && fn->coverUrl == "https://cdn1/fn-tall.jpg");
    CHECK(fn && fn->playUri == "com.epicgames.launcher://apps/fn%3A4fe75bbc%3AFortnite?action=launch&silent=true");
    const StoreGame* hv2 = find(v2, "epic", "Min");
    CHECK(hv2 && !hv2->installed && hv2->owned && hv2->sizeBytes == -1 && hv2->coverUrl == "https://cdn1/hades-wide.jpg");
    CHECK(hv2 && hv2->installUri == "com.epicgames.launcher://apps/min%3Amin1%3AMin?action=install&silent=true");
    CHECK(find(v2, "epic", "Quiet") && !find(v2, "epic", "NewGame") && !find(v2, "epic", "MinOST"));
    CHECK(ReadEpicV2(tmp + "/nowhere").empty());
    CHECK(EpicListCover("https://cdn1.epicgames.com/a/b.jpg") == "https://cdn1.epicgames.com/a/b.jpg?h=480&quality=medium&resize=1&w=360");
    CHECK(EpicListCover("https://cdn1.epicgames.com/a.jpg?w=1") == "https://cdn1.epicgames.com/a.jpg?w=1" && EpicListCover("https://cdn2/x.jpg") == "https://cdn2/x.jpg");
    wd.localAppData = lad;
    const auto withV2 = Merge(ReadWindowsSources(wd, wr));
    CHECK(find(withV2, "epic", "Fortnite") && find(withV2, "epic", "Fortnite")->installed);
    CHECK(find(withV2, "epic", "Min") && find(withV2, "epic", "Min")->installed);   // the old launcher's install still counts
}

// Whole-store search: the stores' answers (shaped as they send them), matching the library.
static void testCatalog() {
    const auto steam = ParseSteamSearch(
        "{\"total\":2,\"items\":[{\"type\":\"app\",\"name\":\"Hades\",\"id\":1145360,\"price\":{\"currency\":\"USD\",\"initial\":2499,\"final\":2499},"
        "\"tiny_image\":\"https://x/capsule.jpg\"},{\"type\":\"app\",\"name\":\"Hades II\",\"id\":1145350},{\"type\":\"sub\",\"name\":\"Bundle\",\"id\":5}]}");
    CHECK(steam.size() == 2 && steam[0].id == "1145360" && steam[0].title == "Hades" && !steam[0].owned);
    CHECK(steam[0].price == "$24.99" && steam[0].storeUri == "https://store.steampowered.com/app/1145360/");
    CHECK(steam[0].coverUrl.find("/1145360/library_600x900.jpg") != std::string::npos && steam[1].price.empty());

    const auto gog = ParseGogCatalog(
        "{\"pages\":1,\"productCount\":2,\"products\":[{\"id\":\"1207658924\",\"slug\":\"unreal_gold\",\"title\":\"Unreal Gold\","
        "\"coverVertical\":\"https://images.gog-statics.com/a.jpg\",\"price\":{\"final\":\"$9.99\",\"base\":\"$9.99\"},"
        "\"productType\":\"game\",\"storeLink\":\"https://www.gog.com/en/game/unreal_gold\"},"
        "{\"id\":\"2\",\"title\":\"A DLC\",\"productType\":\"dlc\",\"storeLink\":\"https://www.gog.com/en/game/x\"}]}");
    CHECK(gog.size() == 1 && gog[0].title == "Unreal Gold" && gog[0].price == "$9.99");
    CHECK(gog[0].storeUri == "https://www.gog.com/en/game/unreal_gold" && gog[0].coverUrl == "https://images.gog-statics.com/a.jpg");
    // GOG's catalog answers loosely ("hades" brings Hand of Fate 2): only titles with every word stay.
    const std::string gogLoose =
        "{\"products\":[{\"id\":\"1\",\"title\":\"Hand of Fate 2\",\"productType\":\"game\",\"storeLink\":\"https://www.gog.com/en/game/hof2\"},"
        "{\"id\":\"2\",\"title\":\"The Witcher 3: Wild Hunt\",\"productType\":\"game\",\"storeLink\":\"https://www.gog.com/en/game/w3\"}]}";
    CHECK(GogSearchResults(gogLoose, "hades").empty());
    const auto w3 = GogSearchResults(gogLoose, "witcher 3");
    CHECK(w3.size() == 1 && w3[0].id == "2");

    const auto epic = ParseEpicSearch(
        "{\"data\":{\"Catalog\":{\"searchStore\":{\"elements\":[{\"title\":\"Hades\",\"id\":\"a7b1c2\",\"namespace\":\"min\","
        "\"productSlug\":\"hades/home\",\"keyImages\":[{\"type\":\"Thumbnail\",\"url\":\"https://cdn/t.jpg\"},"
        "{\"type\":\"OfferImageTall\",\"url\":\"https://cdn/tall.jpg\"}],\"catalogNs\":{\"mappings\":[{\"pageSlug\":\"hades\",\"pageType\":\"productHome\"}]},"
        "\"price\":{\"totalPrice\":{\"fmtPrice\":{\"discountPrice\":\"$24.99\"}}}}]}}}}");
    CHECK(epic.size() == 1 && epic[0].storeUri == "https://store.epicgames.com/p/hades" && epic[0].coverUrl == "https://cdn/tall.jpg");
    CHECK(epic[0].price == "$24.99");
    CHECK(EpicSearchBody("a \"b\"", 5).find("\"keywords\":\"a \\\"b\\\"\"") != std::string::npos);

    const auto itch = ParseItchSearch(
        "<div class=\"game_grid_widget\"><div data-game_id=\"1234\" class=\"game_cell has_cover\"><a class=\"thumb_link game_link\" "
        "href=\"https://maddy.itch.io/celeste-classic\"><div class=\"game_thumb\"><img data-lazy_src=\"https://img.itch.zone/c.png\"/></div></a>"
        "<div class=\"game_cell_data\"><div class=\"game_title\"><a class=\"title game_link\" href=\"https://maddy.itch.io/celeste-classic\">"
        "Celeste Classic</a></div></div></div>"
        "<div data-game_id=\"99\" class=\"game_cell\"><a class=\"title game_link\" href=\"https://evil.example/x\">Elsewhere</a>"
        "<div class=\"price_value\">$4.99</div></div></div>");
    CHECK(itch.size() == 2 && itch[0].id == "1234" && itch[0].title == "Celeste Classic");
    CHECK(itch[0].storeUri == "https://maddy.itch.io/celeste-classic" && itch[0].coverUrl == "https://img.itch.zone/c.png");
    CHECK(itch[1].storeUri.empty() && itch[1].price == "$4.99");   // a link off itch.io isn't kept

    CHECK(TitleKey("Assassin\xE2\x80\x99s Creed\xC2\xAE Origins") == TitleKey("assassins creed origins"));
    CHECK(TitleKey("DOOM \xE2\x80\x93 Eternal!") == "doom eternal");

    // The library: Hades owned and installed on Steam (with another cover), Portal 2 owned.
    StoreGame hades;
    hades.store = "steam"; hades.id = "1145360"; hades.title = "Hades"; hades.installed = true;
    hades.playUri = "steam://rungameid/1145360"; hades.coverPath = "/covers/hades.jpg";
    StoreGame portal = hades;
    portal.id = "620"; portal.title = "Portal 2"; portal.installed = false; portal.installUri = "steam://install/620";
    portal.coverPath = "";
    const std::vector<StoreGame> lib = {hades, portal};
    CHECK(LibraryMatches(lib, "steam", "hades").size() == 1 && LibraryMatches(lib, "steam", "").size() == 2);
    CHECK(LibraryMatches(lib, "gog", "").empty() && LibraryMatches(lib, "", "portal 2").size() == 1);
    const auto merged = WithLibrary(steam, LibraryMatches(lib, "steam", "hades"));
    CHECK(merged.size() == 2 && merged[0].id == "1145360" && merged[0].owned && merged[0].installed);
    CHECK(merged[0].playUri == "steam://rungameid/1145360" && merged[0].coverPath == "/covers/hades.jpg");
    CHECK(merged[0].storeUri == "https://store.steampowered.com/app/1145360/" && merged[0].price == "$24.99");
    CHECK(!merged[1].owned && merged[1].playUri.empty());
    // By title when the ids differ (Epic's offer id vs the launcher's app name).
    StoreGame epicLib;
    epicLib.store = "epic"; epicLib.id = "Min"; epicLib.title = "Hades"; epicLib.installed = true; epicLib.playUri = "heroic://launch?appName=Min";
    const auto em = WithLibrary(epic, {epicLib});
    CHECK(em.size() == 1 && em[0].owned && em[0].playUri == "heroic://launch?appName=Min" && em[0].storeUri == "https://store.epicgames.com/p/hades");

    std::string st, id;
    CHECK(StoreLink(hades) == "store:steam:1145360" && ParseStoreLink("store:steam:1145360", st, id) && st == "steam" && id == "1145360");
    CHECK(!ParseStoreLink("https://x", st, id));
    Remember(steam);
    StoreGame found;
    CHECK(Find("store:steam:1145350", found) && found.title == "Hades II" && !found.owned);
    CHECK(!Find("store:steam:42", found));

    const auto sd = ParseSteamDetails(
        "{\"1145360\":{\"success\":true,\"data\":{\"type\":\"game\",\"name\":\"Hades\",\"short_description\":\"Defy the god of the dead &amp; <b>escape</b>.\","
        "\"header_image\":\"https://x/header.jpg\",\"developers\":[\"Supergiant Games\"],\"publishers\":[\"Supergiant Games\"],"
        "\"genres\":[{\"id\":\"1\",\"description\":\"Action\"},{\"id\":\"25\",\"description\":\"Adventure\"}],"
        "\"release_date\":{\"coming_soon\":false,\"date\":\"17 Sep, 2020\"},\"price_overview\":{\"final_formatted\":\"$24.99\"}}}}", "1145360");
    CHECK(sd.about == "Defy the god of the dead & escape." && sd.developer == "Supergiant Games" && sd.genre == "Action, Adventure");
    CHECK(sd.releaseDate == "17 Sep, 2020" && sd.price == "$24.99" && sd.image == "https://x/header.jpg");
    const auto gd = ParseGogDetails("{\"id\":1207658924,\"title\":\"Unreal Gold\",\"release_date\":\"1998-05-22T00:00:00+0300\","
                                    "\"images\":{\"background\":\"//images.gog.com/bg.jpg\"},\"description\":{\"lead\":\"<p>The classic.</p>\",\"full\":\"x\"}}");
    CHECK(gd.about == "The classic." && gd.releaseDate == "1998-05-22" && gd.image == "https://images.gog.com/bg.jpg");
    CHECK(CatalogSearchable("steam") && CatalogSearchable("itch") && !CatalogSearchable("ea") && !CatalogSearchable("ubisoft"));
}

// Epic game pages: the catalog entry (by id, else title), the store page's content, trailers.
static void testEpicPage(const std::string& tmp) {
    const std::string search =
        "{\"data\":{\"Catalog\":{\"searchStore\":{\"elements\":["
        "{\"title\":\"Alan Wake Remastered\",\"id\":\"zz1\",\"description\":\"Not this one\",\"keyImages\":[]},"
        "{\"title\":\"Rocket League\xC2\xAE\",\"id\":\"rl9\",\"description\":\"Soccer **with** cars.\","
        "\"developerDisplayName\":\"Psyonix LLC\",\"publisherDisplayName\":\"Psyonix\",\"releaseDate\":\"2020-09-23T22:00:00.000Z\","
        "\"productSlug\":null,\"urlSlug\":\"rocket-league\",\"catalogNs\":{\"mappings\":[{\"pageSlug\":\"rocket-league\",\"pageType\":\"productHome\"}]},"
        "\"tags\":[{\"name\":\"Racing\",\"groupName\":\"genre\"},{\"name\":\"Windows\",\"groupName\":\"platform\"},{\"name\":\"Sports\",\"groupName\":\"genre\"}],"
        "\"keyImages\":[{\"type\":\"OfferImageWide\",\"url\":\"https://cdn1/wide.jpg\"},{\"type\":\"OfferImageTall\",\"url\":\"https://cdn1/tall.jpg\"},"
        "{\"type\":\"GalleryImage\",\"url\":\"https://cdn2/g1.jpg\"},{\"type\":\"GalleryImage\",\"url\":\"javascript:x\"},"
        "{\"type\":\"heroCarouselVideo\",\"url\":\"com.epicgames.video://d723a113-85b1-4ab2-88f7-e5149860ac56\"}]}]}}}}";
    EpicPage page;
    CHECK(!ParseEpicCatalogEntry(search, "Hollow Knight", "", page));
    CHECK(ParseEpicCatalogEntry(search, "Rocket League", "", page));   // the title, ® and case aside
    CHECK(page.slug == "rocket-league" && page.details.developer == "Psyonix LLC" && page.details.publisher == "Psyonix");
    CHECK(page.media.summary == "Soccer with cars." && page.media.genres == "Racing, Sports" && page.details.releaseDate == "23 Sep, 2020");
    CHECK(page.media.shots.size() == 1 && page.media.shots[0] == "https://cdn2/g1.jpg");
    CHECK(page.media.heroUrls.size() == 1 && page.details.image == "https://cdn1/wide.jpg" && page.media.source == "Epic Games");
    CHECK(page.videoId == "d723a113-85b1-4ab2-88f7-e5149860ac56");
    EpicPage byId;
    CHECK(ParseEpicCatalogEntry(search, "Some Other Name", "zz1", byId) && byId.media.summary == "Not this one");

    // The store page: carousel pictures first, its hero, a wide logo, the long description, an HLS trailer.
    const std::string content =
        "{\"pages\":[{\"type\":\"addon\",\"data\":{\"about\":{\"shortDescription\":\"An add-on\"}}},"
        "{\"type\":\"productHome\",\"_slug\":\"home\",\"data\":{"
        "\"hero\":{\"backgroundImageUrl\":\"https://cdn2/bg-2560x1440.jpg\",\"logoImage\":{\"src\":\"https://cdn2/logo-350x100-ab.png\"}},"
        "\"about\":{\"shortDescription\":\"Short.\",\"description\":\"<!--textBlock-->\\n# Big\\n\\n- one\\n- [two](https://x)\\n\\n\\n\\nEnd &amp; more\","
        "\"developerAttribution\":\"Psyonix\",\"publisherAttribution\":\"Epic\"},"
        "\"carousel\":{\"items\":[{\"image\":{},\"video\":{\"recipes\":\"{\\\"en-US\\\":[{\\\"recipe\\\":\\\"video-webm\\\",\\\"mediaRefId\\\":\\\"aa\\\"},"
        "{\\\"recipe\\\":\\\"video-hls\\\",\\\"outputs\\\":[{\\\"key\\\":\\\"manifest\\\",\\\"url\\\":\\\"https://media/m.m3u8\\\"},"
        "{\\\"key\\\":\\\"thumbnail\\\",\\\"url\\\":\\\"https://media/t.jpg\\\"}],\\\"mediaRefId\\\":\\\"bb\\\"}]}\"}},"
        "{\"image\":{\"src\":\"https://cdn2/s1.jpg\"}},{\"image\":{\"src\":\"https://cdn2/s2.jpg\"}}]}}}]}";
    ParseEpicProductPage(content, page);
    CHECK(page.media.shots.size() == 3 && page.media.shots[0] == "https://cdn2/s1.jpg" && page.media.shots[2] == "https://cdn2/g1.jpg");
    CHECK(page.media.heroUrls.size() == 3 && page.media.heroUrls[0] == "https://cdn2/bg-2560x1440.jpg" &&
          page.media.heroUrls[1] == "https://cdn2/s1.jpg" && page.media.heroUrls[2] == "https://cdn1/wide.jpg");
    CHECK(page.media.logoUrl == "https://cdn2/logo-350x100-ab.png");
    CHECK(page.media.summary == "Short." && page.details.developer == "Psyonix" && page.details.publisher == "Epic");
    CHECK(page.details.about == "Big\n\n\xE2\x80\xA2 one\n\xE2\x80\xA2 two\n\nEnd & more");
    CHECK(page.media.trailer == "https://media/m.m3u8" && page.media.trailerThumb == "https://media/t.jpg");
    EpicPage square;
    ParseEpicProductPage("{\"pages\":[{\"type\":\"productHome\",\"data\":{\"hero\":{\"logoImage\":{\"src\":\"https://c/ic1-400x400-1.png\"},"
                         "\"video\":{\"recipes\":\"{\\\"en-US\\\":\\\"06deadf1-68ce\\\"}\"}}}}]}", square);
    CHECK(square.media.logoUrl.empty());   // an icon isn't a logo
    CHECK(square.media.trailer == "https://epic-games-store-cdn.qstv.on.epicgames.com/output/06deadf1-68ce/output.mp4");   // a page naming a video
    EpicPage qs;
    CHECK(ParseEpicCatalogEntry("{\"data\":{\"Catalog\":{\"searchStore\":{\"elements\":[{\"title\":\"Fortnite\",\"id\":\"f1\",\"keyImages\":["
                                "{\"type\":\"heroCarouselVideo\",\"url\":\"com.epicgames.video.qs://045a0a8b-3e30?cover=https%3A%2F%2Fcdn1.epicgames.com%2Fc.jpg\"}]}]}}}}",
                                "Fortnite", "", qs));
    CHECK(qs.media.trailer == "https://epic-games-store-cdn.qstv.on.epicgames.com/output/045a0a8b-3e30/output.mp4" &&
          qs.media.trailerThumb == "https://cdn1.epicgames.com/c.jpg" && qs.videoId.empty());
    CHECK(EpicPlainText("[![Vbucks](https://cdn2/vb.png)](/discover/v-bucks)\n\n\nEverything ![x](y) you love") == "Everything you love");
    ParseEpicProductPage("not json", square);
    ParseEpicProductPage("{\"pages\":[]}", square);

    CHECK(ParseEpicVideo("{\"data\":{\"Video\":{\"fetchVideoByLocale\":[{\"recipe\":\"video-webm\",\"mediaRefId\":\"e6\"},"
                         "{\"recipe\":\"video-hls\",\"mediaRefId\":\"4bc1903e\"}]}}}") == "4bc1903e");
    CHECK(ParseEpicVideo("{}").empty());
    std::string stream, thumb;
    CHECK(ParseEpicMediaRef("{\"data\":{\"Media\":{\"getMediaRef\":{\"outputs\":[{\"url\":\"https://m/x-high_v4.m3u8\",\"key\":\"high\"},"
                            "{\"url\":\"https://m/x-thumb.png\",\"key\":\"thumbnail\"},{\"url\":\"https://m/x.m3u8\",\"key\":\"manifest\"}]}}}}", stream, thumb));
    CHECK(stream == "https://m/x.m3u8" && thumb == "https://m/x-thumb.png");
    CHECK(!ParseEpicMediaRef("{}", stream, thumb));
    CHECK(EpicDate("2099-01-01T00:00:00.000Z").empty() && EpicDate("junk").empty() && EpicDate("2017-07-25T04:00:00Z") == "25 Jul, 2017");
    CHECK(EpicPageSearchBody("a \"b\"").find("\"keywords\":\"a \\\"b\\\"\"") != std::string::npos);
    CHECK(EpicVideoBody("v1").find("\"id\":\"v1\"") != std::string::npos && EpicMediaRefBody("m1").find("getMediaRef") != std::string::npos);

    // The lookup: search, page, video, media ref; then the cache answers (a week), "not on Epic" too.
    const std::string dir = tmp + "/epic-media";
    long long now = 1000;
    std::vector<std::string> asked;
    bool offline = false;
    auto fetch = [&](const std::string& url, const std::string& post) -> std::optional<std::string> {
        if (offline) return std::nullopt;
        asked.push_back(url + (post.find("fetchVideoByLocale") != std::string::npos ? " video" : post.find("getMediaRef") != std::string::npos ? " ref" : ""));
        if (url.find("/content/products/rocket-league") != std::string::npos)
            return std::string("{\"pages\":[{\"type\":\"productHome\",\"data\":{\"about\":{\"description\":\"Line one\\nLine two\"},"
                               "\"carousel\":{\"items\":[{\"image\":{\"src\":\"https://cdn2/s1.jpg\"}}]}}}]}");
        if (post.find("fetchVideoByLocale") != std::string::npos)
            return std::string("{\"data\":{\"Video\":{\"fetchVideoByLocale\":[{\"recipe\":\"video-hls\",\"mediaRefId\":\"c0ffee\"}]}}}");
        if (post.find("getMediaRef") != std::string::npos)
            return std::string("{\"data\":{\"Media\":{\"getMediaRef\":{\"outputs\":[{\"url\":\"https://m/c0ffee.m3u8\",\"key\":\"manifest\"}]}}}}");
        if (post.find("searchStore") != std::string::npos) return search;
        return std::nullopt;
    };
    EpicPages pages(dir, fetch, [&] { return now; });
    auto found = pages.Find("Rocket League", "RocketLeagueAppName");
    CHECK(found && found->media.trailer == "https://m/c0ffee.m3u8" && found->media.shots.size() == 2);
    CHECK(found && found->details.about == "Line one\nLine two" && found->media.summary == "Soccer with cars.");
    CHECK(asked.size() == 4 && asked[1].find("store-content-ipv4.ak.epicgames.com/api/en-US/content/products/rocket-league") != std::string::npos &&
          asked[2].find(" video") != std::string::npos && asked[3].find(" ref") != std::string::npos);
    offline = true;
    auto cached = pages.Find("Rocket League", "RocketLeagueAppName");
    CHECK(cached && cached->media.trailer == found->media.trailer && cached->details.about == "Line one\nLine two" &&
          cached->media.shots == found->media.shots && cached->media.heroUrls == found->media.heroUrls &&
          cached->details.releaseDate == "23 Sep, 2020" && cached->media.source == "Epic Games");
    CHECK(!pages.Find("Unknown Game", ""));   // offline: not cached, nothing
    offline = false;
    CHECK(!pages.Find("Unknown Game", ""));   // not on Epic: asked once...
    const size_t n = asked.size();
    CHECK(!pages.Find("Unknown Game", "") && asked.size() == n);   // ...then cached
    now += 8LL * 24 * 3600;
    CHECK(!pages.Find("Unknown Game", "") && asked.size() == n + 1);   // a week on: asked again
}

int main() {
    char tmpl[] = "/tmp/plunder-stores-XXXXXX";
    const char* tmp = mkdtemp(tmpl);
    if (!tmp) { std::printf("  FAIL no temp dir\n"); return 1; }
    testVdf();
    testAppInfo(tmp);
    testSteam(tmp);
    testHeroic(tmp);
    testLutris(tmp);
    testLutrisServiceArt(tmp);
    testWindows(tmp);
    testCatalog();
    testEpicPage(tmp);
    testMerge();
    testUris();
    testTabs();
    if (std::system((std::string("rm -rf '") + tmp + "'").c_str())) {}
    if (failures == 0) std::printf("stores tests passed\n");
    return failures == 0 ? 0 : 1;
}
