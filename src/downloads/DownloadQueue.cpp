#include "DownloadQueue.h"
#include "GameParts.h"

#include <algorithm>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

#include <json-c/json.h>

#include "../app/consolePolicies/ConsoleZipPolicy.h"
#include "../torrent/Engine.h"

namespace Downloads {
namespace {
using Clock = std::chrono::steady_clock;

const int kBackoffMs[] = {5000, 15000, 30000, 60000, 120000};
const int kMaxRetries = 5;

bool isFinal(State s) { return s == State::Done || s == State::Failed || s == State::Canceled; }
bool isActive(State s) { return s == State::Queued || s == State::Downloading || s == State::Finishing; }
// A torrent's file `path` is the wanted one: the same path, or `want` under a top folder
// ("item/ROMs/a.zip" for "ROMs/a.zip": Internet Archive's torrents put the item in one).
bool torrentPathMatches(const std::string& path, const std::string& want) {
    if (path == want) return true;
    return !want.empty() && path.size() > want.size() && path[path.size() - want.size() - 1] == '/' &&
           path.compare(path.size() - want.size(), want.size(), want) == 0;
}
// The file's name (after the last '/') starts with one of `skip`.
bool torrentNameSkipped(const std::string& path, const std::vector<std::string>& skip) {
    const size_t slash = path.rfind('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    for (const auto& s : skip)
        if (!s.empty() && name.compare(0, s.size(), s) == 0) return true;
    return false;
}
bool isHttpUrl(const std::string& s) { return s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0; }
bool copyFile(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    if (!in) return false;
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    out << in.rdbuf();
    return (bool)out;
}

long long fileSize(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 ? (long long)st.st_size : -1;
}
void makeDirs(const std::string& path) {
    for (size_t at = 1; at != std::string::npos; ) {
        at = path.find('/', at + 1);
        mkdir(path.substr(0, at).c_str(), 0755);
    }
}
// A torrent with no peer connected yet: how many it has heard of, once it has.
std::string lookingForPeers(int available) {
    std::string text = "Looking for peers\xE2\x80\xA6";
    if (available > 0) text += " (" + std::to_string(available) + " found)";
    return text;
}

// A download's work folder (workDir: <rom dir>/.plunder-downloads/<id>), made again if another
// download's removeWorkDir took .plunder-downloads away between its two mkdirs.
void makeWorkDir(const std::string& work) {
    struct stat st{};
    for (int i = 0; i < 3 && stat(work.c_str(), &st) != 0; ++i) makeDirs(work);
}
// Deletes a download's work folder, then .plunder-downloads too once nothing else is in it
// (rmdir only removes an empty folder, so other downloads' folders keep it), so no empty
// hidden folder is left in the console's ROM folder.
void removeWorkDir(const std::string& work) {
    if (work.empty()) return;
    RemoveTree(work);
    const size_t slash = work.find_last_of('/');
    if (slash == std::string::npos) return;
    const std::string parent = work.substr(0, slash);
    static const std::string kName = "/.plunder-downloads";   // only ever that folder, never the ROM folder
    if (parent.size() > kName.size() && parent.compare(parent.size() - kName.size(), kName.size(), kName) == 0)
        rmdir(parent.c_str());
}
std::string discPrefix(const Entry& e) {
    if (e.parts.size() < 2 || e.currentPart >= (int)e.parts.size()) return "";
    return std::string(e.unpackTogether ? "Part " : "Disc ") + std::to_string(e.currentPart + 1) + " of " +
           std::to_string(e.parts.size()) + " · ";
}
// Extracted archives need room for the archive and its contents at once.
long long roomFor(const Entry& e, const Part& p, long long size) {
    const bool unpacked = e.unpackTogether || IsArtEntry(e.consoleId) ||
                          (IsArchiveName(p.fileName) && shouldUnzipForFolder(e.consoleId));
    return unpacked ? size * 2 : size;
}

const char* stateKey(State s) {
    switch (s) {
        case State::Queued: return "queued";
        case State::Downloading: return "downloading";
        case State::Paused: return "paused";
        case State::Finishing: return "finishing";
        case State::Done: return "done";
        case State::Failed: return "failed";
        case State::Canceled: return "canceled";
        case State::NeedsCheck: return "needsCheck";
    }
    return "paused";
}
std::string jsonString(json_object* o, const char* key) {
    json_object* v = nullptr;
    return json_object_object_get_ex(o, key, &v) && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}
long long jsonInt(json_object* o, const char* key) {
    json_object* v = nullptr;
    return json_object_object_get_ex(o, key, &v) ? json_object_get_int64(v) : 0;
}

// ---- Finishing a stuck torrent from its web seeds ----
// An Internet Archive torrent also holds the item's own files (_meta.xml, thumbnails), which the
// Archive rewrites after making the torrent. A piece holding the end of a chosen file and the
// start of one of those then fails its hash check whatever its web seeds send, so the download
// stops short for good. The chosen files' missing bytes then come over HTTP from those web
// seeds, only from a seed whose copy is the torrent's: the file's size matches, and a whole
// piece of the file fetched from it passes the torrent's hash check. Missing pieces wholly
// inside chosen files must pass theirs too; only the bytes of pieces shared with files that
// weren't chosen can't be checked.
// A log line, out at once (stderr is buffered when it goes to a file, and Windows runs Plunder like that).
void logLine(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fflush(stderr);
}
constexpr long long kMaxWebSeedFill = 512LL << 20;   // more missing than this: keep waiting for peers

std::string hostOf(const std::string& url) {
    const size_t start = url.find("://");
    if (start == std::string::npos) return url;
    return url.substr(start + 3, url.find('/', start + 3) - (start + 3));
}
// http(s) web seeds, https first.
std::vector<std::string> httpWebSeeds(const Torrent::Engine& engine, const std::string& tid) {
    std::vector<std::string> seeds;
    for (const auto& s : engine.webSeeds(tid))
        if (isHttpUrl(s)) seeds.push_back(s);
    std::stable_sort(seeds.begin(), seeds.end(), [](const std::string& a, const std::string& b) {
        return a.rfind("https://", 0) == 0 && b.rfind("https://", 0) != 0;
    });
    return seeds;
}
struct WebSeedWrite { int file; long long offset; std::string bytes; };
// The writes that finish the chosen files, or nothing if that can't be done safely now.
std::optional<std::vector<WebSeedWrite>> planWebSeedFill(const Hooks& hooks, const Torrent::Engine& engine,
                                                         const std::string& tid, const std::vector<Torrent::File>& files,
                                                         const std::vector<bool>& wanted, const std::string& tempPath,
                                                         const std::function<bool()>& stop) {
    if (!hooks.fetchRange || !hooks.remoteSize) return std::nullopt;
    const std::vector<std::string> seeds = httpWebSeeds(engine, tid);
    if (seeds.empty()) return std::nullopt;
    const std::vector<Torrent::Piece> pieces = engine.wantedPieces(tid);
    auto chosen = [&](int f) { return f >= 0 && f < (int)files.size() && f < (int)wanted.size() && wanted[(size_t)f]; };
    std::set<int> involved;
    long long missingBytes = 0;
    for (const auto& p : pieces) {
        if (p.have) continue;
        for (const auto& s : p.slices)
            if (chosen(s.file)) { involved.insert(s.file); missingBytes += s.length; }
    }
    if (involved.empty() || missingBytes > kMaxWebSeedFill) {
        logLine("[Downloads] web seeds: nothing to fill in (%zu pieces, %lld bytes missing)\n", pieces.size(), missingBytes);
        return std::nullopt;
    }

    // A seed per file: the same size, and (where the file has a piece of its own) that piece checks out.
    std::map<int, std::string> urlOf;
    for (int f : involved) {
        const Torrent::Piece* sample = nullptr;
        for (const auto& p : pieces)
            if (!p.shared && p.slices.size() == 1 && p.slices[0].file == f) { sample = &p; break; }
        for (const auto& seed : seeds) {
            if (stop()) return std::nullopt;
            const std::string url = Torrent::WebSeedFileUrl(seed, files[(size_t)f].path);
            const long long size = hooks.remoteSize(Part{url, files[(size_t)f].path});
            if (size != files[(size_t)f].size) {
                logLine("[Downloads] web seed %s: size %lld, the torrent's %lld\n", url.c_str(), size, files[(size_t)f].size);
                continue;
            }
            if (sample) {
                std::string bytes;
                const Torrent::Slice& s = sample->slices[0];
                if (!hooks.fetchRange(url, s.offset, s.length, tempPath, bytes) || !engine.pieceMatches(tid, sample->index, bytes)) {
                    logLine("[Downloads] web seed %s: piece %d %s\n", url.c_str(), sample->index,
                            bytes.empty() ? "didn't come" : "isn't the torrent's");
                    continue;
                }
            }
            urlOf[f] = url;
            break;
        }
        if (!urlOf.count(f)) return std::nullopt;
    }

    std::vector<WebSeedWrite> writes;
    for (const auto& p : pieces) {
        if (p.have) continue;
        std::string piece;   // the whole piece, to check one that holds only chosen files
        std::vector<WebSeedWrite> mine;
        for (const auto& s : p.slices) {
            if (s.file < 0) { piece.append((size_t)s.length, '\0'); continue; }   // padding
            if (!chosen(s.file)) continue;                                      // only in a shared piece
            if (stop()) return std::nullopt;
            std::string bytes;
            if (!hooks.fetchRange(urlOf[s.file], s.offset, s.length, tempPath, bytes)) {
                logLine("[Downloads] web seed %s: bytes %lld+%lld didn't come\n", urlOf[s.file].c_str(), s.offset, s.length);
                return std::nullopt;
            }
            piece += bytes;
            mine.push_back({s.file, s.offset, std::move(bytes)});
        }
        if (!p.shared && !engine.pieceMatches(tid, p.index, piece)) {
            logLine("[Downloads] web seeds: piece %d isn't the torrent's\n", p.index);
            return std::nullopt;
        }
        for (auto& w : mine) writes.push_back(std::move(w));
    }
    return writes;
}
bool writeAt(const std::string& path, long long offset, const std::string& bytes) {
    if (const size_t slash = path.find_last_of('/'); slash != std::string::npos && slash > 0) makeDirs(path.substr(0, slash));
    { std::ofstream touch(path, std::ios::binary | std::ios::app); if (!touch) return false; }   // made if missing
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    if (!f) return false;
    f.seekp(offset);
    f.write(bytes.data(), (std::streamsize)bytes.size());
    return (bool)f;
}
}  // namespace

std::string HumanSize(long long bytes) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = (double)bytes;
    int unit = 0;
    while (v >= 1024.0 && unit < 4) { v /= 1024.0; ++unit; }
    char buf[32];
    if (v < 10.0 && std::fabs(v - std::round(v)) >= 0.05) std::snprintf(buf, sizeof buf, "%.1f %s", v, units[unit]);
    else std::snprintf(buf, sizeof buf, "%.0f %s", v, units[unit]);
    return buf;
}

std::string PeersText(int connected, int available) {
    std::string text = std::to_string(connected);
    if (available > connected) text += " of " + std::to_string(available);
    return text + (connected == 1 && available <= 1 ? " peer" : " peers");
}

std::string ProgressLine(const Entry& e) {
    const std::string dot = " \xC2\xB7 ";
    if (e.canceling) return "Canceling\xE2\x80\xA6";
    if (e.pausing) return "Pausing\xE2\x80\xA6";
    std::string prefix = discPrefix(e);
    if (e.status.rfind("Retrying", 0) == 0) return prefix + e.status;
    // A torrent before its sizes are known, or waiting: its status says what it waits for.
    if (e.torrent && (e.bytesTotal <= 0 || e.bytesPerSecond < 1.0) && e.state == State::Downloading) return e.status;
    std::string line = HumanSize(e.bytesDone);
    if (e.bytesTotal > 0) line += " of " + HumanSize(e.bytesTotal);
    if (e.bytesPerSecond >= 1.0) {
        line += dot + HumanSize((long long)e.bytesPerSecond) + "/s";
        if (e.bytesTotal > e.bytesDone) {
            long long secs = (long long)std::ceil((e.bytesTotal - e.bytesDone) / e.bytesPerSecond);
            if (secs < 60) line += dot + std::to_string(secs) + " s";
            else if (secs < 3600) line += dot + std::to_string((secs + 59) / 60) + " min";
            else line += dot + std::to_string(secs / 3600) + " h " + std::to_string((secs % 3600 + 59) / 60) + " min";
        }
    }
    if (e.torrent && e.state == State::Downloading && e.peers > 0) line += dot + PeersText(e.peers, e.peersAvailable);
    return prefix + line;
}

std::string SummaryLine(const std::vector<Entry>& entries, long long freeBytes) {
    const std::string dot = " \xC2\xB7 ";
    int queued = 0, paused = 0;
    double speed = 0;
    for (const auto& e : entries) {
        if (isFinal(e.state)) continue;
        ++queued;
        paused += e.state == State::Paused;
        if (e.state == State::Downloading && !e.pausing && !e.canceling) speed += e.bytesPerSecond;
    }
    std::string line;
    if (queued == 0) line = "Nothing downloading";
    else if (paused == queued) line = std::to_string(paused) + " paused";
    else line = std::to_string(queued) + " in the queue";
    if (speed >= 1.0) line += dot + HumanSize((long long)speed) + "/s";
    if (freeBytes >= 0) line += dot + HumanSize(freeBytes) + " free";
    return line;
}

std::string TransitionLabel(const Entry& e, bool checking, bool removing) {
    if (e.canceling) return "Canceling\xE2\x80\xA6";
    if (removing) return "Removing\xE2\x80\xA6";
    if (e.pausing) return "Pausing\xE2\x80\xA6";
    if (checking && e.state == State::NeedsCheck) return "Checking\xE2\x80\xA6";
    return "";
}

Tone ToneFor(State state) {
    switch (state) {
        case State::Failed: return Tone::Danger;
        case State::NeedsCheck: case State::Canceled: return Tone::Warning;
        case State::Done: return Tone::Accent;
        default: return Tone::Normal;
    }
}

BulkAction BulkFor(const std::vector<Entry>& entries) {
    bool running = false, paused = false;
    for (const auto& e : entries) {
        running |= isActive(e.state) && !e.pausing;
        paused |= e.state == State::Paused;
    }
    return running ? BulkAction::PauseAll : paused ? BulkAction::ResumeAll : BulkAction::None;
}

Notice NoticeFor(const std::vector<Entry>& entries, bool wasActive) {
    Notice n;
    long long done = 0, total = 0;
    const Entry* only = nullptr;
    bool anyDone = false;
    for (const auto& e : entries) {
        anyDone |= e.state == State::Done;
        if (!isActive(e.state)) continue;
        ++n.active;
        only = &e;
        if (e.bytesTotal > 0) { done += e.bytesDone; total += e.bytesTotal; }
    }
    if (total > 0) n.percent = (int)std::min<long long>(100, done * 100 / total);
    if (n.active == 0) {
        n.text = wasActive && anyDone ? "Downloads finished" : "";
        return n;
    }
    n.text = n.active == 1 ? only->title : std::to_string(n.active) + " games";
    if (n.percent >= 0) n.text += " \xC2\xB7 " + std::to_string(n.percent) + "%";
    return n;
}

Queue::Queue(Hooks hooks, std::string stateFile, int slots, int torrentSlots)
    : hooks_(std::move(hooks)), stateFile_(std::move(stateFile)) {
    for (int i = 0; i < std::max(1, slots); ++i) workers_.emplace_back(&Queue::worker, this, false);
    if (hooks_.torrents)
        for (int i = 0; i < std::max(1, torrentSlots); ++i) workers_.emplace_back(&Queue::worker, this, true);
}

Queue::~Queue() {
    {   // a removal asked for still happens (its files would otherwise stay, the record gone)
        std::lock_guard<std::mutex> l(m_);
        stopUninstaller_ = true;
    }
    uninstallCv_.notify_all();
    if (uninstaller_.joinable()) uninstaller_.join();
    {
        std::lock_guard<std::mutex> l(m_);
        stop_ = true;
        for (auto& c : control_) c.second.pause = true;
    }
    cv_.notify_all();
    for (auto& t : workers_) t.join();
    std::lock_guard<std::mutex> l(m_);
    saveLocked();
}

Entry* Queue::find(int id) {
    for (auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
const Entry* Queue::find(int id) const {
    for (const auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
bool Queue::busy() const {
    return std::any_of(entries_.begin(), entries_.end(), [](const Entry& e) { return isActive(e.state); });
}

Queue::AddResult Queue::add(Entry entry) {
    std::vector<std::string> staleDirs;
    {
        std::lock_guard<std::mutex> l(m_);
        if (removing_.count(entry.gameUrl)) return AddResult::BeingRemoved;   // it would delete this download's files
        for (const auto& e : entries_)
            if (e.gameUrl == entry.gameUrl && !isFinal(e.state)) return AddResult::AlreadyThere;
        // An earlier finished/failed attempt at the same game makes room for this one
        // (a failed one's partial files go with it).
        for (const auto& e : entries_)
            if (e.gameUrl == entry.gameUrl && e.state == State::Failed) staleDirs.push_back(workDirOf(e));
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const Entry& e) { return e.gameUrl == entry.gameUrl; }),
                       entries_.end());
        entry.id = nextId_++;
        entry.state = State::Queued;
        entry.status = "Queued";
        if (entry.torrent && !hooks_.torrents) {   // nothing would ever start it
            entry.state = State::Failed;
            entry.status = "Torrents aren't available in this version of Plunder.";
        }
        entry.currentPart = 0;
        entry.bytesDone = entry.partsDoneBytes = 0;
        entry.retries = 0;
        entries_.push_back(entry);
        saveLocked();
    }
    for (const auto& dir : staleDirs) if (!dir.empty()) removeWorkDir(dir);
    cv_.notify_all();
    return AddResult::Added;
}

void Queue::pause(int id) {
    std::lock_guard<std::mutex> l(m_);
    Entry* e = find(id);
    if (!e) return;
    if (e->state == State::Queued) {
        e->state = State::Paused;
        e->status = "Paused";
        saveLocked();
    } else if (e->state == State::Downloading || e->state == State::Finishing) {
        control_[id].pause = true;
        e->pausing = true;
        e->bytesPerSecond = 0;
    }
    cv_.notify_all();
}

void Queue::pauseAll() {
    std::lock_guard<std::mutex> l(m_);
    for (auto& e : entries_) {
        if (e.state == State::Queued) {
            e.state = State::Paused;
            e.status = "Paused";
        } else if ((e.state == State::Downloading || e.state == State::Finishing) && !e.pausing) {
            control_[e.id].pause = true;
            e.pausing = true;
            e.bytesPerSecond = 0;
        }
    }
    saveLocked();
    cv_.notify_all();
}

void Queue::resume(int id) {
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* e = find(id);
        if (!e || e->state != State::Paused) return;
        e->state = State::Queued;
        e->status = "Queued";
        e->retries = 0;
        saveLocked();
    }
    cv_.notify_all();
}

void Queue::retry(int id) {
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* e = find(id);
        if (!e || (e->state != State::Failed && e->state != State::NeedsCheck)) return;
        if (e->torrent && !hooks_.torrents) return;
        e->state = State::Queued;
        e->status = "Queued";
        e->retries = 0;
        saveLocked();
    }
    cv_.notify_all();
}

