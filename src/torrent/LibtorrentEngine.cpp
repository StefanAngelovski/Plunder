// Torrent::Engine on libtorrent-rasterbar 2.0: one session for the app, an alert thread
// that pauses torrents as soon as they finish (Plunder never seeds) and writes resume data.
#include "Engine.h"

#ifdef PLUNDER_TORRENT   // the Makefile sets it where libtorrent-rasterbar is linked (Linux)

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/hasher.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/settings_pack.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/write_resume_data.hpp>

namespace Torrent {
namespace lt = libtorrent;

namespace {
// What libtorrent joins a torrent's folders with in file_storage::file_path() (its combine_path):
// '\' on Windows, '/' elsewhere. Its own TORRENT_SEPARATOR_CHAR is private to path.cpp.
#ifdef _WIN32
constexpr char kLibtorrentSeparator = '\\';
#else
constexpr char kLibtorrentSeparator = '/';
#endif

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string hexOf(const lt::torrent_handle& h) {
    std::ostringstream out;
    out << h.info_hashes().get_best();
    return out.str();
}
bool readFile(const std::string& path, std::vector<char>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}
void writeFileAtomic(const std::string& path, const std::vector<char>& data) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out.write(data.data(), (std::streamsize)data.size());
        if (!out) return;
    }
    std::rename(tmp.c_str(), path.c_str());
}
int randomPort() {
    std::random_device rd;
    return std::uniform_int_distribution<int>(49152, 65535)(rd);
}

lt::settings_pack packFor(const Settings& s, int port) {
    lt::settings_pack p;
    p.set_str(lt::settings_pack::user_agent, "Plunder");
    p.set_str(lt::settings_pack::listen_interfaces, s.listenAddress + ":" + std::to_string(port));
    p.set_bool(lt::settings_pack::enable_upnp, s.upnp);
    p.set_bool(lt::settings_pack::enable_natpmp, s.upnp);
    p.set_bool(lt::settings_pack::enable_dht, s.dht);
    p.set_bool(lt::settings_pack::enable_lsd, s.lsd);
    p.set_int(lt::settings_pack::download_rate_limit, std::max(0, s.downLimit));
    p.set_int(lt::settings_pack::upload_rate_limit, std::max(0, s.upLimit));
    p.set_int(lt::settings_pack::active_downloads, std::max(1, s.activeLimit));
    p.set_int(lt::settings_pack::out_enc_policy, lt::settings_pack::pe_enabled);
    p.set_int(lt::settings_pack::in_enc_policy, lt::settings_pack::pe_enabled);
    p.set_int(lt::settings_pack::allowed_enc_level, lt::settings_pack::pe_both);
    p.set_bool(lt::settings_pack::prefer_rc4, s.preferEncryption);
    p.set_int(lt::settings_pack::alert_mask,
              lt::alert_category::status | lt::alert_category::error | lt::alert_category::storage);
    return p;
}

class LibtorrentEngine : public Engine {
public:
    explicit LibtorrentEngine(const Settings& s) : settings_(s), port_(s.port > 0 ? s.port : randomPort()) {
        lt::session_params params(packFor(settings_, port_));
        session_ = std::make_unique<lt::session>(std::move(params));
        alerts_ = std::thread([this] { alertLoop(); });
    }

