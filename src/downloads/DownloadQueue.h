#pragma once
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../net/Http.h"
#include "Installer.h"

// The app-wide download queue: games download in the background while the user
// browses, can be paused, resumed (also after Plunder restarts) and canceled,
// and retry by themselves on network errors.
struct json_object;
namespace Torrent { class Engine; }

namespace Downloads {

enum class State { Queued, Downloading, Paused, Finishing, Done, Failed, Canceled, NeedsCheck };

struct Part { std::string url, fileName; };

struct Entry {
    int id = 0;
    std::string title, site, gameUrl, coverUrl, consoleId, consoleName;   // consoleId = GameDetails::mappedFolder
    std::vector<Part> parts;                                             // main file, then further discs
    State state = State::Queued;
    int currentPart = 0;
    long long bytesDone = 0, bytesTotal = 0;   // whole entry (all parts); total 0 = unknown
    long long partsDoneBytes = 0;              // bytes of the parts already installed
    double bytesPerSecond = 0;
    std::string status;                        // "Disc 2 of 3 · 61%", "Retrying in 15 s", "Saved to …"
    int retries = 0;
    std::vector<std::string> installedFiles;   // what the finished download put into the ROM folder
    // The parts are one archive set (FitGirl): all download first, then they're
    // unpacked once into romDir/folderName.
    bool unpackTogether = false;
    std::string folderName;
    // The set's size as the site states it (FitGirl's repack size), 0 = unknown. When
    // set, it's the total and the space check's base: no size request per part.
    long long expectedBytes = 0;
    // Pause / Cancel pressed, the transfer still stopping (closing a big file on a slow
    // card takes seconds). Not saved.
    bool pausing = false, canceling = false;
    // A torrent: a magnet link, a .torrent file the user opened, or a site's .torrent URL
    // (Internet Archive). `parts` is unused. Plunder never seeds (Torrent::Engine).
    bool torrent = false;
    std::string torrentSource;                // magnet:?..., https://....torrent or a local .torrent path
    std::vector<std::string> torrentWanted;   // paths inside the torrent to download; empty = all
    std::vector<std::string> torrentSkip;     // and of those, not the files whose name starts with one of these
    int peers = 0;                            // connected peers while downloading (not saved)
    int peersAvailable = 0;                   // peers the swarm is known to have (Torrent::Status::available)
};

// Everything the queue does outside itself; RealHooks() wires the real ones,
// tests use fakes.
struct Hooks {
    // Downloads `part` into `partPath`, continuing what's there.
    std::function<Http::Result(const Part&, const std::string& partPath,
                               const std::function<bool(long long, long long)>& progress,
                               long* httpStatus, std::string* error)> transfer;
    // Fresh download links from the game page (they expire). Sets needsCheck when
    // the site wants its human check first.
    std::function<bool(Entry& entry, bool& needsCheck)> refreshLinks;
    std::function<std::string(const std::string& consoleId)> romDir;   // "" = no folder
    std::function<long long(const std::string& dir)> freeBytes;         // -1 = unknown
    std::function<long long(const Part&)> remoteSize;                    // -1 = unknown
    std::function<InstallResult(const std::string& file, const std::string& romDir,
                                const std::string& consoleId, const std::string& tempDir)> install;
    // Unpacks an unpack-together entry's parts into romDir/folderName (InstallSet).
    // `progress` is told the archive bytes read so far and their total.
    std::function<InstallResult(const std::vector<std::string>& files, const std::string& romDir,
                                const std::string& folderName, const std::string& tempDir,
                                const std::function<void(long long, long long)>& progress)> installSet;
    // Waits between retries. Unset: the queue waits itself (woken by pause/cancel).
    std::function<void(int ms)> sleepMs;
    // A game landed in a ROM folder (optional).
    std::function<void()> installed;
    // The torrent engine, made on first use (optional: unset or nullptr = no torrents here).
    std::function<Torrent::Engine*()> torrents;
    // Bytes [offset, offset + length) of the file at `url` (an HTTP Range request, through
    // `tempPath`) into `out`; false unless exactly those came. With remoteSize it finishes a
    // torrent stuck on pieces its web seeds can't give it (optional: unset = it keeps waiting).
    std::function<bool(const std::string& url, long long offset, long long length, const std::string& tempPath,
                       std::string& out)> fetchRange;
    // How long a torrent may get nowhere before its web seeds are asked for the rest over HTTP.
    int torrentStallMs = 60000;
    // How a game download from a ROM site went (optional; not for art packs): finished
    // (bytes per second while transferring) or failed at the site (HTTP error, retries
    // used up). Install problems, cancels and pauses aren't reported.
    std::function<void(const std::string& site, double bytesPerSecond, bool ok)> finished;
};

// A game this queue put into a ROM folder, kept (and saved) so it can be removed later.
struct InstalledGame {
    std::string gameUrl, title, site, coverUrl, consoleId, consoleName, text;
    std::vector<std::string> files;
};

struct Summary { int active = 0; int percent = -1; };   // active = queued+downloading+finishing; percent -1 = unknown

class Queue {
public:
    // `slots` HTTP downloads at once; torrents run beside them, `torrentSlots` at once.
    Queue(Hooks hooks, std::string stateFile, int slots, int torrentSlots = 3);
    ~Queue();                                  // stops workers, keeps .part files