void Queue::cancel(int id) {
    std::string dir;
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* e = find(id);
        if (!e || isFinal(e->state)) return;
        if (e->state == State::Downloading || e->state == State::Finishing) {
            control_[id].cancel = true;   // the worker cleans up
            e->canceling = true;
            e->bytesPerSecond = 0;
        } else {
            std::string romDir = hooks_.romDir ? hooks_.romDir(e->consoleId) : "";
            if (!romDir.empty()) dir = workDir(*e, romDir);
            setFinal(*e, State::Canceled, "Canceled");
        }
    }
    if (!dir.empty()) removeWorkDir(dir);
    cv_.notify_all();
}

void Queue::remove(int id) {
    std::string dir;
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* e = find(id);
        if (!e) return;
        if (e->state == State::Downloading || e->state == State::Finishing) {
            Control& c = control_[id];
            c.cancel = c.remove = true;   // the worker stops, cleans up and drops it
            cv_.notify_all();
            return;
        }
        dir = workDirOf(*e);
        control_.erase(id);
        entries_.erase(std::find_if(entries_.begin(), entries_.end(), [id](const Entry& x) { return x.id == id; }));
        saveLocked();
    }
    if (!dir.empty()) removeWorkDir(dir);
    cv_.notify_all();
}

bool Queue::uninstall(const std::string& gameUrl, std::string& message) {
    std::vector<std::string> files;
    std::string title;
    {
        std::lock_guard<std::mutex> l(m_);
        for (const auto& e : entries_)
            if (e.gameUrl == gameUrl && !isFinal(e.state)) { message = "It's downloading again; cancel that first."; return false; }
        auto it = installed_.find(gameUrl);
        if (it == installed_.end()) { message = "Plunder didn't install this game."; return false; }
        files = it->second.files;
        title = it->second.title;
        installed_.erase(it);
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const Entry& e) { return e.gameUrl == gameUrl && e.state == State::Done; }),
                       entries_.end());
        saveLocked();
    }
    int failed = 0;
    for (const auto& f : files) {
        struct stat st{};
        if (lstat(f.c_str(), &st) != 0) continue;   // already gone
        if (S_ISDIR(st.st_mode)) RemoveTree(f);
        else if (std::remove(f.c_str()) != 0) ++failed;
    }
    if (hooks_.installed) hooks_.installed();   // the OS's game list changed
    cv_.notify_all();
    message = failed ? "Couldn't delete every file of " + title + "." : "Removed " + title + ".";
    return failed == 0;
}