    ~LibtorrentEngine() override {
        // Resume data for everything still here, so a restart continues where it stopped.
        {
            std::lock_guard<std::mutex> l(m_);
            for (auto& [id, t] : torrents_)
                if (t.handle.is_valid() && t.handle.status().has_metadata) {
                    t.handle.save_resume_data(lt::torrent_handle::save_info_dict);
                    ++pendingResume_;
                }
        }
        for (int i = 0; i < 50 && pendingResume_ > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        stop_ = true;
        alerts_.join();
        session_.reset();
    }

    std::string add(const std::string& magnetOrFile, const std::string& saveDir, const std::string& resumeFile,
                    bool paused, std::string* error) override {
        lt::error_code ec;
        lt::add_torrent_params atp;
        std::vector<char> resume;
        bool fromResume = false;
        if (!resumeFile.empty() && readFile(resumeFile, resume)) {
            atp = lt::read_resume_data(resume, ec);
            fromResume = !ec;
            ec.clear();
        }
        // The web seeds it came with (a .torrent's url-list, a magnet's ws=): libtorrent drops a seed
        // that sent a piece failing its check (an Internet Archive torrent's pieces shared with the
        // Archive's rewritten files), from the torrent and so from the resume data it writes.
        // Kept here, and given back to a torrent added again from its resume data.
        std::vector<std::string> seeds;
        {
            const std::string src = trim(magnetOrFile);
            lt::error_code seedError;
            if (IsMagnet(src)) {
                lt::add_torrent_params m = lt::parse_magnet_uri(src, seedError);
                if (!seedError) seeds = m.url_seeds;
            } else {
                lt::torrent_info original(src, seedError);
                if (!seedError)
                    for (const auto& w : original.web_seeds())
                        if (w.type == lt::web_seed_entry::url_seed) seeds.push_back(w.url);
            }
        }
        if (fromResume)
            for (const auto& seed : seeds)
                if (std::find(atp.url_seeds.begin(), atp.url_seeds.end(), seed) == atp.url_seeds.end()) atp.url_seeds.push_back(seed);
        if (!fromResume) {
            const std::string src = trim(magnetOrFile);
            if (IsMagnet(src)) {
                atp = lt::parse_magnet_uri(src, ec);
                if (ec) { if (error) *error = "That magnet link can't be read."; return ""; }
            } else {
                auto ti = std::make_shared<lt::torrent_info>(src, ec);
                if (ec) { if (error) *error = "That .torrent file can't be read."; return ""; }
                atp.ti = ti;
            }
        }
        atp.save_path = saveDir;
        const bool hasInfo = atp.ti && atp.ti->is_valid();
        // A paused magnet would never fetch its file list: it runs until the list is in, then pauses.
        const bool pauseOnInfo = paused && !hasInfo;
        if (paused && hasInfo) {
            atp.flags |= lt::torrent_flags::paused;
            atp.flags &= ~lt::torrent_flags::auto_managed;
        } else {
            // Paused and auto-managed: libtorrent's queue starts it. Started directly (paused
            // cleared), a torrent added as the session opens never announced to the internet's
            // trackers or DHT (0 peers for minutes; libtorrent's own add finds them in seconds).
            atp.flags |= lt::torrent_flags::paused | lt::torrent_flags::auto_managed;
        }
        lt::torrent_handle h = session_->add_torrent(std::move(atp), ec);
        if (ec || !h.is_valid()) { if (error) *error = "Couldn't add the torrent (" + ec.message() + ")."; return ""; }
        const std::string id = hexOf(h);
        std::lock_guard<std::mutex> l(m_);
        Item& t = torrents_[id];
        t.handle = h;
        t.resumeFile = resumeFile;
        t.pauseOnInfo = pauseOnInfo;
        t.userPaused = paused;
        t.webSeeds = seeds;
        return id;
    }

    std::vector<File> files(const std::string& id) const override {
        std::vector<File> out;
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return out;
        auto ti = h.torrent_file();
        if (!ti) return out;
        const lt::file_storage& fs = ti->files();
        for (lt::file_index_t i : fs.file_range()) {
            if (fs.pad_file_at(i)) continue;
            // '/' between folders on every platform (libtorrent uses '\' on Windows): the queue matches
            // the chosen files by these paths, and Add torrent shows and sorts them.
            out.push_back({SlashPath(fs.file_path(i), kLibtorrentSeparator), (long long)fs.file_size(i)});
        }
        return out;
    }

    void setWanted(const std::string& id, const std::vector<bool>& wanted) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return;
        auto ti = h.torrent_file();
        if (!ti) return;
        const lt::file_storage& fs = ti->files();
        std::vector<lt::download_priority_t> prio((size_t)fs.num_files(), lt::dont_download);
        size_t shown = 0;
        for (lt::file_index_t i : fs.file_range()) {
            if (fs.pad_file_at(i)) continue;
            bool want = shown < wanted.size() ? wanted[shown] : true;
            prio[(size_t)static_cast<int>(i)] = want ? lt::default_priority : lt::dont_download;
            ++shown;
        }
        h.prioritize_files(prio);
        std::lock_guard<std::mutex> l(m_);
        auto it = torrents_.find(id);
        if (it != torrents_.end()) it->second.finished = false;   // new wanted files: not done any more
    }