    // BeingRemoved: its removal (uninstallAsync) is queued or running and would delete what this
    // download installs; nothing is added.
    enum class AddResult { Added, AlreadyThere, BeingRemoved };
    AddResult add(Entry entry);                // assigns id, state Queued, starts if a slot is free
    void pause(int id);
    void resume(int id);
    void cancel(int id);
    void remove(int id);                       // cancel if running, delete its partial files, drop it from the list
    // Deletes an installed game's files from its ROM folder and forgets it.
    // False (with `message`) if it isn't installed or is downloading again.
    bool uninstall(const std::string& gameUrl, std::string& message);
    // uninstall() on a worker thread (deleting a big folder from an SD card takes seconds).
    // `done` is called on that worker, never on the caller's thread: a screen hands the
    // result to its UI thread itself and must not capture anything that may be gone by then.
    // removing() is true from the call until just before `done` runs.
    void uninstallAsync(const std::string& gameUrl, std::function<void(bool, std::string)> done);
    bool removing(const std::string& gameUrl) const;
    std::optional<InstalledGame> installedGame(const std::string& gameUrl) const;
    std::vector<InstalledGame> installedGames() const;   // every installed game (a copy)
    // Forgets installed games whose files were all deleted outside Plunder while it ran (load()
    // does it at start), so their pages offer Download again; their done entries go too. "" checks
    // every game, else only `gameUrl`. Nothing for screenshot fixtures (their files aren't there).
    void forgetDeleted(const std::string& gameUrl = "");
    void retry(int id);
    void moveToTop(int id);
    void resumeAll();
    void pauseAll();                           // what pause() does, for every queued / downloading entry
    void clearFinished();

    std::vector<Entry> snapshot() const;
    std::optional<Entry> forGame(const std::string& gameUrl) const;
    Summary summary() const;
    std::vector<std::string> takeFinishedTitles();   // for toasts, each title once

    void loadFixture(const std::string& path, const std::string& dir);   // screenshots only
    void load();                               // read stateFile; unfinished -> Paused, failed stay Failed
    bool waitIdle(int timeoutMs);              // true when nothing is queued/downloading/finishing

private:
    struct Control {
        bool pause = false, cancel = false, remove = false;
        std::chrono::steady_clock::time_point lastSample{}, lastText{};
        long long lastBytes = 0;
    };