std::optional<InstalledGame> Queue::installedGame(const std::string& gameUrl) const {
    std::lock_guard<std::mutex> l(m_);
    auto it = installed_.find(gameUrl);
    if (it == installed_.end()) return std::nullopt;
    return it->second;
}

void Queue::uninstallAsync(const std::string& gameUrl, std::function<void(bool, std::string)> done) {
    {
        std::lock_guard<std::mutex> l(m_);
        ++removing_[gameUrl];
        uninstallJobs_.push_back({gameUrl, std::move(done)});
        if (!uninstaller_.joinable()) uninstaller_ = std::thread(&Queue::uninstallWorker, this);
    }
    uninstallCv_.notify_all();
}

// Does the removals in the order asked; at the end (destructor) it finishes what's left first.
void Queue::uninstallWorker() {
    for (;;) {
        UninstallJob job;
        {
            std::unique_lock<std::mutex> l(m_);
            uninstallCv_.wait(l, [this] { return stopUninstaller_ || !uninstallJobs_.empty(); });
            if (uninstallJobs_.empty()) return;   // stopping, nothing left
            job = std::move(uninstallJobs_.front());
            uninstallJobs_.erase(uninstallJobs_.begin());
        }
        std::string message;
        const bool ok = uninstall(job.gameUrl, message);
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = removing_.find(job.gameUrl);
            if (it != removing_.end() && --it->second <= 0) removing_.erase(it);
        }
        if (job.done) job.done(ok, message);
    }
}

bool Queue::removing(const std::string& gameUrl) const {
    std::lock_guard<std::mutex> l(m_);
    return removing_.count(gameUrl) > 0;
}