    void pause(const std::string& id) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return;
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = torrents_.find(id);
            if (it != torrents_.end()) { it->second.userPaused = true; it->second.pauseOnInfo = false; }
        }
        h.unset_flags(lt::torrent_flags::auto_managed);
        h.pause(lt::torrent_handle::graceful_pause);
        saveResume(id);
    }

    void resume(const std::string& id) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return;
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = torrents_.find(id);
            if (it == torrents_.end() || it->second.finished) return;   // finished: never seed
            it->second.userPaused = false;
        }
        // Already complete (its wanted files were all there): starting it would only seed.
        const lt::torrent_status st = h.status();
        if (st.has_metadata && (st.state == lt::torrent_status::finished || st.state == lt::torrent_status::seeding)) return;
        h.set_flags(lt::torrent_flags::auto_managed);
        h.resume();
    }

    void remove(const std::string& id, bool deleteFiles) override {
        lt::torrent_handle h;
        std::string resumeFile;
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = torrents_.find(id);
            if (it == torrents_.end()) return;
            h = it->second.handle;
            resumeFile = it->second.resumeFile;
            it->second.saved = false;
        }
        // Kept files: write the resume data first, so the next add() continues without re-checking.
        if (!deleteFiles && !resumeFile.empty() && h.is_valid() && h.status().has_metadata) {
            ++pendingResume_;
            h.save_resume_data(lt::torrent_handle::save_info_dict | lt::torrent_handle::flush_disk_cache);
            std::unique_lock<std::mutex> l(m_);
            savedCv_.wait_for(l, std::chrono::seconds(5), [&] {
                auto it = torrents_.find(id);
                return it == torrents_.end() || it->second.saved;
            });
        }
        {
            std::lock_guard<std::mutex> l(m_);
            torrents_.erase(id);
        }
        if (h.is_valid()) session_->remove_torrent(h, deleteFiles ? lt::session::delete_files : lt::remove_flags_t{});
        if (deleteFiles && !resumeFile.empty()) std::remove(resumeFile.c_str());
    }

    std::optional<Status> status(const std::string& id) const override {
        bool finished = false, userPaused = false, pauseOnInfo = false;
        lt::torrent_handle h;
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = torrents_.find(id);
            if (it == torrents_.end()) return std::nullopt;
            h = it->second.handle;
            finished = it->second.finished;
            userPaused = it->second.userPaused;
            pauseOnInfo = it->second.pauseOnInfo;
        }
        if (!h.is_valid()) return std::nullopt;
        lt::torrent_status st = h.status();
        Status s;
        s.name = st.name;
        s.done = st.total_wanted_done;
        s.total = st.has_metadata ? st.total_wanted : 0;
        s.downRate = st.download_payload_rate;
        s.upRate = st.upload_payload_rate;
        s.peers = st.num_peers;
        s.seeds = st.num_seeds;
        s.available = AvailablePeers(st.list_peers, st.num_complete, st.num_incomplete, st.num_peers);
        const bool paused = bool(st.flags & lt::torrent_flags::paused);
        if (st.errc) { s.phase = Phase::Error; s.error = st.errc.message(); }
        else if (finished || st.state == lt::torrent_status::finished || st.state == lt::torrent_status::seeding)
            s.phase = Phase::Finished;
        // A paused magnet still fetching its file list (queued, or running until the list is in).
        else if (paused && userPaused && !pauseOnInfo) s.phase = Phase::Paused;
        else if (!st.has_metadata) s.phase = Phase::FetchingInfo;
        else if (st.state == lt::torrent_status::checking_files || st.state == lt::torrent_status::checking_resume_data)
            s.phase = Phase::Checking;
        else if (paused) s.phase = Phase::Paused;
        else s.phase = Phase::Downloading;
        if (s.phase == Phase::Finished) { s.downRate = 0; s.upRate = 0; }
        return s;
    }

    void saveResume(const std::string& id) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid() || !h.status().has_metadata) return;
        ++pendingResume_;
        h.save_resume_data(lt::torrent_handle::save_info_dict | lt::torrent_handle::flush_disk_cache);
    }

    bool saveTorrentFile(const std::string& id, const std::string& path) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return false;
        auto ti = h.torrent_file();
        if (!ti || !ti->is_valid()) return false;
        std::vector<char> buf;
        lt::bencode(std::back_inserter(buf), lt::create_torrent(*ti).generate());
        if (buf.empty()) return false;
        writeFileAtomic(path, buf);
        std::ifstream check(path, std::ios::binary);
        return (bool)check;
    }

    void apply(const Settings& s) override {
        settings_ = s;
        if (s.port > 0) port_ = s.port;
        session_->apply_settings(packFor(settings_, port_));
    }

    int listenPort() const override { return session_->is_listening() ? session_->listen_port() : 0; }

    void connectPeer(const std::string& id, const std::string& address, int port) override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return;
        lt::error_code ec;
        auto addr = lt::make_address(address, ec);
        if (!ec) h.connect_peer(lt::tcp::endpoint(addr, (unsigned short)port));
    }

    std::vector<std::string> webSeeds(const std::string& id) const override {
        std::vector<std::string> out;
        lt::torrent_handle h;
        {
            std::lock_guard<std::mutex> l(m_);
            auto it = torrents_.find(id);
            if (it == torrents_.end()) return out;
            h = it->second.handle;
            out = it->second.webSeeds;   // as it came: libtorrent's own lists lose the seeds that failed
        }
        if (!h.is_valid()) return out;
        auto add = [&](const std::string& url) { if (std::find(out.begin(), out.end(), url) == out.end()) out.push_back(url); };
        for (const auto& url : h.url_seeds()) add(url);
        if (auto ti = h.torrent_file())
            for (const auto& w : ti->web_seeds())
                if (w.type == lt::web_seed_entry::url_seed) add(w.url);
        return out;
    }

    std::vector<Piece> wantedPieces(const std::string& id) const override {
        std::vector<Piece> out;
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return out;
        auto ti = h.torrent_file();
        if (!ti) return out;
        const lt::file_storage& fs = ti->files();
        const lt::torrent_status st = h.status(lt::torrent_handle::query_pieces);
        if (st.pieces.size() != fs.num_pieces()) return out;   // not known (checking, no metadata)
        const std::vector<lt::download_priority_t> prio = h.get_file_priorities();
        // libtorrent's file index -> files()'s (which leaves out padding).
        std::vector<int> shown((size_t)fs.num_files(), -1);
        int n = 0;
        for (lt::file_index_t i : fs.file_range())
            if (!fs.pad_file_at(i)) shown[(size_t)static_cast<int>(i)] = n++;
        for (lt::piece_index_t p(0); p < fs.end_piece(); ++p) {
            Piece piece;
            piece.index = static_cast<int>(p);
            piece.have = st.pieces[p];
            bool wanted = false;
            for (const lt::file_slice& s : fs.map_block(p, 0, fs.piece_size(p))) {
                const size_t f = (size_t)static_cast<int>(s.file_index);
                const bool pad = fs.pad_file_at(s.file_index);
                piece.slices.push_back({pad ? -1 : shown[f], (long long)s.offset, (long long)s.size});
                if (pad) continue;
                if (f < prio.size() && prio[f] != lt::dont_download) wanted = true;
                else piece.shared = true;
            }
            if (wanted) out.push_back(std::move(piece));
        }
        return out;
    }

    bool pieceMatches(const std::string& id, int piece, const std::string& data) const override {
        lt::torrent_handle h = handle(id);
        if (!h.is_valid()) return false;
        auto ti = h.torrent_file();
        if (!ti || !ti->info_hashes().has_v1() || piece < 0 || piece >= ti->num_pieces()) return false;
        const lt::piece_index_t p(piece);
        if ((long long)data.size() != ti->piece_size(p)) return false;
        return lt::hasher(data.data(), (int)data.size()).final() == ti->hash_for_piece(p);
    }

