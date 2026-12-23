// Torrent engine tests, fully offline: a tiny torrent made from a test file moves
// between a seeding libtorrent session and Plunder's engine on 127.0.0.1, with no
// DHT or internet (one test runs a tiny tracker on 127.0.0.1). Run by tests/run.sh when libtorrent-rasterbar is installed.
#include "../src/torrent/Engine.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <string>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <atomic>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/write_resume_data.hpp>

namespace lt = libtorrent;

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

namespace {
std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
long long sizeOf(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 ? (long long)st.st_size : -1;
}
std::string tempDir() {
    char tmpl[] = "/tmp/plunder-torrent-XXXXXX";
    return mkdtemp(tmpl) ? tmpl : "";
}
void writeRandom(const std::string& path, size_t bytes, unsigned seed) {
    std::mt19937 rng(seed);
    std::string data(bytes, '\0');
    for (char& c : data) c = (char)(rng() & 0xff);
    std::ofstream(path, std::ios::binary).write(data.data(), (std::streamsize)data.size());
}
// A .torrent for `dir/name` (a folder of files), written to `out`. Returns its info.
std::shared_ptr<lt::torrent_info> makeTorrent(const std::string& dir, const std::string& name, const std::string& out) {
    lt::file_storage fs;
    lt::add_files(fs, dir + "/" + name);
    lt::create_torrent ct(fs, 16 * 1024);
    lt::set_piece_hashes(ct, dir);
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    std::ofstream(out, std::ios::binary).write(buf.data(), (std::streamsize)buf.size());
    return std::make_shared<lt::torrent_info>(out);
}
std::unique_ptr<lt::session> seeder(const std::string& dir, std::shared_ptr<lt::torrent_info> ti, int port) {
    lt::settings_pack p;
    p.set_str(lt::settings_pack::listen_interfaces, "127.0.0.1:" + std::to_string(port));
    p.set_bool(lt::settings_pack::enable_dht, false);
    p.set_bool(lt::settings_pack::enable_lsd, false);
    p.set_bool(lt::settings_pack::enable_upnp, false);
    p.set_bool(lt::settings_pack::enable_natpmp, false);
    auto s = std::make_unique<lt::session>(lt::session_params(p));
    lt::add_torrent_params atp;
    atp.ti = ti;
    atp.save_path = dir;
    atp.flags |= lt::torrent_flags::seed_mode;
    s->add_torrent(atp);
    return s;
}
Torrent::Settings localSettings(int port) {
    Torrent::Settings s;
    s.port = port;
    s.listenAddress = "127.0.0.1";
    s.upnp = s.dht = s.lsd = false;
    return s;
}
// Polls until `phase` (or timeout). Reconnects to the seeder now and then.
bool waitFor(Torrent::Engine& e, const std::string& id, Torrent::Phase phase, int seedPort, int seconds) {
    for (int i = 0; i < seconds * 10; ++i) {
        auto s = e.status(id);
        if (s && s->phase == phase) return true;
        if (i % 20 == 0) e.connectPeer(id, "127.0.0.1", seedPort);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}
}  // namespace

static void testNames() {
    CHECK(Torrent::IsMagnet("magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=x"));
    CHECK(Torrent::IsMagnet("  MAGNET:?XT=URN:BTIH:0123456789ABCDEF0123456789ABCDEF01234567 \n"));
    CHECK(Torrent::IsMagnet("magnet:?xt=urn:btmh:1220abcd"));
    CHECK(!Torrent::IsMagnet("https://example.com/file.torrent"));
    CHECK(!Torrent::IsMagnet("magnet:?dn=only-a-name"));
    CHECK(Torrent::IsTorrentFileName("/home/me/Downloads/Game.TORRENT"));
    CHECK(!Torrent::IsTorrentFileName("Game.torrent.part"));
    CHECK(!Torrent::IsTorrentFileName(".torrent"));
    // Windows' libtorrent joins a torrent's folders with '\': the queue and Add torrent want '/'.
    CHECK(Torrent::SlashPath("celeste-homebrew\\Celeste.Classic.v1.2.Homebrew.gba", '\\') ==
          "celeste-homebrew/Celeste.Classic.v1.2.Homebrew.gba");
    CHECK(Torrent::SlashPath("Pack\\Disc 1\\Game.chd", '\\') == "Pack/Disc 1/Game.chd");
    CHECK(Torrent::SlashPath("Game.gba", '\\') == "Game.gba");
    // Elsewhere '/' already: unchanged, even a '\' that is part of a file name.
    CHECK(Torrent::SlashPath("Pack/odd\\name.gba", '/') == "Pack/odd\\name.gba");

    // Peers the swarm has: the peer list or the tracker's seeds + downloaders, whichever is larger;
    // -1 (tracker didn't say) counts as none; never fewer than are connected.
    CHECK(Torrent::AvailablePeers(0, -1, -1, 0) == 0);
    CHECK(Torrent::AvailablePeers(9, -1, -1, 2) == 9);
    CHECK(Torrent::AvailablePeers(4, 10, 3, 1) == 13);
    CHECK(Torrent::AvailablePeers(20, 10, 3, 1) == 20);
    CHECK(Torrent::AvailablePeers(0, -1, -1, 3) == 3);

    // Web seed file URLs (BEP 19): a folder seed gets the path (the torrent's name first), escaped.
    CHECK(Torrent::WebSeedFileUrl("https://archive.org/download/", "celeste.-classic.v-1.2.-homebrew/Celeste.Classic.v1.2.Homebrew.gba") ==
          "https://archive.org/download/celeste.-classic.v-1.2.-homebrew/Celeste.Classic.v1.2.Homebrew.gba");
    CHECK(Torrent::WebSeedFileUrl("http://ia800.us.archive.org/3/items/", "Pack/Game (USA) [!].gba") ==
          "http://ia800.us.archive.org/3/items/Pack/Game%20%28USA%29%20%5B%21%5D.gba");
    CHECK(Torrent::WebSeedFileUrl("https://x.example/files", "Pack/a.gba") == "https://x.example/files/Pack/a.gba");
    CHECK(Torrent::WebSeedFileUrl("https://x.example/files/", "Game.gba") == "https://x.example/files/Game.gba");
    CHECK(Torrent::WebSeedFileUrl("https://x.example/Game.gba", "Game.gba") == "https://x.example/Game.gba");   // single file
    CHECK(Torrent::WebSeedFileUrl("https://x.example/", "Pok\xC3\xA9mon/a.gba") == "https://x.example/Pok%C3%A9mon/a.gba");
}

static void testBadInput() {
    auto e = Torrent::MakeLibtorrentEngine(localSettings(47001));
    std::string error;
    CHECK(e->add("magnet:?xt=urn:btih:nothex", "/tmp", "", false, &error).empty());
    CHECK(!error.empty());
    error.clear();
    CHECK(e->add("/nonexistent/x.torrent", "/tmp", "", false, &error).empty());
    CHECK(!error.empty());
}

// A .torrent file with two files: only the wanted one is downloaded, then the torrent
// stops (Finished, nothing uploaded after) and the resume file exists.
static void testTorrentFile() {
    const std::string src = tempDir(), dst = tempDir();
    mkdir((src + "/Pack").c_str(), 0755);
    writeRandom(src + "/Pack/Game (USA).gba", 300 * 1024 + 123, 1);
    writeRandom(src + "/Pack/Readme.txt", 40 * 1024, 2);
    auto ti = makeTorrent(src, "Pack", src + "/pack.torrent");
    auto seed = seeder(src, ti, 47011);

    auto e = Torrent::MakeLibtorrentEngine(localSettings(47012));
    std::string error;
    const std::string resume = dst + "/pack.resume";
    std::string id = e->add(src + "/pack.torrent", dst, resume, true, &error);
    CHECK(!id.empty());
    auto files = e->files(id);
    CHECK(files.size() == 2);
    std::vector<bool> wanted;
    for (auto& f : files) wanted.push_back(f.path.find(".gba") != std::string::npos);
    e->setWanted(id, wanted);
    auto st = e->status(id);
    CHECK(st && st->phase == Torrent::Phase::Paused);
    e->resume(id);
    CHECK(waitFor(*e, id, Torrent::Phase::Finished, 47011, 60));
    st = e->status(id);
    CHECK(st && st->upRate == 0);
    CHECK(st && st->done == 300 * 1024 + 123 && st->total == st->done);
    CHECK(readAll(dst + "/Pack/Game (USA).gba") == readAll(src + "/Pack/Game (USA).gba"));
    CHECK(sizeOf(dst + "/Pack/Readme.txt") <= 0 || readAll(dst + "/Pack/Readme.txt") != readAll(src + "/Pack/Readme.txt"));
    e->resume(id);   // a finished torrent never starts again (no seeding)
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    st = e->status(id);
    CHECK(st && st->phase == Torrent::Phase::Finished);
    e->saveResume(id);
    for (int i = 0; i < 50 && sizeOf(resume) <= 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(sizeOf(resume) > 0);
    e->remove(id, false);
    CHECK(!e->status(id));
    CHECK(sizeOf(resume) > 0);   // kept for a later add
    CHECK(sizeOf(dst + "/Pack/Game (USA).gba") > 0);   // kept: deleteFiles was false
    // Added again from its resume data: known to be complete, so it stays Finished.
    std::string again = e->add(src + "/pack.torrent", dst, resume, true, &error);
    CHECK(again == id);
    bool finished = false;
    for (int i = 0; i < 50 && !finished; ++i) {
        auto s = e->status(again);
        finished = s && s->phase == Torrent::Phase::Finished;
        if (!finished) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(finished);
    e->remove(again, true);
    CHECK(sizeOf(resume) < 0);
}

// What finishing a stuck torrent from its web seeds needs (Downloads::Queue): its web seeds, the
// pieces of the wanted files (one shared with the file that isn't), and each piece's hash check.
// A v1-only torrent with a web seed, as the Internet Archive makes them (no padding between files).
static void testPieces() {
    const std::string src = tempDir(), dst = tempDir();
    mkdir((src + "/Pack").c_str(), 0755);
    writeRandom(src + "/Pack/Game (USA).gba", 300 * 1024 + 123, 3);
    writeRandom(src + "/Pack/Readme.txt", 40 * 1024, 4);
    lt::file_storage fs;
    lt::add_files(fs, src + "/Pack");
    lt::create_torrent ct(fs, 16 * 1024, lt::create_torrent::v1_only);
    ct.add_url_seed("https://seed.example/items/");
    lt::set_piece_hashes(ct, src);
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    std::ofstream(src + "/pack.torrent", std::ios::binary).write(buf.data(), (std::streamsize)buf.size());

    auto e = Torrent::MakeLibtorrentEngine(localSettings(47041));
    std::string error;
    const std::string id = e->add(src + "/pack.torrent", dst, dst + "/pack.resume", true, &error);
    CHECK(!id.empty());
    const auto seeds = e->webSeeds(id);
    CHECK(seeds.size() == 1 && seeds[0] == "https://seed.example/items/");
    const auto files = e->files(id);
    int game = -1;
    for (size_t i = 0; i < files.size(); ++i) if (files[i].path == "Pack/Game (USA).gba") game = (int)i;
    CHECK(files.size() == 2 && game >= 0);
    if (game < 0) return;
    std::vector<bool> wanted(files.size(), false);
    wanted[(size_t)game] = true;
    e->setWanted(id, wanted);
    // Known once its files are checked and the new priorities are in (setWanted is asynchronous):
    // then every piece listed holds some of the game.
    std::vector<Torrent::Piece> pieces;
    auto allGame = [&] {
        return !pieces.empty() && std::all_of(pieces.begin(), pieces.end(), [&](const Torrent::Piece& p) {
            return std::any_of(p.slices.begin(), p.slices.end(), [&](const Torrent::Slice& sl) { return sl.file == game; });
        });
    };
    for (int i = 0; i < 50 && !allGame(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        pieces = e->wantedPieces(id);
    }
    CHECK(allGame());
    // The game: 307323 bytes in pieces of 16384, beside the 40960-byte readme.
    const long long gameSize = 300 * 1024 + 123;
    long long gameBytes = 0;
    int shared = 0;
    for (const auto& p : pieces) {
        CHECK(!p.have);
        long long length = 0;
        for (const auto& sl : p.slices) {
            length += sl.length;
            if (sl.file == game) gameBytes += sl.length;
        }
        CHECK(length == 16 * 1024 || p.index == (int)((gameSize + 40 * 1024 - 1) / (16 * 1024)));   // the last may be short
        if (p.shared) ++shared;
    }
    CHECK(gameBytes == gameSize);
    CHECK(shared == 1);   // where the game and the readme meet
    if (shared != 1)
        for (const auto& p : pieces) {
            std::printf("  piece %d have=%d shared=%d:", p.index, (int)p.have, (int)p.shared);
            for (const auto& sl : p.slices) std::printf(" [file %d @%lld +%lld]", sl.file, sl.offset, sl.length);
            std::printf("\n");
        }
    const std::string data = readAll(src + "/Pack/Game (USA).gba");
    const Torrent::Piece* own = nullptr;
    for (const auto& p : pieces) if (!p.shared && p.slices.size() == 1) { own = &p; break; }
    CHECK(own != nullptr);
    if (own) {
        std::string bytes = data.substr((size_t)own->slices[0].offset, (size_t)own->slices[0].length);
        CHECK(e->pieceMatches(id, own->index, bytes));
        bytes[5] ^= 1;
        CHECK(!e->pieceMatches(id, own->index, bytes));
        CHECK(!e->pieceMatches(id, own->index, bytes.substr(1)));   // wrong size
        CHECK(!e->pieceMatches(id, 100000, bytes));                 // no such piece
    }
    CHECK(Torrent::WebSeedFileUrl(seeds[0], files[(size_t)game].path) == "https://seed.example/items/Pack/Game%20%28USA%29.gba");

    // Added again from resume data without its web seed (libtorrent drops a seed whose piece failed
    // its check, and so writes resume data without it): the seed comes back from the .torrent.
    e->remove(id, false);   // writes the resume file
    std::vector<char> rbuf;
    {
        std::ifstream in(dst + "/pack.resume", std::ios::binary);
        rbuf.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    CHECK(!rbuf.empty());
    lt::error_code ec;
    lt::add_torrent_params saved = lt::read_resume_data(rbuf, ec);
    CHECK(!ec);
    saved.url_seeds.clear();
    const std::vector<char> stripped = lt::write_resume_data_buf(saved);
    std::ofstream(dst + "/pack.resume", std::ios::binary | std::ios::trunc).write(stripped.data(), (std::streamsize)stripped.size());
    const std::string again = e->add(src + "/pack.torrent", dst, dst + "/pack.resume", true, &error);
    CHECK(again == id);
    const auto back = e->webSeeds(again);
    CHECK(back.size() == 1 && back[0] == "https://seed.example/items/");
    e->remove(again, true);
}

// A magnet added paused: it fetches the file list from the peer, then waits paused;
// resumed, it downloads.
static void testMagnet() {
    const std::string src = tempDir(), dst = tempDir();
    mkdir((src + "/Solo").c_str(), 0755);
    writeRandom(src + "/Solo/Game (Europe).sfc", 200 * 1024, 3);
    auto ti = makeTorrent(src, "Solo", src + "/solo.torrent");
    auto seed = seeder(src, ti, 47021);
    const std::string magnet = lt::make_magnet_uri(*ti);
    CHECK(Torrent::IsMagnet(magnet));

    auto e = Torrent::MakeLibtorrentEngine(localSettings(47022));
    std::string error;
    std::string id = e->add(magnet, dst, dst + "/solo.resume", true, &error);
    CHECK(!id.empty());
    auto st = e->status(id);
    CHECK(st && st->phase == Torrent::Phase::FetchingInfo);
    CHECK(waitFor(*e, id, Torrent::Phase::Paused, 47021, 60));
    auto files = e->files(id);
    CHECK(files.size() == 1);
    CHECK(!files.empty() && files[0].size == 200 * 1024);
    st = e->status(id);
    CHECK(st && st->name == "Solo" && st->total == 200 * 1024);
    // Its metadata saved as a .torrent: the same torrent, readable without peers.
    CHECK(e->saveTorrentFile(id, dst + "/saved.torrent"));
    {
        lt::error_code ec;
        lt::torrent_info saved(dst + "/saved.torrent", ec);
        CHECK(!ec && saved.info_hashes() == ti->info_hashes() && saved.num_files() == ti->num_files());
    }
    e->resume(id);
    CHECK(waitFor(*e, id, Torrent::Phase::Finished, 47021, 60));
    CHECK(readAll(dst + "/Solo/Game (Europe).sfc") == readAll(src + "/Solo/Game (Europe).sfc"));
    e->remove(id, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(sizeOf(dst + "/Solo/Game (Europe).sfc") < 0);   // deleteFiles
}

// A tracker on 127.0.0.1:`port` that answers every announce with one peer, 127.0.0.1:`peerPort`,
// until `stop`. Counts the announces it answered.
// The computer's first IPv4 address that isn't loopback ("127.0.0.1" if none).
static std::string lanAddress() {
    std::string out = "127.0.0.1";
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &((sockaddr_in*)i->ifa_addr)->sin_addr, buf, sizeof buf);
        if (std::string(buf).rfind("127.", 0) != 0) { out = buf; break; }
    }
    freeifaddrs(list);
    return out;
}

static void runTracker(int port, int peerPort, std::atomic<bool>& stop, std::atomic<int>& announces) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (sockaddr*)&a, sizeof a) != 0 || listen(fd, 8) != 0) { close(fd); return; }
    timeval tv{0, 200 * 1000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    while (!stop) {
        const int c = accept(fd, nullptr, nullptr);
        if (c < 0) continue;
        char req[2048];
        const ssize_t n = recv(c, req, sizeof req, 0);
        if (n > 0 && std::string(req, (size_t)n).find("GET /announce") == 0) {
            const unsigned char peer[6] = {127, 0, 0, 1, (unsigned char)(peerPort >> 8), (unsigned char)(peerPort & 0xff)};
            const std::string body = "d8:intervali60e5:peers6:" + std::string((const char*)peer, 6) + "e";
            const std::string resp = "HTTP/1.0 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
            send(c, resp.data(), resp.size(), 0);
            ++announces;
        }
        close(c);
    }
    close(fd);
}

// A magnet whose only way to its peers is its tracker: the engine has to announce (no
// connectPeer here). (Internet trackers and DHT failed in a way a LAN tracker doesn't show:
// see the auto-managed note in LibtorrentEngine::add.)
static void testMagnetThroughTracker() {
    const std::string src = tempDir(), dst = tempDir();
    mkdir((src + "/Duo").c_str(), 0755);
    writeRandom(src + "/Duo/Game (USA).gba", 64 * 1024, 5);
    auto ti = makeTorrent(src, "Duo", src + "/duo.torrent");
    auto seed = seeder(src, ti, 47031);
    std::atomic<bool> stop{false};
    std::atomic<int> announces{0};
    std::thread tracker(runTracker, 47033, 47031, std::ref(stop), std::ref(announces));
    // The tracker by a LAN address, as a real one is reached (a loopback one always is).
    const std::string magnet = lt::make_magnet_uri(*ti) + "&tr=http%3A%2F%2F" + lanAddress() + "%3A47033%2Fannounce";

    // Every interface, as the app listens; the torrent added the moment the session exists (the
    // app makes its engine for the first torrent), before its listen sockets are all up.
    Torrent::Settings s = localSettings(47032);
    s.listenAddress = "0.0.0.0";
    auto e = Torrent::MakeLibtorrentEngine(s);
    std::string error;
    const std::string id = e->add(magnet, dst, "", true, &error);   // as Add torrent's preview does
    CHECK(!id.empty());
    bool gotInfo = false;
    for (int i = 0; i < 300 && !gotInfo; ++i) {
        auto st = e->status(id);
        gotInfo = st && st->total > 0;
        if (!gotInfo) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(announces > 0);
    CHECK(gotInfo);
    e->remove(id, true);
    stop = true;
    tracker.join();
}

int main() {
    testNames();
    testPieces();
    testBadInput();
    testTorrentFile();
    testMagnet();
    testMagnetThroughTracker();
    if (failures) { std::printf("torrent tests: %d failed\n", failures); return 1; }
    std::printf("torrent tests: all passed\n");
    return 0;
}
