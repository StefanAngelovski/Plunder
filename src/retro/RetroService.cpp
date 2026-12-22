#include "RetroService.h"
#include "RetroAccount.h"
#include "RetroHash.h"

#include "../net/Http.h"
#include "../utils/include/HttpUtils.h"
#include "../utils/include/ImageLoader.h"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <thread>

namespace Retro {

namespace {
const char* kDir = "cache/retro";
const char* kServer = "https://retroachievements.org/dorequest.php";
constexpr long kGamesMaxAge = 7 * 24 * 3600, kSetMaxAge = 24 * 3600;

std::mutex g_cacheMutex;   // the cache files and the hash list

void ensureDir() {
    mkdir("cache", 0755);
    mkdir(kDir, 0755);
}

bool fresh(const std::string& path, long maxAge) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 0 && (long)(std::time(nullptr) - st.st_mtime) < maxAge;
}

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void writeFile(const std::string& path, const std::string& body) {
    ensureDir();
    const std::string tmp = path + ".tmp";
    { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << body; }
    std::rename(tmp.c_str(), path.c_str());
}

std::string post(const std::string& form) {
    Http::Request r;
    r.url = kServer;
    r.postData = form;
    r.userAgent = UserAgent();
    r.timeoutSeconds = 20;
    r.failOnHttpError = false;   // errors (an expired sign-in) come with a JSON body
    return Http::Fetch(r).body;
}

std::string encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// RetroAchievements' games for a console: cached a week (a stale copy beats none offline).
std::vector<GameRef> consoleGames(int console) {
    const std::string path = std::string(kDir) + "/games-" + std::to_string(console) + ".json";
    {
        std::lock_guard<std::mutex> l(g_cacheMutex);
        if (fresh(path, kGamesMaxAge)) {
            auto games = ParseSystemGames(readFile(path));
            if (!games.empty()) return games;
        }
    }
    const std::string body = post("r=systemgames&s=" + std::to_string(console));
    auto games = ParseSystemGames(body);
    std::lock_guard<std::mutex> l(g_cacheMutex);
    if (!games.empty()) writeFile(path, body);
    else games = ParseSystemGames(readFile(path));
    return games;
}

// A file's hash and its game, remembered by path, size and time (hashing a disc takes a while).
struct HashEntry { std::string hash; int game = -1; };   // game -1: not asked yet
std::string fileStamp(const std::vector<std::string>& files) {
    std::string out;
    for (const auto& f : files) {
        struct stat st{};
        stat(f.c_str(), &st);
        out += f + "|" + std::to_string((long long)st.st_size) + "|" + std::to_string((long long)st.st_mtime) + ";";
    }
    return out;
}
std::map<std::string, HashEntry> loadHashes() {
    std::map<std::string, HashEntry> out;
    std::ifstream f(std::string(kDir) + "/hashes.txt");
    for (std::string line; std::getline(f, line);) {
        const size_t a = line.rfind('\t'), b = a == std::string::npos ? a : line.rfind('\t', a - 1);
        if (b == std::string::npos) continue;
        out[line.substr(0, b)] = {line.substr(b + 1, a - b - 1), std::atoi(line.c_str() + a + 1)};
    }
    return out;
}
void saveHash(const std::string& key, const HashEntry& e) {
    if (key.find_first_of("\t\n") != std::string::npos) return;
    auto all = loadHashes();
    all[key] = e;
    std::string body;
    for (const auto& [k, v] : all) body += k + "\t" + v.hash + "\t" + std::to_string(v.game) + "\n";
    writeFile(std::string(kDir) + "/hashes.txt", body);
}
}  // namespace

struct PageLookup::Shared {
    mutable std::mutex m;
    PageResult result;
    std::atomic<unsigned> generation{0};
    void publish(unsigned gen, const PageResult& r) {
        std::lock_guard<std::mutex> l(m);
        if (gen != generation) return;   // started over meanwhile
        const unsigned v = result.version + 1;
        result = r;
        result.version = v;
    }
};

PageLookup::PageLookup() : shared_(std::make_shared<Shared>()) {}
PageLookup::~PageLookup() { ++shared_->generation; }   // a running lookup finds itself outdated

PageResult PageLookup::Result() const {
    std::lock_guard<std::mutex> l(shared_->m);
    return shared_->result;
}

unsigned PageLookup::Version() const {
    std::lock_guard<std::mutex> l(shared_->m);
    return shared_->result.version;
}

std::string PageLookup::BadgePath(const std::string& badge, bool locked) {
    return ImageLoader::CachePath(BadgeUrl(badge, locked));
}