private:
    struct Item {
        lt::torrent_handle handle;
        std::string resumeFile;
        bool pauseOnInfo = false;   // a paused magnet: stop once the file list is in
        bool userPaused = false;
        bool finished = false;      // every wanted piece arrived: paused for good
        bool saved = false;         // resume data written since remove() asked
        std::vector<std::string> webSeeds;   // as the torrent came (see add)
    };

    lt::torrent_handle handle(const std::string& id) const {
        std::lock_guard<std::mutex> l(m_);
        auto it = torrents_.find(id);
        return it == torrents_.end() ? lt::torrent_handle() : it->second.handle;
    }
    Item* itemFor(const lt::torrent_handle& h) {
        for (auto& [id, t] : torrents_) if (t.handle == h) return &t;
        return nullptr;
    }

    void alertLoop() {
        while (!stop_) {
            session_->wait_for_alert(std::chrono::milliseconds(250));
            std::vector<lt::alert*> alerts;
            session_->pop_alerts(&alerts);
            for (lt::alert* a : alerts) handle(a);
        }
    }

    void handle(lt::alert* a) {
        if (auto* fin = lt::alert_cast<lt::torrent_finished_alert>(a)) {
            // No seeding: stop sharing now; the queue installs and removes it.
            fin->handle.unset_flags(lt::torrent_flags::auto_managed);
            fin->handle.pause();
            std::lock_guard<std::mutex> l(m_);
            if (Item* t = itemFor(fin->handle)) t->finished = true;
            return;
        }
        if (auto* meta = lt::alert_cast<lt::metadata_received_alert>(a)) {
            bool stopNow = false;
            {
                std::lock_guard<std::mutex> l(m_);
                if (Item* t = itemFor(meta->handle)) { stopNow = t->pauseOnInfo; t->pauseOnInfo = false; }
            }
            if (stopNow) {
                meta->handle.unset_flags(lt::torrent_flags::auto_managed);
                meta->handle.pause();
            }
            return;
        }
        if (auto* rd = lt::alert_cast<lt::save_resume_data_alert>(a)) {
            std::string path;
            {
                std::lock_guard<std::mutex> l(m_);
                if (Item* t = itemFor(rd->handle)) path = t->resumeFile;
            }
            if (!path.empty()) writeFileAtomic(path, lt::write_resume_data_buf(rd->params));
            if (pendingResume_ > 0) --pendingResume_;
            {
                std::lock_guard<std::mutex> l(m_);
                if (Item* t = itemFor(rd->handle)) t->saved = true;
            }
            savedCv_.notify_all();
            return;
        }
        if (auto* bad = lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
            if (pendingResume_ > 0) --pendingResume_;
            {
                std::lock_guard<std::mutex> l(m_);
                if (Item* t = itemFor(bad->handle)) t->saved = true;   // nothing to wait for
            }
            savedCv_.notify_all();
        }
    }

    Settings settings_;
    int port_ = 0;
    std::unique_ptr<lt::session> session_;
    mutable std::mutex m_;
    std::condition_variable savedCv_;
    std::map<std::string, Item> torrents_;
    std::atomic<int> pendingResume_{0};
    std::atomic<bool> stop_{false};
    std::thread alerts_;
};
}  // namespace

std::unique_ptr<Engine> MakeLibtorrentEngine(const Settings& settings) {
    return std::make_unique<LibtorrentEngine>(settings);
}

}  // namespace Torrent

#endif  // PLUNDER_TORRENT