void Queue::forgetDeleted(const std::string& gameUrl) {
    // True when a game had files and none of them is there any more.
    auto allGone = [](const std::vector<std::string>& files) {
        if (files.empty()) return false;
        for (const auto& f : files) {
            struct stat st{};
            if (lstat(f.c_str(), &st) == 0) return false;
        }
        return true;
    };
    std::set<std::string> gone;
    {
        std::lock_guard<std::mutex> l(m_);
        if (fixture_) return;
        auto checked = [&](const std::string& url) {
            if (!gameUrl.empty() && url != gameUrl) return false;
            if (removing_.count(url)) return false;   // being removed already
            for (const auto& e : entries_)            // downloading again: its files come back
                if (e.gameUrl == url && !isFinal(e.state)) return false;
            return true;
        };
        for (auto it = installed_.begin(); it != installed_.end();) {
            if (checked(it->first) && allGone(it->second.files)) {
                gone.insert(it->first);
                it = installed_.erase(it);
            } else {
                ++it;
            }
        }
        // Done this session and not (or no longer) in installed_: the same check on the entry's files.
        for (const auto& e : entries_)
            if (e.state == State::Done && !installed_.count(e.gameUrl) && checked(e.gameUrl) && allGone(e.installedFiles))
                gone.insert(e.gameUrl);
        if (gone.empty()) return;
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const Entry& e) { return e.state == State::Done && gone.count(e.gameUrl); }),
                       entries_.end());
        saveLocked();
    }
    if (hooks_.installed) hooks_.installed();   // the OS's game list changed
    cv_.notify_all();
}

std::vector<InstalledGame> Queue::installedGames() const {
    std::lock_guard<std::mutex> l(m_);
    std::vector<InstalledGame> out;
    out.reserve(installed_.size());
    for (const auto& kv : installed_) out.push_back(kv.second);
    return out;
}

std::string Queue::workDirOf(const Entry& e) const {
    std::string romDir = hooks_.romDir ? hooks_.romDir(e.consoleId) : "";
    return romDir.empty() ? "" : workDir(e, romDir);
}

void Queue::moveToTop(int id) {
    std::lock_guard<std::mutex> l(m_);
    auto it = std::find_if(entries_.begin(), entries_.end(), [id](const Entry& e) { return e.id == id; });
    if (it == entries_.end()) return;
    std::rotate(entries_.begin(), it, it + 1);
    saveLocked();
}

void Queue::resumeAll() {
    {
        std::lock_guard<std::mutex> l(m_);
        for (auto& e : entries_)
            if (e.state == State::Paused) { e.state = State::Queued; e.status = "Queued"; e.retries = 0; }
        saveLocked();
    }
    cv_.notify_all();
}

void Queue::clearFinished() {
    std::vector<std::string> dirs;   // failed ones' partial files
    {
        std::lock_guard<std::mutex> l(m_);
        for (const auto& e : entries_)
            if (e.state == State::Failed) dirs.push_back(workDirOf(e));
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry& e) { return isFinal(e.state); }),
                       entries_.end());
        saveLocked();
    }
    for (const auto& dir : dirs) if (!dir.empty()) removeWorkDir(dir);
}

std::vector<Entry> Queue::snapshot() const {
    std::lock_guard<std::mutex> l(m_);
    return entries_;
}

std::optional<Entry> Queue::forGame(const std::string& gameUrl) const {
    std::lock_guard<std::mutex> l(m_);
    for (auto it = entries_.rbegin(); it != entries_.rend(); ++it)
        if (it->gameUrl == gameUrl) return *it;
    // Installed earlier (a past session, or cleared from the list): show it as done.
    auto in = installed_.find(gameUrl);
    if (in == installed_.end()) return std::nullopt;
    Entry e;
    e.id = 0;   // not in the list
    e.gameUrl = gameUrl;
    e.title = in->second.title;
    e.site = in->second.site;
    e.consoleId = in->second.consoleId;
    e.consoleName = in->second.consoleName;
    e.state = State::Done;
    e.status = in->second.text;
    e.installedFiles = in->second.files;
    return e;
}

Summary Queue::summary() const {
    std::lock_guard<std::mutex> l(m_);
    Summary s;
    long long done = 0, total = 0;
    for (const auto& e : entries_) {
        if (!isActive(e.state)) continue;
        ++s.active;
        if (e.bytesTotal > 0) { done += e.bytesDone; total += e.bytesTotal; }
    }
    if (total > 0) s.percent = (int)std::min<long long>(100, done * 100 / total);
    return s;
}

std::vector<std::string> Queue::takeFinishedTitles() {
    std::lock_guard<std::mutex> l(m_);
    std::vector<std::string> out;
    out.swap(finished_);
    return out;
}

bool Queue::waitIdle(int timeoutMs) {
    std::unique_lock<std::mutex> l(m_);
    return cv_.wait_for(l, std::chrono::milliseconds(timeoutMs), [this] { return !busy(); });
}

std::string Queue::workDir(const Entry& e, const std::string& romDir) const {
    return romDir + "/.plunder-downloads/" + std::to_string(e.id);
}

void Queue::setFinal(Entry& e, State state, const std::string& status) {
    e.state = state;
    e.status = status;
    e.bytesPerSecond = 0;
    e.pausing = e.canceling = false;
    control_.erase(e.id);
    saveLocked();
    cv_.notify_all();
}

// HTTP workers take HTTP entries, torrent workers torrents: a long torrent never holds up
// the ROM-site downloads behind it.
void Queue::worker(bool torrents) {
    auto ready = [torrents](const Entry& e) { return e.state == State::Queued && e.torrent == torrents; };
    std::unique_lock<std::mutex> l(m_);
    for (;;) {
        cv_.wait(l, [&] { return stop_ || std::any_of(entries_.begin(), entries_.end(), ready); });
        if (stop_) return;
        auto it = std::find_if(entries_.begin(), entries_.end(), ready);
        it->state = State::Downloading;
        it->status = discPrefix(*it) + "Starting…";
        control_[it->id] = Control{};
        int id = it->id;
        cv_.notify_all();
        l.unlock();
        run(id);
        l.lock();
    }
}

void Queue::wait(int ms, int id) {
    if (hooks_.sleepMs) { hooks_.sleepMs(ms); return; }
    std::unique_lock<std::mutex> l(m_);
    cv_.wait_for(l, std::chrono::milliseconds(ms), [&] {
        auto c = control_.find(id);
        return stop_ || (c != control_.end() && (c->second.pause || c->second.cancel));
    });
}

