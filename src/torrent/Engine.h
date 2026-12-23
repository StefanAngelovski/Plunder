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
// A path inside a torrent with '/' between its parts, as the rest of the app expects: libtorrent
// joins them with its platform's `separator` ('\\' on Windows, where "Game\Disc 1.chd" becomes
// "Game/Disc 1.chd"). With '/' it is returned as it is.
std::string SlashPath(std::string path, char separator);

// Status::available from libtorrent's numbers: `listed` peers in its peer list (list_peers), the
// tracker's `complete` (seeds) and `incomplete` (downloaders), each -1 when the tracker didn't
// say, and the `connected` count, which it is never below.
int AvailablePeers(int listed, int complete, int incomplete, int connected);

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
    int peers = 0, seeds = 0;            // connected now
    // Peers the swarm is known to have, connected or not: the larger of the peers libtorrent has
    // heard of (trackers, DHT, other peers) and the tracker's count of seeds plus downloaders.
    // 0 = none known yet. Never less than `peers`.
    int available = 0;
    std::string name;                   // the torrent's name, "" until known
    std::string error;
};

// One piece's bytes in one file: `file` indexes files() (-1 = padding, zeros), `offset` is
// inside that file.
struct Slice {
    int file = -1;
    long long offset = 0, length = 0;
};
// A piece holding bytes of a wanted file. `slices` covers the whole piece, in order. `shared`:
// it also holds bytes of a file that isn't wanted (on the Internet Archive those are its own
// files, rewritten after the torrent was made, so such a piece may never pass its hash check).
struct Piece {
    int index = 0;
    bool have = false;
    bool shared = false;
    std::vector<Slice> slices;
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

    // For finishing a stuck torrent over HTTP from its web seeds (Downloads::Queue):
    // The torrent's web seeds (BEP 19 url-list), as listed.
    virtual std::vector<std::string> webSeeds(const std::string& /*id*/) const { return {}; }
    // Every piece that holds bytes of a wanted file (empty until the file list is known).
    virtual std::vector<Piece> wantedPieces(const std::string& /*id*/) const { return {}; }
    // Whether `data` is piece `piece` (its hash in the torrent). False when it can't tell.
    virtual bool pieceMatches(const std::string& /*id*/, int /*piece*/, const std::string& /*data*/) const { return false; }
};

// The URL of `path` (a files() path) on web seed `seed`, as BEP 19 builds it: a seed ending in
// '/' gets the path (for a multi-file torrent that starts with the torrent's name), each part
// percent-escaped; a single-file torrent's seed without one is the file itself.
std::string WebSeedFileUrl(const std::string& seed, const std::string& path);

std::unique_ptr<Engine> MakeLibtorrentEngine(const Settings& settings);

}  // namespace Torrent