    void worker(bool torrents);
    void runTorrent(int id, const std::string& romDir, const std::string& work,
                    const std::function<bool(const std::string&)>& stopIfAsked,
                    const std::function<void(const std::string&)>& fail);
    void uninstallWorker();
    void finishDone(Entry& e, const std::string& lastText);
    void run(int id);
    Entry* find(int id);
    const Entry* find(int id) const;
    bool busy() const;
    void saveLocked();
    void loadFrom(::json_object* root, bool fixture);   // takes root
    void wait(int ms, int id);
    std::string workDir(const Entry& e, const std::string& romDir) const;
    std::string workDirOf(const Entry& e) const;   // "" if the console has no ROM folder
    void setFinal(Entry& e, State state, const std::string& status);

    Hooks hooks_;
    std::string stateFile_;
    mutable std::mutex m_;
    std::condition_variable cv_;       // work to do / state changes
    std::vector<Entry> entries_;       // in queue order
    std::map<std::string, InstalledGame> installed_;   // by gameUrl
    std::map<int, Control> control_;
    std::vector<std::string> finished_;
    std::vector<std::thread> workers_;
    // uninstallAsync's jobs, done one at a time by uninstaller_ (started at the first one,
    // joined by the destructor after it has done what is left).
    struct UninstallJob { std::string gameUrl; std::function<void(bool, std::string)> done; };
    std::vector<UninstallJob> uninstallJobs_;
    std::map<std::string, int> removing_;   // gameUrl -> removals asked and not done yet
    std::condition_variable uninstallCv_;
    std::thread uninstaller_;
    bool stopUninstaller_ = false;
    std::chrono::steady_clock::time_point lastSave_{};
    int nextId_ = 1;
    bool stop_ = false;
    bool fixture_ = false;   // loadFixture: installed games need no files
};

// 1 on the Trimui stock/CrossMix build (slow SD card and Wi-Fi), else 2.
int DefaultSlots();
// "8 GB", "6.4 GB", "512 MB".
std::string HumanSize(long long bytes);
// "Disc 2 of 3 · 1.1 GB of 6.3 GB · 2.1 MB/s · 43 min" (what's known of it),
// or the retry message while waiting to retry.
std::string ProgressLine(const Entry& entry);
// A torrent's peers: "1 peer", "3 peers", or "2 of 14 peers" when more are known than connected.
std::string PeersText(int connected, int available);
// The Downloads header's line: "3 in the queue · 22 MB/s · 41 GB free". The queue is what is not
// finished (done, failed, canceled); only paused entries: "2 paused"; nothing: "Nothing downloading".
// The speed is left out at 0, the free space when freeBytes < 0 (unknown).
std::string SummaryLine(const std::vector<Entry>& entries, long long freeBytes);
// A transitional row line while an action is in flight ("Pausing…", "Canceling…",
// "Removing…" when `removing`, "Checking…" when `checking` and it waits for a host check),
// else "".
std::string TransitionLabel(const Entry& entry, bool checking, bool removing);
// What the header's bulk button does: pause everything that is running or waiting, resume
// everything when all that is left is paused, or nothing to offer.
enum class BulkAction { None, PauseAll, ResumeAll };
BulkAction BulkFor(const std::vector<Entry>& entries);
// The colour cue of a row's second line: a failure red, something waiting on the user or stopped
// amber, a finished download the accent, the rest plain.
enum class Tone { Normal, Accent, Danger, Warning };
Tone ToneFor(State state);
// What the system notification says (Android): how many games are downloading,
// overall percent (-1 unknown) and a line of text. `wasActive`: something was
// downloading at the last update (so "Downloads finished" can be said once).
struct Notice { int active = 0; int percent = -1; std::string text; };
Notice NoticeFor(const std::vector<Entry>& entries, bool wasActive);

// The real network, ROM folders, installer and scrapers.
Hooks RealHooks();
// Whether this build has torrents (libtorrent; the Linux build), and its engine, made on
// first use (nullptr without torrents).
bool TorrentsAvailable();
Torrent::Engine* AppTorrents();

}  // namespace Downloads