void Queue::run(int id) {
    Entry e;
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        if (!p) return;
        e = *p;
    }
    // Stops the entry if the user paused/canceled it (or Plunder is closing). True if it stopped.
    auto stopIfAsked = [&](const std::string& work) {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        auto c = control_.find(id);
        if (!p) return true;
        bool cancel = c != control_.end() && c->second.cancel;
        bool pause = stop_ || (c != control_.end() && c->second.pause);
        if (cancel) {
            if (!work.empty()) removeWorkDir(work);
            if (c->second.remove) {
                control_.erase(id);
                entries_.erase(std::find_if(entries_.begin(), entries_.end(), [id](const Entry& x) { return x.id == id; }));
                saveLocked();
                cv_.notify_all();
            } else {
                setFinal(*p, State::Canceled, "Canceled");
            }
            return true;
        }
        if (pause) {
            p->pausing = false;
            p->state = State::Paused;
            p->status = "Paused";
            p->bytesPerSecond = 0;
            control_.erase(id);
            saveLocked();
            cv_.notify_all();
            return true;
        }
        return false;
    };
    auto fail = [&](const std::string& status) {
        std::lock_guard<std::mutex> l(m_);
        if (Entry* p = find(id)) setFinal(*p, State::Failed, status);
    };
    const bool reportSite = hooks_.finished && !IsArtEntry(e.consoleId) && !e.site.empty();
    auto siteFail = [&](const std::string& status) {
        fail(status);
        if (reportSite) hooks_.finished(e.site, 0, false);
    };
    double transferSecs = 0;
    long long transferBytes = 0;

    const std::string romDir = hooks_.romDir ? hooks_.romDir(e.consoleId) : "";
    if (romDir.empty()) { fail("Download failed (console folder missing)."); return; }
    const std::string work = workDir(e, romDir);
    makeWorkDir(work);
    if (e.torrent) { runTorrent(id, romDir, work, stopIfAsked, fail); return; }

    // An archive set's parts that are already downloaded (the queue's state can lag
    // behind the files after a crash) aren't downloaded again.
    if (e.unpackTogether) {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        if (!p) return;
        bool skipped = false;
        while (p->currentPart < (int)p->parts.size()) {
            long long size = fileSize(work + "/" + p->parts[p->currentPart].fileName);
            if (size < 0) break;
            p->partsDoneBytes += size;
            p->bytesDone = p->partsDoneBytes;
            ++p->currentPart;
            skipped = true;
        }
        if (skipped) saveLocked();
        e = *p;
    }

    // Sizes: the total for progress, and the free-space check. An archive set with a
    // stated size uses that (no size request per part: FuckingFast rate-limits).
    if (e.unpackTogether && e.expectedBytes > 0) {
        long long left = std::max(0LL, e.expectedBytes - e.partsDoneBytes);
        long long need = 2 * left + e.partsDoneBytes;
        long long have = e.currentPart < (int)e.parts.size()
            ? std::max(0LL, fileSize(work + "/" + e.parts[e.currentPart].fileName + ".part")) : 0;
        need -= have;
        {
            std::lock_guard<std::mutex> l(m_);
            if (Entry* p = find(id)) p->bytesTotal = e.expectedBytes;
        }
        long long free = hooks_.freeBytes ? hooks_.freeBytes(romDir) : -1;
        if (free >= 0 && need > free) { fail("Not enough space (needs " + HumanSize(need) + ")"); return; }
    } else {
        // An archive set's downloaded parts still need room to be unpacked.
        long long total = e.partsDoneBytes, need = e.unpackTogether ? e.partsDoneBytes : 0;
        bool known = true;
        for (size_t i = e.currentPart; i < e.parts.size() && known; ++i) {
            long long size = hooks_.remoteSize ? hooks_.remoteSize(e.parts[i]) : -1;
            if (size <= 0) { known = false; break; }
            total += size;
            need += roomFor(e, e.parts[i], size);
        }
        if (known) {
            long long have = e.currentPart < (int)e.parts.size()
                ? std::max(0LL, fileSize(work + "/" + e.parts[e.currentPart].fileName + ".part")) : 0;
            need -= have;
            {
                std::lock_guard<std::mutex> l(m_);
                if (Entry* p = find(id)) p->bytesTotal = total;
            }
            long long free = hooks_.freeBytes ? hooks_.freeBytes(romDir) : -1;
            if (free >= 0 && need > free) { fail("Not enough space (needs " + HumanSize(need) + ")"); return; }
        }
    }

    bool refreshed = false;
    std::string lastText;
    while (true) {
        if (stopIfAsked(work)) return;
        {
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            if (!p) return;
            e = *p;
        }
        if (e.currentPart >= (int)e.parts.size()) break;
        const Part part = e.parts[e.currentPart];
        const std::string partPath = work + "/" + part.fileName + ".part";

        auto progress = [&](long long received, long long total) {
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            auto c = control_.find(id);
            if (!p || stop_ || c == control_.end() || c->second.pause || c->second.cancel) return false;
            if (received <= 0 && total <= 0) return true;   // a wait between curl's own retries
            p->bytesDone = p->partsDoneBytes + received;
            if (p->bytesTotal <= 0 && p->parts.size() == 1 && total > 0) p->bytesTotal = total;
            auto now = Clock::now();
            Control& ctl = c->second;
            if (ctl.lastSample == Clock::time_point{}) { ctl.lastSample = now; ctl.lastBytes = p->bytesDone; }
            double dt = std::chrono::duration<double>(now - ctl.lastSample).count();
            if (dt >= 1.0) {
                double speed = (p->bytesDone - ctl.lastBytes) / dt;
                p->bytesPerSecond = p->bytesPerSecond > 0 ? 0.7 * p->bytesPerSecond + 0.3 * speed : speed;
                ctl.lastSample = now;
                ctl.lastBytes = p->bytesDone;
            }
            if (now - ctl.lastText >= std::chrono::milliseconds(200)) {
                ctl.lastText = now;
                long long percent = p->bytesTotal > 0 ? p->bytesDone * 100 / p->bytesTotal : 0;
                // A stated set size can be a little off: never 100% before it's unpacked.
                if (p->unpackTogether) percent = std::min(99LL, percent);
                p->status = discPrefix(*p) + (p->bytesTotal > 0 ? std::to_string(percent) + "%" : HumanSize(p->bytesDone));
            }
            if (now - lastSave_ >= std::chrono::seconds(5)) saveLocked();
            return true;
        };

        long status = 0;
        std::string error;
        const long long before = std::max(0LL, fileSize(partPath));
        const auto started = Clock::now();
        Http::Result result = hooks_.transfer(part, partPath, progress, &status, &error);
        transferSecs += std::chrono::duration<double>(Clock::now() - started).count();
        if (result != Http::Result::Ok) transferBytes += std::max(0LL, std::max(0LL, fileSize(partPath)) - before);

        if (result == Http::Result::Ok) {
            const std::string file = work + "/" + part.fileName;
            std::rename(partPath.c_str(), file.c_str());
            long long size = std::max(0LL, fileSize(file));
            transferBytes += std::max(0LL, size - before);
            if (e.unpackTogether) {   // unpacked with the others at the end
                std::lock_guard<std::mutex> l(m_);
                if (Entry* p = find(id)) {
                    p->partsDoneBytes += size;
                    p->bytesDone = p->partsDoneBytes;
                    ++p->currentPart;
                    p->retries = 0;
                    refreshed = false;
                    saveLocked();
                }
                continue;
            }
            {
                std::lock_guard<std::mutex> l(m_);
                if (Entry* p = find(id)) {
                    p->state = State::Finishing;
                    p->status = discPrefix(*p) + (IsArchiveName(part.fileName) ? "Extracting…" : "Saving…");
                }
            }
            InstallResult installed = hooks_.install(file, romDir, e.consoleId, work + "/extract");
            if (!installed.ok) { fail(discPrefix(e) + installed.text); removeWorkDir(work); return; }
            if (hooks_.installed && !IsArtEntry(e.consoleId)) hooks_.installed();   // packs aren't games
            lastText = installed.text;
            std::lock_guard<std::mutex> l(m_);
            if (Entry* p = find(id)) {
                p->installedFiles.insert(p->installedFiles.end(), installed.files.begin(), installed.files.end());
                p->partsDoneBytes += size;
                p->bytesDone = p->partsDoneBytes;
                ++p->currentPart;
                p->retries = 0;
                refreshed = false;   // the next disc's link may expire too
                p->state = State::Downloading;
                saveLocked();
            }
            continue;
        }
        if (result == Http::Result::Canceled) {
            if (stopIfAsked(work)) return;
            continue;   // a stray cancel nobody asked for: try again
        }
        // Failed.
        if (status >= 400 && status < 500 && status != 429) {
            if (!refreshed && hooks_.refreshLinks) {
                refreshed = true;
                Entry fresh = e;
                bool needsCheck = false;
                bool ok = hooks_.refreshLinks(fresh, needsCheck);
                std::lock_guard<std::mutex> l(m_);
                Entry* p = find(id);
                if (!p) return;
                if (needsCheck) {
                    p->state = State::NeedsCheck;
                    p->status = "Needs the human check";
                    p->bytesPerSecond = 0;
                    control_.erase(id);
                    saveLocked();
                    cv_.notify_all();
                    return;
                }
                if (ok && fresh.parts.size() == p->parts.size()) {
                    p->parts = fresh.parts;
                    continue;
                }
            }
            siteFail(discPrefix(e) + "Download failed (HTTP " + std::to_string(status) + ")");
            return;
        }
        int retries;
        {
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            if (!p) return;
            retries = p->retries;
            if (retries < kMaxRetries) {
                ++p->retries;
                p->status = "Retrying in " + std::to_string(kBackoffMs[retries] / 1000) + " s";
                p->bytesPerSecond = 0;
            }
        }
        if (retries >= kMaxRetries) {
            siteFail(discPrefix(e) + "Download failed" + (error.empty() ? "" : ": " + error));
            return;
        }
        std::fprintf(stderr, "[Downloads] %s: %s (HTTP %ld), retry %d in %d s\n", e.title.c_str(), error.c_str(), status,
                     retries + 1, kBackoffMs[retries] / 1000);
        wait(kBackoffMs[retries], id);
    }

    bool removeAsked = false;   // Remove pressed while unpacking
    if (e.unpackTogether) {
        std::vector<std::string> files;
        for (const auto& part : e.parts) files.push_back(work + "/" + part.fileName);
        {
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            if (!p) return;
            p->state = State::Finishing;
            p->status = "Unpacking…";
            p->bytesPerSecond = 0;
            saveLocked();
        }
        const std::string folder = e.folderName.empty() ? FolderNameFor(e.title) : e.folderName;
        auto unpackProgress = [&](long long done, long long total) {
            if (total <= 0) return;
            std::lock_guard<std::mutex> l(m_);
            if (Entry* p = find(id)) p->status = "Unpacking… " + std::to_string(std::min(100LL, done * 100 / total)) + "%";
        };
        InstallResult installed;
        if (hooks_.installSet) installed = hooks_.installSet(files, romDir, folder, work + "/extract", unpackProgress);
        else installed.text = "Download failed (can't unpack here)";
        // Cancel/Remove pressed while unpacking: applied now that it's over.
        bool cancel = false;
        {
            std::lock_guard<std::mutex> l(m_);
            auto c = control_.find(id);
            cancel = c != control_.end() && c->second.cancel;
            removeAsked = cancel && c->second.remove;
        }
        if (!installed.ok) {
            if (!cancel) { fail(installed.text); return; }   // the parts stay for Retry
            removeWorkDir(work);
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            if (!p) return;
            if (removeAsked) {
                control_.erase(id);
                entries_.erase(std::find_if(entries_.begin(), entries_.end(), [id](const Entry& x) { return x.id == id; }));
                saveLocked();
                cv_.notify_all();
            } else {
                setFinal(*p, State::Canceled, "Canceled");
            }
            return;
        }
        // Unpacked anyway: the game stays installed (Done); a Remove still drops it from the list.
        if (hooks_.installed) hooks_.installed();
        lastText = installed.text;
        std::lock_guard<std::mutex> l(m_);
        if (Entry* p = find(id)) p->installedFiles = installed.files;
    }

    removeWorkDir(work);
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        if (!p) return;
        finishDone(*p, lastText);
        if (removeAsked) {
            entries_.erase(std::find_if(entries_.begin(), entries_.end(), [id](const Entry& x) { return x.id == id; }));
            saveLocked();
            cv_.notify_all();
        }
    }
    if (reportSite) hooks_.finished(e.site, transferBytes / std::max(transferSecs, 0.001), true);
}

