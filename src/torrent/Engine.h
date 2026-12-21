#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

// BitTorrent downloads, for torrents the user brings (a pasted magnet link or an
// opened .torrent file). Plunder never seeds: a torrent is paused the moment it has
// every wanted piece, and the download queue then installs and removes it. While it
// downloads it does upload to its peers (peers send faster to those who share back).
//
// The rest of the app only sees this interface; LibtorrentEngine.cpp implements it with
// libtorrent-rasterbar 2.0. Built only with PLUNDER_TORRENT.
namespace Torrent {

// True for "magnet:?xt=urn:btih:..." / "urn:btmh:..." (any case, surrounding spaces ignored).
bool IsMagnet(const std::string& text);
// True when `path` ends in ".torrent" (any case).
bool IsTorrentFileName(const std::string& path);

struct File {
    std::string path;    // inside the torrent ("Game (USA)/Disc 1.chd")
    long long size = 0;
};

enum class Phase {
    FetchingInfo,   // magnet: waiting for the file list from peers
    Checking,       // verifying data already on disk
    Downloading,
    Finished,       // every wanted piece is there; paused, never seeded
    Paused,         // paused by the user
    Error,          // see Status::error
};

struct Status {
    Phase phase = Phase::FetchingInfo;
    long long done = 0, total = 0;       // wanted bytes; total 0 = not known yet
    double downRate = 0, upRate = 0;     // bytes per second
    int peers = 0, seeds = 0;
    std::string name;                    // the torrent's name, "" until known
    std::string error;
};

struct Settings {
    int port = 0;                        // 0 = pick one free port in 49152-65535 (the caller keeps it)
    std::string listenAddress = "0.0.0.0";   // tests: "127.0.0.1"
    bool upnp = true;                    // UPnP and NAT-PMP port forwarding
    bool dht = true, lsd = true;         // DHT and local peer discovery (magnets without trackers)
    int downLimit = 0, upLimit = 0;      // bytes per second, 0 = no limit
    int activeLimit = 3;                 // torrents downloading at once
    bool preferEncryption = true;
};

class Engine {
public:
    virtual ~Engine() = default;

    // Adds a magnet link or a .torrent file, downloading into `saveDir`. `resumeFile` holds
    // libtorrent's resume data (read if it exists, written by saveResume() and on pause).
    // Starts paused when `paused`. Returns the torrent's id (its info-hash, hex), or "" with `error`.
    virtual std::string add(const std::string& magnetOrFile, const std::string& saveDir,
                            const std::string& resumeFile, bool paused, std::string* error) = 0;
    // The files, once known (a magnet has none until FetchingInfo ends).
    virtual std::vector<File> files(const std::string& id) const = 0;
    // Which files to download, one flag per files() entry. Others are skipped.
    virtual void setWanted(const std::string& id, const std::vector<bool>& wanted) = 0;
    virtual void pause(const std::string& id) = 0;
    virtual void resume(const std::string& id) = 0;
    // Drops the torrent from the session. With deleteFiles also what it downloaded and its
    // resume file; without, the resume file is written first (waits up to 5 s) and kept,
    // so a later add() with it continues where this stopped.
    virtual void remove(const std::string& id, bool deleteFiles) = 0;
    virtual std::optional<Status> status(const std::string& id) const = 0;
    virtual void saveResume(const std::string& id) = 0;
    // Writes the torrent's metadata as a .torrent file (a magnet's, once its file list is in),
    // so it can be added again later without asking peers. False if it isn't known yet.
    virtual bool saveTorrentFile(const std::string& id, const std::string& path) = 0;
    virtual void apply(const Settings& settings) = 0;
    virtual int listenPort() const = 0;   // the port in use, 0 if not listening yet
    // Connects to a peer directly (tests; also handy for debugging).
    virtual void connectPeer(const std::string& id, const std::string& address, int port) = 0;
};

std::unique_ptr<Engine> MakeLibtorrentEngine(const Settings& settings);

}  // namespace Torrent
