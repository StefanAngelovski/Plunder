#include "DownloadQueue.h"
#include "GameParts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>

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
    if (e.torrent && e.state == State::Downloading && e.peers > 0)
        line += dot + std::to_string(e.peers) + (e.peers == 1 ? " peer" : " peers");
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
    for (const auto& dir : staleDirs) if (!dir.empty()) RemoveTree(dir);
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
    if (!dir.empty()) RemoveTree(dir);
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
    if (!dir.empty()) RemoveTree(dir);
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
    for (const auto& dir : dirs) if (!dir.empty()) RemoveTree(dir);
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
            if (!work.empty()) RemoveTree(work);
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
    makeDirs(work);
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
            if (!installed.ok) { fail(discPrefix(e) + installed.text); RemoveTree(work); return; }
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
            RemoveTree(work);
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

    RemoveTree(work);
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
    makeDirs(data);
    std::string error;
    const std::string tid = engine->add(source, data, work + "/resume.dat", true, &error);
    if (tid.empty()) { fail(error.empty() ? "The torrent can't be added." : error); return; }
    std::vector<Torrent::File> files;
    std::vector<bool> wanted;
    bool started = false;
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
            setStatus(st->peers > 0 ? "Getting the file list\xE2\x80\xA6" : "Looking for peers\xE2\x80\xA6");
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
            if (st->phase == Torrent::Phase::Checking) p->status = "Checking files\xE2\x80\xA6";
            else if (st->phase == Torrent::Phase::Paused) p->status = "Waiting for a free slot";
            else if (st->peers == 0) p->status = "Looking for peers\xE2\x80\xA6";
            else p->status = st->total > 0 ? std::to_string(std::min(99LL, st->done * 100 / st->total)) + "%" : HumanSize(st->done);
            if (Clock::now() - lastSave_ >= std::chrono::seconds(5)) saveLocked();
        }
        wait(500, id);
    }

    // 3. Every chosen file is in: stop sharing (no seeding) and install them.
    engine->remove(tid, false);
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
        if (!installed.ok) { fail(installed.text); RemoveTree(work); return; }
        installedFiles.insert(installedFiles.end(), installed.files.begin(), installed.files.end());
        lastText = installed.text;
    }
    if (paths.size() > 1) lastText = std::to_string(paths.size()) + " files: " + lastText;
    if (hooks_.installed && !IsArtEntry(e.consoleId)) hooks_.installed();
    RemoveTree(work);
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