void Queue::runTorrent(int id, const std::string& romDir, const std::string& work,
                       const std::function<bool(const std::string&)>& stopIfAsked,
                       const std::function<void(const std::string&)>& fail) {
    Torrent::Engine* engine = hooks_.torrents ? hooks_.torrents() : nullptr;
    if (!engine) { fail("Torrents aren't available in this version of Plunder."); return; }
    Entry e;
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        if (!p) return;
        e = *p;
    }
    auto setStatus = [&](const std::string& text) {
        std::lock_guard<std::mutex> l(m_);
        if (Entry* p = find(id)) { p->status = text; p->bytesPerSecond = 0; p->peers = 0; }
    };
    auto asked = [&](bool& pause, bool& cancel) {
        std::lock_guard<std::mutex> l(m_);
        auto c = control_.find(id);
        cancel = c != control_.end() && c->second.cancel;
        pause = stop_ || (c != control_.end() && c->second.pause);
    };

    // 1. The torrent file (a site's link or the user's file, kept in the work folder) or the magnet.
    std::string source = e.torrentSource;
    if (!Torrent::IsMagnet(source)) {
        const std::string cached = work + "/source.torrent";
        if (fileSize(cached) <= 0) {
            if (isHttpUrl(source)) {
                setStatus("Getting the torrent\xE2\x80\xA6");
                long status = 0;
                std::string error;
                auto keepGoing = [&](long long, long long) { bool p, c; asked(p, c); return !p && !c; };
                Http::Result r = hooks_.transfer(Part{source, "source.torrent"}, cached + ".part", keepGoing, &status, &error);
                if (r != Http::Result::Ok) {
                    std::remove((cached + ".part").c_str());
                    if (stopIfAsked(work)) return;
                    fail(status > 0 ? "Couldn't get the torrent (HTTP " + std::to_string(status) + ")" : "Couldn't get the torrent");
                    return;
                }
                std::rename((cached + ".part").c_str(), cached.c_str());
            } else if (!copyFile(source, cached)) {
                fail("The torrent file can't be read.");
                return;
            }
        }
        source = cached;
    }

    // 2. Into the engine, paused until the wanted files are chosen.
    const std::string data = work + "/data";
    makeWorkDir(data);
    std::string error;
    const std::string tid = engine->add(source, data, work + "/resume.dat", true, &error);
    if (tid.empty()) { fail(error.empty() ? "The torrent can't be added." : error); return; }
    std::vector<Torrent::File> files;
    std::vector<bool> wanted;
    bool started = false;
    bool removed = false;          // out of the engine already (finished from its web seeds)
    bool webSeedTried = false;     // once per run (a refused fill means its seeds don't have this copy; pause and resume to try again)
    long long bestDone = -1;       // the most wanted bytes seen: libtorrent's count rises and falls with a
    auto lastMove = Clock::now();  // piece that keeps failing its check; when it last beat that
    for (;;) {
        bool pause = false, cancel = false;
        asked(pause, cancel);
        if (cancel || pause) {
            engine->remove(tid, cancel);   // pause keeps the data and writes its resume file
            stopIfAsked(work);
            return;
        }
        auto st = engine->status(tid);
        if (!st) { fail("The torrent stopped."); return; }
        if (st->phase == Torrent::Phase::Error) {
            engine->remove(tid, false);
            fail("Torrent error: " + st->error);
            return;
        }
        if (st->phase == Torrent::Phase::FetchingInfo) {
            setStatus(st->peers > 0 ? "Getting the file list\xE2\x80\xA6" : lookingForPeers(st->available));
        } else if (!started && (st->phase == Torrent::Phase::Paused || st->phase == Torrent::Phase::Finished)) {
            // The file list is in: download only the chosen files, if they fit.
            files = engine->files(tid);
            wanted.assign(files.size(), e.torrentWanted.empty());
            long long need = 0;
            bool any = false;
            for (size_t i = 0; i < files.size(); ++i) {
                if (!e.torrentWanted.empty())
                    wanted[i] = std::any_of(e.torrentWanted.begin(), e.torrentWanted.end(),
                                            [&](const std::string& w) { return torrentPathMatches(files[i].path, w); });
                if (wanted[i] && torrentNameSkipped(files[i].path, e.torrentSkip)) wanted[i] = false;
                if (!wanted[i]) continue;
                any = true;
                need += roomFor(e, Part{"", files[i].path}, files[i].size);
            }
            if (!any) { engine->remove(tid, true); fail("The torrent doesn't have the chosen files."); return; }
            long long free = hooks_.freeBytes ? hooks_.freeBytes(romDir) : -1;
            if (free >= 0 && need - std::max(0LL, st->done) > free) {
                engine->remove(tid, false);
                fail("Not enough space (needs " + HumanSize(need) + ")");
                return;
            }
            engine->setWanted(tid, wanted);
            engine->resume(tid);
            started = true;
            continue;   // its status after the change
        } else if (st->phase == Torrent::Phase::Finished) {
            break;
        } else {
            std::lock_guard<std::mutex> l(m_);
            Entry* p = find(id);
            if (!p) return;
            p->bytesDone = st->done;
            p->bytesTotal = st->total;
            p->bytesPerSecond = st->downRate;
            p->peers = st->peers;
            p->peersAvailable = st->available;
            if (st->phase == Torrent::Phase::Checking) p->status = "Checking files\xE2\x80\xA6";
            else if (st->phase == Torrent::Phase::Paused) p->status = "Waiting for a free slot";
            else if (st->peers == 0) p->status = lookingForPeers(st->available);
            else p->status = st->total > 0 ? std::to_string(std::min(99LL, st->done * 100 / st->total)) + "%" : HumanSize(st->done);
            if (Clock::now() - lastSave_ >= std::chrono::seconds(5)) saveLocked();
        }
        // Stuck short of the end for a while: the rest from the web seeds, if they have this copy.
        const bool downloading = started && st->phase == Torrent::Phase::Downloading && st->total > 0 && st->done < st->total;
        if (!downloading || st->done > bestDone) {
            if (downloading && bestDone >= 0 && Clock::now() - lastMove >= std::chrono::seconds(10))
                logLine("[Downloads] %s: on again after %lld s\n", e.title.c_str(),
                        (long long)std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - lastMove).count());
            bestDone = downloading ? st->done : -1;
            lastMove = Clock::now();
        } else if (!webSeedTried && Clock::now() - lastMove >= std::chrono::milliseconds(hooks_.torrentStallMs)) {
            webSeedTried = true;
            const std::vector<std::string> seeds = httpWebSeeds(*engine, tid);
            logLine("[Downloads] %s: stuck at %lld of %lld bytes, %zu web seeds\n", e.title.c_str(), st->done, st->total,
                    seeds.size());
            if (!seeds.empty() && hooks_.fetchRange) {
                setStatus("Getting the rest from " + hostOf(seeds[0]) + "\xE2\x80\xA6");
                auto stopNow = [&] { bool p = false, c = false; asked(p, c); return p || c; };
                if (auto writes = planWebSeedFill(hooks_, *engine, tid, files, wanted, work + "/range.part", stopNow)) {
                    logLine("[Downloads] %s: %zu missing parts from the web seeds\n", e.title.c_str(), writes->size());
                    engine->remove(tid, false);   // its files are ours to finish now
                    removed = true;
                    for (const auto& w : *writes) {
                        if (!writeAt(data + "/" + files[(size_t)w.file].path, w.offset, w.bytes)) {
                            fail("Couldn't save " + files[(size_t)w.file].path);
                            return;
                        }
                    }
                    for (size_t i = 0; i < files.size(); ++i) {
                        if (wanted[i] && fileSize(data + "/" + files[i].path) != files[i].size) {
                            fail("The torrent's files didn't come out right.");
                            return;
                        }
                    }
                    break;
                }
            }
        }
        wait(500, id);
    }

    // 3. Every chosen file is in: stop sharing (no seeding) and install them.
    if (!removed) engine->remove(tid, false);
    long long total = 0;
    std::vector<std::string> paths;
    for (size_t i = 0; i < files.size(); ++i)
        if (wanted[i]) { paths.push_back(data + "/" + files[i].path); total += files[i].size; }
    {
        std::lock_guard<std::mutex> l(m_);
        Entry* p = find(id);
        if (!p) return;
        p->state = State::Finishing;
        p->status = "Saving\xE2\x80\xA6";
        p->bytesDone = p->bytesTotal = total;
        p->bytesPerSecond = 0;
        p->peers = 0;
    }
    std::string lastText;
    std::vector<std::string> installedFiles;
    for (const auto& path : paths) {
        InstallResult installed = hooks_.install(path, romDir, e.consoleId, work + "/extract");
        if (!installed.ok) { fail(installed.text); removeWorkDir(work); return; }
        installedFiles.insert(installedFiles.end(), installed.files.begin(), installed.files.end());
        lastText = installed.text;
    }
    if (paths.size() > 1) lastText = std::to_string(paths.size()) + " files: " + lastText;
    if (hooks_.installed && !IsArtEntry(e.consoleId)) hooks_.installed();
    removeWorkDir(work);
    std::lock_guard<std::mutex> l(m_);
    Entry* p = find(id);
    if (!p) return;
    p->installedFiles = installedFiles;
    p->partsDoneBytes = total;
    bool removeAsked = false;
    auto c = control_.find(id);
    removeAsked = c != control_.end() && c->second.cancel && c->second.remove;
    finishDone(*p, lastText);
    if (removeAsked) {
        entries_.erase(std::find_if(entries_.begin(), entries_.end(), [id](const Entry& x) { return x.id == id; }));
        saveLocked();
        cv_.notify_all();
    }
}

