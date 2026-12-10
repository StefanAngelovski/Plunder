#include "MediaStore.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <thread>

#include <zlib.h>

namespace Art {
namespace {
constexpr long long kWeek = 7LL * 24 * 3600;
constexpr long long kRetryAfter = 30 * 60;
const char* kBase = "https://github.com/StefanAngelovski/plunder-art/releases/latest/download/media-";

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

bool gunzip(const std::string& from, const std::string& to) {
    gzFile in = gzopen(from.c_str(), "rb");
    if (!in) return false;
    std::ofstream out(to, std::ios::binary);
    char buf[16384];
    int n;
    while ((n = gzread(in, buf, sizeof buf)) > 0) out.write(buf, n);
    const bool ok = n == 0 && out.good();
    gzclose(in);
    return ok;
}
}  // namespace

MediaStore::MediaStore(std::string dir, Fetch fetch, std::function<long long()> now, bool async)
    : dir_(std::move(dir)), fetch_(std::move(fetch)), now_(std::move(now)), async_(async), alive_(std::make_shared<bool>(true)) {
    mkdir(dir_.c_str(), 0755);
}

MediaStore::~MediaStore() {
    std::lock_guard<std::mutex> l(m_);
    *alive_ = false;
}

std::shared_ptr<const Index> MediaStore::loadCached(const std::string& key, long long* mtime) const {
    const std::string path = dir_ + "/media-" + key + ".tsv";
    struct stat st{};
    if (stat(path.c_str(), &st) != 0) return nullptr;
    auto ix = std::make_shared<Index>();
    if (!ix->Load(path) || ix->Get("#repo").empty()) return nullptr;
    if (mtime) *mtime = (long long)st.st_mtime;
    return ix;
}

void MediaStore::fetchNow(const std::string& key) {
    const std::string gz = dir_ + "/media-" + key + ".tsv.gz.part", tsv = dir_ + "/media-" + key + ".tsv";
    bool ok = fetch_(kBase + key + ".tsv.gz", gz) && gunzip(gz, tsv + ".part");
    std::remove(gz.c_str());
    std::shared_ptr<const Index> ix;
    if (ok) {
        Index check;
        ok = check.Load(tsv + ".part") && !check.Get("#repo").empty() && std::rename((tsv + ".part").c_str(), tsv.c_str()) == 0;
        if (ok) ix = loadCached(key, nullptr);
    }
    std::remove((tsv + ".part").c_str());
    std::lock_guard<std::mutex> l(m_);
    Console& c = consoles_[key];
    c.fetching = false;
    if (ix) { c.index = ix; c.loadedAt = now_(); c.failedAt = 0; }
    else c.failedAt = now_();
}

void MediaStore::startFetch(const std::string& key) {
    Console& c = consoles_[key];
    if (c.fetching) return;
    c.fetching = true;
    if (!async_) {
        m_.unlock();
        fetchNow(key);
        m_.lock();
        return;
    }
    auto alive = alive_;
    std::thread([this, key, alive] {
        // The app's store lives for the whole run; `alive` guards tests and shutdown.
        if (*alive) fetchNow(key);
    }).detach();
}

std::optional<Media> MediaStore::Find(const std::string& folderKey, const std::string& title, bool* pending) {
    if (pending) *pending = false;
    if (folderKey.empty()) return std::nullopt;
    std::shared_ptr<const Index> ix;
    {
        std::unique_lock<std::mutex> l(m_);
        Console& c = consoles_[folderKey];
        if (!c.index && !c.fetching && c.loadedAt == 0) {
            long long mtime = 0;
            if (auto cached = loadCached(folderKey, &mtime)) { c.index = cached; c.loadedAt = mtime; }
        }
        const long long now = now_();
        const bool stale = !c.index || now - c.loadedAt >= kWeek;
        if (stale && !c.fetching && (c.failedAt == 0 || now - c.failedAt >= kRetryAfter)) startFetch(folderKey);
        Console& after = consoles_[folderKey];
        ix = after.index;
        if (pending) *pending = !ix && after.fetching;
    }
    if (!ix) return std::nullopt;
    const std::string row = ix->Find(title);
    if (row.empty()) return std::nullopt;
    // libretro name<TAB>flags<TAB>trailer
    const size_t a = row.find('\t'), b = a == std::string::npos ? a : row.find('\t', a + 1);
    const std::string name = row.substr(0, a);
    const std::string flags = a == std::string::npos ? "" : row.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    const std::string trailer = b == std::string::npos ? "" : row.substr(b + 1);
    const std::string base = "https://raw.githubusercontent.com/" + ix->Get("#repo") + "/master/";
    Media m;
    if (flags.find('t') != std::string::npos) m.titleUrl = base + "Named_Titles/" + urlEncode(name) + ".png";
    if (flags.find('s') != std::string::npos) m.snapUrl = base + "Named_Snaps/" + urlEncode(name) + ".png";
    if (trailer.size() == 11 && trailer.find("://") == std::string::npos) {
        m.youtubeId = trailer;
        m.trailer = "https://www.youtube.com/watch?v=" + trailer;
    } else if (trailer.rfind("https://", 0) == 0) {
        m.trailer = trailer;
    }
    return m;
}

}  // namespace Art