void PageLookup::Start(const std::string& title, const std::string& console, const std::vector<std::string>& installed) {
    const bool signedIn = IsLoggedIn();
    std::string key = title + "\n" + console + "\n" + (signedIn ? "1" : "0");
    for (const auto& f : installed) key += "\n" + f;
    if (key == key_) return;
    key_ = key;
    const unsigned gen = ++shared_->generation;
    PageResult working;
    working.state = State::Working;
    working.signedIn = signedIn;
    shared_->publish(gen, working);

    std::shared_ptr<Shared> sh = shared_;
    std::thread([sh, gen, title, console, installed, signedIn] {
        PageResult r;
        r.signedIn = signedIn;
        r.state = State::None;
        const int ra = ConsoleFor(console);
        if (ra == 0) { sh->publish(gen, r); return; }
        auto outdated = [&] { return gen != sh->generation; };

        // 1. The downloaded file's hash: which version it is, for sure.
        int hashedGame = 0;
        if (!installed.empty()) {
            const std::string stamp = std::to_string(ra) + "|" + fileStamp(installed);
            HashEntry e;
            {
                std::lock_guard<std::mutex> l(g_cacheMutex);
                auto all = loadHashes();
                auto it = all.find(stamp);
                if (it != all.end()) e = it->second;
            }
            if (e.hash.empty()) {
                e.hash = HashInstalled(ra, installed);
                if (e.hash.empty()) { e.hash = "none"; e.game = 0; }   // can't be hashed (a CHD, ...): by name
            }
            if (outdated()) return;
            if (e.hash != "none" && e.game < 0) {
                const std::string body = post("r=gameid&m=" + e.hash);
                if (!body.empty()) e.game = ParseGameId(body);
            }
            if (e.game >= 0) {   // not when RetroAchievements couldn't be asked: next time
                std::lock_guard<std::mutex> l(g_cacheMutex);
                saveHash(stamp, e);
            }
            if (e.game > 0) hashedGame = e.game;
            else if (e.hash != "none" && e.game == 0) r.otherVersion = true;
        }

        // 2. The console's games: the count and points, and the name match.
        const auto games = consoleGames(ra);
        if (outdated()) return;
        if (hashedGame > 0) {
            r.confirmed = true;
            r.game.id = hashedGame;
            for (const auto& g : games) if (g.id == hashedGame) r.game = g;
        } else if (auto m = MatchByName(title, games)) {
            r.game = *m;
        }
        if (r.game.id <= 0) { sh->publish(gen, r); return; }
        r.state = State::Found;
        r.loadingSet = signedIn;
        sh->publish(gen, r);
        if (!signedIn) return;

        // 3. Signed in: the achievements (cached a day) and the player's unlocks (always asked).
        const Account acc = CurrentAccount();
        const std::string auth = "&u=" + encode(acc.user) + "&t=" + encode(acc.token) + "&g=" + std::to_string(r.game.id);
        const std::string setPath = std::string(kDir) + "/set-" + std::to_string(r.game.id) + ".json";
        std::string body;
        {
            std::lock_guard<std::mutex> l(g_cacheMutex);
            if (fresh(setPath, kSetMaxAge)) body = readFile(setPath);
        }
        bool badToken = false;
        std::string error;
        GameSet set;
        bool ok = !body.empty() && ParsePatch(body, set, error, badToken);
        if (!ok) {
            body = post("r=patch" + auth);
            ok = ParsePatch(body, set, error, badToken);
            if (ok) { std::lock_guard<std::mutex> l(g_cacheMutex); writeFile(setPath, body); }
        }
        if (outdated()) return;
        r.loadingSet = false;
        if (!ok) {
            if (badToken) {
                SignInExpired();
                r.signedIn = false;
                r.error = "Your RetroAchievements sign-in ran out. Sign in again in Settings.";
            } else if (body.empty()) {
                r.error = "Couldn't reach RetroAchievements.";
            } else {
                r.error = error;
            }
            sh->publish(gen, r);
            return;
        }
        for (int id : ParseUnlocks(post("r=unlocks" + auth + "&h=0"))) r.softcore.insert(id);
        for (int id : ParseUnlocks(post("r=unlocks" + auth + "&h=1"))) r.hardcore.insert(id);
        if (outdated()) return;
        r.set = set;
        r.haveSet = true;
        if (r.game.title.empty()) r.game.title = set.title;
        r.game.achievements = (int)set.achievements.size();
        r.game.points = TotalPoints(set);
        sh->publish(gen, r);

        // 4. The badges, for the page to pick up as they arrive.
        mkdir("cache", 0755);
        mkdir("cache/images", 0755);
        for (const auto& a : set.achievements) {
            if (outdated()) return;
            const bool earned = r.softcore.count(a.id) || r.hardcore.count(a.id);
            const std::string path = BadgePath(a.badge, !earned);
            struct stat st{};
            if (stat(path.c_str(), &st) != 0) HttpUtils::downloadImage(BadgeUrl(a.badge, !earned), path);
        }
    }).detach();
}

}  // namespace Retro