void Queue::finishDone(Entry& entry, const std::string& lastText) {   // m_ held
    Entry* p = &entry;
    std::string text = lastText;
    if (p->parts.size() > 1 && !p->unpackTogether) text = "All " + std::to_string(p->parts.size()) + " discs: " + lastText;
    p->bytesDone = p->partsDoneBytes;
    if (p->bytesTotal <= 0) p->bytesTotal = p->bytesDone;
    finished_.push_back(p->title);
    if (!p->installedFiles.empty())
        installed_[p->gameUrl] = InstalledGame{p->gameUrl, p->title, p->site, p->coverUrl, p->consoleId,
                                               p->consoleName, text, p->installedFiles};
    setFinal(*p, State::Done, text);
}

void Queue::saveLocked() {
    lastSave_ = Clock::now();
    if (stateFile_.empty()) return;
    json_object* list = json_object_new_array();
    for (const auto& e : entries_) {
        if (e.state == State::Done || e.state == State::Canceled) continue;   // failed ones stay, for Retry
        json_object* o = json_object_new_object();
        json_object_object_add(o, "id", json_object_new_int(e.id));
        json_object_object_add(o, "title", json_object_new_string(e.title.c_str()));
        json_object_object_add(o, "site", json_object_new_string(e.site.c_str()));
        json_object_object_add(o, "gameUrl", json_object_new_string(e.gameUrl.c_str()));
        json_object_object_add(o, "coverUrl", json_object_new_string(e.coverUrl.c_str()));
        json_object_object_add(o, "consoleId", json_object_new_string(e.consoleId.c_str()));
        json_object_object_add(o, "consoleName", json_object_new_string(e.consoleName.c_str()));
        json_object_object_add(o, "state", json_object_new_string(stateKey(e.state)));
        json_object_object_add(o, "status", json_object_new_string(e.status.c_str()));
        json_object_object_add(o, "currentPart", json_object_new_int(e.currentPart));
        json_object_object_add(o, "bytesDone", json_object_new_int64(e.bytesDone));
        json_object_object_add(o, "bytesTotal", json_object_new_int64(e.bytesTotal));
        json_object_object_add(o, "partsDoneBytes", json_object_new_int64(e.partsDoneBytes));
        json_object_object_add(o, "unpackTogether", json_object_new_boolean(e.unpackTogether));
        json_object_object_add(o, "folderName", json_object_new_string(e.folderName.c_str()));
        json_object_object_add(o, "expectedBytes", json_object_new_int64(e.expectedBytes));
        if (e.torrent) {
            json_object_object_add(o, "torrent", json_object_new_string(e.torrentSource.c_str()));
            json_object* wanted = json_object_new_array();
            for (const auto& w : e.torrentWanted) json_object_array_add(wanted, json_object_new_string(w.c_str()));
            json_object_object_add(o, "torrentWanted", wanted);
            json_object* skip = json_object_new_array();
            for (const auto& w : e.torrentSkip) json_object_array_add(skip, json_object_new_string(w.c_str()));
            json_object_object_add(o, "torrentSkip", skip);
        }
        json_object* parts = json_object_new_array();
        for (const auto& p : e.parts) {
            json_object* po = json_object_new_object();
            json_object_object_add(po, "url", json_object_new_string(p.url.c_str()));
            json_object_object_add(po, "fileName", json_object_new_string(p.fileName.c_str()));
            json_object_array_add(parts, po);
        }
        json_object_object_add(o, "parts", parts);
        json_object_array_add(list, o);
    }
    json_object* root = json_object_new_object();
    json_object_object_add(root, "version", json_object_new_int(1));
    json_object_object_add(root, "nextId", json_object_new_int(nextId_));   // ids (and work folders) are never reused
    json_object_object_add(root, "entries", list);
    json_object* inst = json_object_new_array();
    for (const auto& kv : installed_) {
        const InstalledGame& g = kv.second;
        json_object* o = json_object_new_object();
        json_object_object_add(o, "gameUrl", json_object_new_string(g.gameUrl.c_str()));
        json_object_object_add(o, "title", json_object_new_string(g.title.c_str()));
        json_object_object_add(o, "site", json_object_new_string(g.site.c_str()));
        json_object_object_add(o, "coverUrl", json_object_new_string(g.coverUrl.c_str()));
        json_object_object_add(o, "consoleId", json_object_new_string(g.consoleId.c_str()));
        json_object_object_add(o, "consoleName", json_object_new_string(g.consoleName.c_str()));
        json_object_object_add(o, "text", json_object_new_string(g.text.c_str()));
        json_object* files = json_object_new_array();
        for (const auto& f : g.files) json_object_array_add(files, json_object_new_string(f.c_str()));
        json_object_object_add(o, "files", files);
        json_object_array_add(inst, o);
    }
    json_object_object_add(root, "installed", inst);
    const std::string tmp = stateFile_ + ".tmp";
    if (json_object_to_file_ext(tmp.c_str(), root, JSON_C_TO_STRING_PLAIN) == 0) std::rename(tmp.c_str(), stateFile_.c_str());
    json_object_put(root);
}

void Queue::load() {
    json_object* root = json_object_from_file(stateFile_.c_str());
    if (root) loadFrom(root, false);
}

// Screenshot fixtures (PLUNDER_FIXTURES): `path` is a queue file whose states are kept as
// written (downloading, done...) and whose installed games need no files. "@DIR@" in it
// becomes `dir`, so covers can sit next to it. Nothing is saved or started.
void Queue::loadFixture(const std::string& path, const std::string& dir) {
    std::string text;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
        std::fclose(f);
    }
    for (size_t at = 0; (at = text.find("@DIR@", at)) != std::string::npos; at += dir.size()) text.replace(at, 5, dir);
    {
        std::lock_guard<std::mutex> l(m_);
        fixture_ = true;
    }
    if (json_object* root = json_tokener_parse(text.c_str())) loadFrom(root, true);
}

void Queue::loadFrom(json_object* root, bool fixture) {
    json_object* list = nullptr;
    {
        std::lock_guard<std::mutex> l(m_);
        nextId_ = std::max(nextId_, (int)jsonInt(root, "nextId"));
        json_object* inst = nullptr;
        if (json_object_object_get_ex(root, "installed", &inst) && json_object_is_type(inst, json_type_array)) {
            for (size_t i = 0; i < json_object_array_length(inst); ++i) {
                json_object* o = json_object_array_get_idx(inst, i);
                InstalledGame g{jsonString(o, "gameUrl"), jsonString(o, "title"), jsonString(o, "site"),
                                jsonString(o, "coverUrl"), jsonString(o, "consoleId"), jsonString(o, "consoleName"),
                                jsonString(o, "text"), {}};
                json_object* files = nullptr;
                bool anyLeft = false;
                if (json_object_object_get_ex(o, "files", &files) && json_object_is_type(files, json_type_array))
                    for (size_t j = 0; j < json_object_array_length(files); ++j) {
                        const char* f = json_object_get_string(json_object_array_get_idx(files, j));
                        if (!f) continue;
                        g.files.push_back(f);
                        struct stat st{};
                        anyLeft |= fixture || lstat(f, &st) == 0;
                    }
                if (!g.gameUrl.empty() && anyLeft) installed_[g.gameUrl] = g;   // deleted elsewhere: forget it
            }
        }
        if (json_object_object_get_ex(root, "entries", &list) && json_object_is_type(list, json_type_array)) {
            for (size_t i = 0; i < json_object_array_length(list); ++i) {
                json_object* o = json_object_array_get_idx(list, i);
                Entry e;
                e.id = (int)jsonInt(o, "id");
                if (e.id <= 0 || find(e.id)) continue;
                e.title = jsonString(o, "title");
                e.site = jsonString(o, "site");
                e.gameUrl = jsonString(o, "gameUrl");
                e.coverUrl = jsonString(o, "coverUrl");
                e.consoleId = jsonString(o, "consoleId");
                e.consoleName = jsonString(o, "consoleName");
                e.currentPart = (int)jsonInt(o, "currentPart");
                e.bytesDone = jsonInt(o, "bytesDone");
                e.bytesTotal = jsonInt(o, "bytesTotal");
                e.partsDoneBytes = jsonInt(o, "partsDoneBytes");
                {
                    json_object* v = nullptr;
                    e.unpackTogether = json_object_object_get_ex(o, "unpackTogether", &v) && json_object_get_boolean(v);
                }
                e.folderName = jsonString(o, "folderName");
                e.expectedBytes = std::max(0LL, jsonInt(o, "expectedBytes"));
                json_object* parts = nullptr;
                if (json_object_object_get_ex(o, "parts", &parts) && json_object_is_type(parts, json_type_array))
                    for (size_t j = 0; j < json_object_array_length(parts); ++j) {
                        json_object* po = json_object_array_get_idx(parts, j);
                        e.parts.push_back({jsonString(po, "url"), jsonString(po, "fileName")});
                    }
                e.torrentSource = jsonString(o, "torrent");
                e.torrent = !e.torrentSource.empty();
                json_object* wanted = nullptr;
                if (e.torrent && json_object_object_get_ex(o, "torrentWanted", &wanted) && json_object_is_type(wanted, json_type_array))
                    for (size_t j = 0; j < json_object_array_length(wanted); ++j) {
                        json_object* w = json_object_array_get_idx(wanted, j);
                        if (json_object_is_type(w, json_type_string)) e.torrentWanted.push_back(json_object_get_string(w));
                    }
                json_object* skip = nullptr;
                if (e.torrent && json_object_object_get_ex(o, "torrentSkip", &skip) && json_object_is_type(skip, json_type_array))
                    for (size_t j = 0; j < json_object_array_length(skip); ++j) {
                        json_object* w = json_object_array_get_idx(skip, j);
                        if (json_object_is_type(w, json_type_string)) e.torrentSkip.push_back(json_object_get_string(w));
                    }
                if (!e.torrent && (e.parts.empty() || e.currentPart < 0 || e.currentPart > (int)e.parts.size())) continue;
                const std::string state = jsonString(o, "state");
                if (fixture && (state == "downloading" || state == "done" || state == "paused" || state == "queued")) {
                    e.state = state == "downloading" ? State::Downloading : state == "done" ? State::Done
                            : state == "queued" ? State::Queued : State::Paused;
                    e.status = jsonString(o, "status");
                    e.bytesPerSecond = (double)jsonInt(o, "bytesPerSecond");
                    if (e.state == State::Queued) e.state = State::Paused;   // a worker would start it
                } else if (fixture && state == "needsCheck") {
                    e.state = State::NeedsCheck;
                    e.status = jsonString(o, "status");
                } else if (state == "failed") {
                    e.state = State::Failed;   // still failed; Retry continues from its partial files
                    e.status = jsonString(o, "status");
                } else {
                    // Nothing downloads after a restart until the user says so.
                    e.state = State::Paused;
                    e.status = "Paused";
                }
                entries_.push_back(e);
                nextId_ = std::max(nextId_, e.id + 1);
            }
        }
    }
    json_object_put(root);
}

}  // namespace Downloads
