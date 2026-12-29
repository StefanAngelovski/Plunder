// Download manager tests: resumable HTTP downloads, the install step and the queue.
// Built and run by tests/run.sh from the repo root.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#include "net/Http.h"
#include "downloads/Installer.h"
#include "downloads/DownloadQueue.h"
#include "downloads/GameParts.h"
#include "net/FuckingFast.h"
#include "net/SiteCheck.h"
#include "utils/include/Archive.h"
#include "app/libraryScreen/LibraryModel.h"
#include "torrent/Engine.h"

#include <atomic>
#include <filesystem>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <optional>
#include <mutex>
#include <set>

namespace {
int g_failures = 0, g_checks = 0;

void check(bool ok, const std::string& what, const std::string& detail = "") {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("  FAIL %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
}
void checkEq(const std::string& actual, const std::string& expected, const std::string& what) {
    check(actual == expected, what, "expected \"" + expected + "\", got \"" + actual + "\"");
}
void checkNum(long long actual, long long expected, const std::string& what) {
    check(actual == expected, what, "expected " + std::to_string(expected) + ", got " + std::to_string(actual));
}

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
void writeFile(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << data;
}
bool exists(const std::string& path) { struct stat st{}; return stat(path.c_str(), &st) == 0; }
long long fileSize(const std::string& path) { struct stat st{}; return stat(path.c_str(), &st) == 0 ? (long long)st.st_size : -1; }

// A fresh, empty folder for one test.
std::string tempDir(const std::string& name) {
    static std::string root = [] {
        char tmpl[] = "/tmp/plunder-dltests-XXXXXX";
        return std::string(mkdtemp(tmpl));
    }();
    std::string dir = root + "/" + name;
    mkdir(dir.c_str(), 0755);
    return dir;
}

std::string pattern(size_t n, int seed) {
    std::string s(n, '\0');
    for (size_t i = 0; i < n; ++i) s[i] = (char)((i * 31 + seed) & 0xff);
    return s;
}

// python3's http.server answers every request with the whole file (no Range support),
// like a download server that can't resume.
struct NoRangeServer {
    int port = 0;
    std::string dir;
    explicit NoRangeServer(const std::string& d) : dir(d) {
        port = 18000 + (int)(getpid() % 1000);
        std::string cmd = "python3 -m http.server " + std::to_string(port) + " --bind 127.0.0.1 --directory '" + dir +
                          "' >/dev/null 2>&1 & echo $! > '" + dir + "/server.pid'";
        if (std::system(cmd.c_str()) != 0) std::printf("  (could not start python3 http.server)\n");
        for (int i = 0; i < 50; ++i) {   // wait until it answers
            Http::Request r;
            r.url = url("server.pid");
            if (Http::Fetch(r).ok) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    ~NoRangeServer() { if (std::system(("kill $(cat '" + dir + "/server.pid')").c_str()) != 0) {} }
    std::string url(const std::string& file) const { return "http://127.0.0.1:" + std::to_string(port) + "/" + file; }
};

void testResume() {
    std::printf("http: resume\n");
    std::string dir = tempDir("resume");
    std::string src = pattern(1000000, 7);
    writeFile(dir + "/src.bin", src);

    {   // resume_appends_to_partial_file
        writeFile(dir + "/out.part", src.substr(0, 400000));
        Http::Request r;
        r.url = "file://" + dir + "/src.bin";
        r.resume = true;
        long long firstReceived = -1;
        Http::Result res = Http::Download(r, dir + "/out.part", [&](long long now, long long) {
            if (firstReceived < 0 && now > 0) firstReceived = now;
            return true;
        });
        check(res == Http::Result::Ok, "resume: download ok");
        check(readFile(dir + "/out.part") == src, "resume: file equals source");
        check(firstReceived >= 400000, "resume: progress counts the part already there", std::to_string(firstReceived));
    }
    {   // resume_restarts_when_server_sends_whole_file
        NoRangeServer server(dir);
        writeFile(dir + "/out2.part", pattern(400000, 99));   // not the start of src: must be thrown away
        Http::Request r;
        r.url = server.url("src.bin");
        r.resume = true;
        long status = 0;
        Http::Result res = Http::Download(r, dir + "/out2.part", nullptr, nullptr, &status);
        check(res == Http::Result::Ok, "no range: download ok");
        checkNum(fileSize(dir + "/out2.part"), 1000000, "no range: whole file, not appended");
        check(readFile(dir + "/out2.part") == src, "no range: file equals source");
        checkNum(status, 200, "no range: http status reported");
    }
    {   // failed_resume_keeps_partial_file
        writeFile(dir + "/out3.part", "0123456789");
        Http::Request r;
        r.url = "file://" + dir + "/missing.bin";
        r.resume = true;
        Http::Result res = Http::Download(r, dir + "/out3.part");
        check(res == Http::Result::Failed, "missing: failed");
        checkNum(fileSize(dir + "/out3.part"), 10, "missing: partial file kept");
    }
    {   // without resume a failure still leaves no file (unchanged behaviour)
        writeFile(dir + "/out4.bin", "0123456789");
        Http::Request r;
        r.url = "file://" + dir + "/missing.bin";
        Http::Download(r, dir + "/out4.bin");
        check(!exists(dir + "/out4.bin"), "no resume: failed download removed");
    }
}
void copyFile(const std::string& from, const std::string& to) { writeFile(to, readFile(from)); }

void testInstall() {
    std::printf("install\n");
    const std::string zip = readFile("tests/fixtures/downloads/game.zip");
    {   // install_moves_plain_file
        std::string dir = tempDir("install_plain"), rom = tempDir("install_plain/roms");
        writeFile(dir + "/a.gba", "rom");
        Downloads::InstallResult r = Downloads::Install(dir + "/a.gba", rom, "GBA", dir + "/x");
        check(r.ok, "plain: ok", r.text);
        check(exists(rom + "/a.gba"), "plain: in the ROM folder");
        check(!exists(dir + "/a.gba"), "plain: source gone");
        checkEq(r.text.substr(0, 9), "Saved to ", "plain: text");
        checkEq(r.finalPath, rom + "/a.gba", "plain: final path");
        check(r.files == std::vector<std::string>{rom + "/a.gba"}, "plain: installed files");
    }
    {   // a console that keeps zips gets the zip as-is
        std::string dir = tempDir("install_keepzip"), rom = tempDir("install_keepzip/roms");
        writeFile(dir + "/game.zip", zip);
        Downloads::InstallResult r = Downloads::Install(dir + "/game.zip", rom, "GBA", dir + "/x");
        check(r.ok && exists(rom + "/game.zip"), "keep zip: zip moved", r.text);
    }
    {   // install_extracts_and_skips_site_extra
        std::string dir = tempDir("install_extract"), rom = tempDir("install_extract/roms");
        writeFile(dir + "/game.zip", zip);
        Downloads::InstallResult r = Downloads::Install(dir + "/game.zip", rom, "PS", dir + "/extract");
        check(r.ok, "extract: ok", r.text);
        check(exists(rom + "/Game (USA).gba"), "extract: game file in the ROM folder");
        check(!exists(rom + "/Vimm's Lair.txt"), "extract: site extra skipped");
        check(!exists(rom + "/game.zip") && !exists(dir + "/game.zip"), "extract: zip removed");
        check(!exists(dir + "/extract"), "extract: temp folder removed");
        checkEq(r.text.substr(0, 13), "Extracted to ", "extract: text");
        check(r.files == std::vector<std::string>{rom + "/Game (USA).gba"}, "extract: installed files (no site extra)");
    }
    {   // a broken archive is kept as a zip
        std::string dir = tempDir("install_broken"), rom = tempDir("install_broken/roms");
        writeFile(dir + "/bad.zip", "not a zip");
        Downloads::InstallResult r = Downloads::Install(dir + "/bad.zip", rom, "PS", dir + "/extract");
        check(r.ok && exists(rom + "/bad.zip"), "broken: zip kept", r.text);
        check(r.text.find("(zip kept)") != std::string::npos, "broken: says so", r.text);
    }
    {   // two_installs_use_separate_temp_folders
        std::string dir = tempDir("install_two"), rom = tempDir("install_two/roms");
        writeFile(dir + "/a.zip", zip);
        writeFile(dir + "/b.zip", zip);
        Downloads::InstallResult ra, rb;
        std::thread ta([&] { ra = Downloads::Install(dir + "/a.zip", rom, "PS", dir + "/t1"); });
        std::thread tb([&] { rb = Downloads::Install(dir + "/b.zip", rom, "PS", dir + "/t2"); });
        ta.join();
        tb.join();
        check(ra.ok && rb.ok, "two: both ok", ra.text + " | " + rb.text);
        check(!exists(dir + "/t1") && !exists(dir + "/t2"), "two: temp folders removed");
        check(exists(rom + "/Game (USA).gba"), "two: game in the ROM folder");
    }
    // is_archive_name
    check(Downloads::IsArchiveName("A.ZIP") && Downloads::IsArchiveName("a.7z") && Downloads::IsArchiveName("a.rar"), "archive names");
    check(!Downloads::IsArchiveName("a.gba") && !Downloads::IsArchiveName("a.iso") && !Downloads::IsArchiveName("7z"), "not archive names");
}

std::string sha256Of(const std::string& path) {
    FILE* p = popen(("sha256sum '" + path + "'").c_str(), "r");
    char buf[65] = {0};
    if (p) { if (std::fread(buf, 1, 64, p) != 64) buf[0] = 0; pclose(p); }
    return buf;
}

void testInstallSet() {
    using Sets = std::vector<std::vector<std::string>>;
    check(Downloads::ArchiveSets({"a/G.part2.rar", "a/G.part10.rar", "a/G.part1.rar", "a/Changed.rar", "a/x.bin"}) ==
              Sets{{"a/G.part1.rar", "a/G.part2.rar", "a/G.part10.rar"}, {"a/Changed.rar"}},
          "sets: grouped and ordered");
    check(Downloads::ArchiveSets({"a/Z.zip", "a/G.part01.rar", "a/G.part02.rar"}) ==
              Sets{{"a/G.part01.rar", "a/G.part02.rar"}, {"a/Z.zip"}},
          "sets: leading zeros, multi-volume first");
    // The changed-setup archive goes last even where name order would put it first.
    check(Downloads::ArchiveSets({"a/B.zip", "a/A_Changed_Setup_Files_Only.rar", "a/0_changed_setup.7z", "a/G.part1.rar", "a/C.rar"}) ==
              Sets{{"a/G.part1.rar"}, {"a/B.zip"}, {"a/C.rar"}, {"a/0_changed_setup.7z"}, {"a/A_Changed_Setup_Files_Only.rar"}},
          "sets: Changed_Setup archives last");
    checkEq(Downloads::FolderNameFor("Theos: Cities Of Myth"), "Theos - Cities Of Myth", "folder name colon");
    checkEq(Downloads::FolderNameFor("A/B?"), "AB", "folder name illegal chars");
    checkEq(Downloads::FolderNameFor("??"), "Game", "folder name never empty");

    const std::string fix = "tests/fixtures/downloads/rar4-volumes/";
    const std::vector<std::string> names = {"Game_--_fitgirl-repacks.site_--_.part1.rar", "Game_--_fitgirl-repacks.site_--_.part2.rar",
                                            "Game_--_fitgirl-repacks.site_--_.part3.rar", "Changed_Setup_Files_Only.rar"};
    auto setup = [&](const std::string& dir, std::vector<std::string>& files) {
        mkdir((dir + "/rom").c_str(), 0755);
        files.clear();
        // given in a shuffled order on purpose
        for (int i : {3, 1, 0, 2}) {
            copyFile(fix + names[i], dir + "/" + names[i]);
            files.push_back(dir + "/" + names[i]);
        }
        writeFile(dir + "/notes.txt", "hello");
        files.push_back(dir + "/notes.txt");
    };
    {
        std::string dir = tempDir("set-ok");
        std::vector<std::string> files;
        setup(dir, files);
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp");
        check(r.ok, "set: ok", r.text);
        checkEq(r.text, "Unpacked to " + dir + "/rom/Game", "set: text");
        check(r.files == std::vector<std::string>{dir + "/rom/Game"}, "set: files");
        checkEq(sha256Of(dir + "/rom/Game/fg-01.bin"), "233475251f06081f915995e6f84cb65f271d4d396d1753d4bd018f6590a86f20", "set: fg-01.bin");
        checkEq(sha256Of(dir + "/rom/Game/setup.exe"), "9bbe89a8a9bca8b2653c1f9f8a5372c85dd2c7a253bda39e6eb438fb374bb352", "set: changed setup.exe wins");
        check(exists(dir + "/rom/Game/notes.txt"), "set: non-archive moved in");
        for (auto& f : files) check(!exists(f), "set: source gone", f);
        check(!exists(dir + "/tmp"), "set: temp removed");
    }
    {
        std::string dir = tempDir("set-replace");
        std::vector<std::string> files;
        setup(dir, files);
        mkdir((dir + "/rom/Game").c_str(), 0755);
        writeFile(dir + "/rom/Game/old.txt", "old");
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp");
        check(r.ok && !exists(dir + "/rom/Game/old.txt") && exists(dir + "/rom/Game/setup.exe"), "set: replaces existing folder", r.text);
    }
    {   // a failing move leaves the old folder alone
        std::string dir = tempDir("set-keep");
        std::vector<std::string> files;
        setup(dir, files);
        mkdir((dir + "/rom/Game").c_str(), 0755);
        writeFile(dir + "/rom/Game/old.txt", "old");
        Downloads::g_moveHook = [](const std::string&, const std::string&) { return false; };
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp");
        Downloads::g_moveHook = nullptr;
        check(!r.ok, "set keep: fails");
        checkEq(readFile(dir + "/rom/Game/old.txt"), "old", "set keep: old folder survives");
        check(!exists(dir + "/rom/Game.old") && !exists(dir + "/rom/Game/setup.exe"), "set keep: no leftovers");
        for (auto& f : files) check(exists(f), "set keep: source kept", f);
    }
    {   // the existing folder can't be set aside (its ".old" name is too long): it survives a failed move
        std::string dir = tempDir("set-noaside");
        std::vector<std::string> files;
        setup(dir, files);
        const std::string folder(252, 'g');   // fits; folder + ".old" doesn't (NAME_MAX 255)
        mkdir((dir + "/rom/" + folder).c_str(), 0755);
        writeFile(dir + "/rom/" + folder + "/old.txt", "old");
        auto r = Downloads::InstallSet(files, dir + "/rom", folder, dir + "/tmp");
        check(!r.ok, "set noaside: fails", r.text);
        checkEq(readFile(dir + "/rom/" + folder + "/old.txt"), "old", "set noaside: existing folder kept");
        for (auto& f : files) check(exists(f), "set noaside: source kept", f);
    }
    {   // unpack progress: grows to the archives' total
        std::string dir = tempDir("set-progress");
        std::vector<std::string> files;
        setup(dir, files);
        long long archives = 0;
        for (auto& f : files) if (Downloads::IsArchiveName(f)) archives += fileSize(f);
        std::vector<std::pair<long long, long long>> seen;
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp",
                                       [&](long long done, long long total) { seen.push_back({done, total}); });
        check(r.ok, "set progress: ok", r.text);
        check(!seen.empty(), "set progress: reported");
        bool ordered = true;
        for (size_t i = 0; i < seen.size(); ++i) {
            ordered &= seen[i].second == archives && seen[i].first <= seen[i].second;
            if (i) ordered &= seen[i].first >= seen[i - 1].first;
        }
        check(ordered, "set progress: grows, within the archives' total");
        if (!seen.empty()) checkNum(seen.back().first, archives, "set progress: ends at the total");
    }
    {   // hard links in an archive are skipped (they could point anywhere)
        std::string dir = tempDir("hardlink");
        mkdir((dir + "/src").c_str(), 0755);
        writeFile(dir + "/src/real.txt", "real");
        int made = std::system(("cd '" + dir + "/src' && ln real.txt link.txt && tar cf ../links.tar real.txt link.txt").c_str());
        check(made == 0, "hardlink: tar made");
        std::string error;
        check(Archive::ExtractVolumes({dir + "/links.tar"}, dir + "/out", &error), "hardlink: extracts", error);
        checkEq(readFile(dir + "/out/real.txt"), "real", "hardlink: the file");
        check(!exists(dir + "/out/link.txt"), "hardlink: the link skipped");
    }
    {   // the folder move across filesystems (forced copy)
        std::string dir = tempDir("move-copy");
        mkdir((dir + "/src").c_str(), 0755);
        mkdir((dir + "/src/sub").c_str(), 0755);
        writeFile(dir + "/src/a.txt", "aaa");
        writeFile(dir + "/src/empty", "");
        writeFile(dir + "/src/sub/b.txt", "bbb");
        check(Downloads::MoveFile(dir + "/src", dir + "/dst", true), "move copy: ok");
        checkEq(readFile(dir + "/dst/a.txt"), "aaa", "move copy: file");
        checkEq(readFile(dir + "/dst/sub/b.txt"), "bbb", "move copy: nested file");
        check(exists(dir + "/dst/empty") && fileSize(dir + "/dst/empty") == 0, "move copy: empty file");
        check(!exists(dir + "/src"), "move copy: source gone");
        check(!Downloads::MoveFile(dir + "/nothere", dir + "/dst2", true) && !exists(dir + "/dst2"), "move copy: missing source fails cleanly");
    }
    {   // an empty non-archive file doesn't fail the install
        std::string dir = tempDir("set-empty");
        std::vector<std::string> files;
        setup(dir, files);
        writeFile(dir + "/empty.txt", "");
        files.push_back(dir + "/empty.txt");
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp");
        check(r.ok && exists(dir + "/rom/Game/empty.txt"), "set empty: ok", r.text);
    }
    {
        std::string dir = tempDir("set-bad");
        std::vector<std::string> files;
        setup(dir, files);
        writeFile(dir + "/" + names[2], "0123456789");
        auto r = Downloads::InstallSet(files, dir + "/rom", "Game", dir + "/tmp");
        check(!r.ok, "set bad: fails");
        check(r.text.find("Couldn't unpack") == 0, "set bad: says why", r.text);
        for (auto& f : files) check(exists(f), "set bad: source kept", f);
        check(!exists(dir + "/rom/Game"), "set bad: nothing in the ROM folder");
        check(!exists(dir + "/tmp"), "set bad: temp removed");
    }
}

// ---- the queue, with a fake network ----
using Downloads::State;

// Serves files by URL into the .part path (continuing what's there), can hold a
// transfer halfway until released, and can fail on purpose.
struct FakeNet {
    std::mutex m;
    std::condition_variable cv;
    std::map<std::string, std::string> files;               // url -> content
    std::map<std::string, long long> sizes;                 // url -> HEAD size override
    bool hold = false;                                      // stop transfers halfway until released
    int holding = 0;                                        // transfers waiting halfway
    std::vector<std::string> calls;                         // urls, in order
    std::vector<long long> startSizes;                      // .part size when each transfer started
    std::deque<std::pair<Http::Result, long>> failures;     // next transfers fail like this
    std::map<int, long> failOnCall;                         // call number (1-based) -> HTTP status, before any data
    std::map<int, long> failHalfwayOnCall;                  // call number -> HTTP status, after writing half
    std::vector<int> sleeps;
    long long freeBytes = -1;
    std::function<bool(Downloads::Entry&, bool&)> refresh;
    // installSet fake: records each call; fails the first `setFailures` calls.
    std::vector<std::vector<std::string>> setFiles;
    std::vector<std::string> setFolders;
    int setFailures = 0;
    bool holdSet = false;          // installSet waits until released (releaseSet)
    bool holdStop = false;         // a stopped transfer takes until releaseStop to return (a slow card)
    bool setHolding = false;       // installSet is waiting
    int sizeCalls = 0;             // remoteSize calls
    std::vector<std::string> ranges;   // fetchRange calls: "url offset+length"
    int installCalls = 0;   // the single-file install hook

    void release() { { std::lock_guard<std::mutex> l(m); hold = false; } cv.notify_all(); }
    void releaseSet() { { std::lock_guard<std::mutex> l(m); holdSet = false; } cv.notify_all(); }
    void releaseStop() { { std::lock_guard<std::mutex> l(m); holdStop = false; } cv.notify_all(); }
    bool setHoldingNow() { std::lock_guard<std::mutex> l(m); return setHolding; }
    int holdingNow() { std::lock_guard<std::mutex> l(m); return holding; }
    std::vector<std::string> callList() { std::lock_guard<std::mutex> l(m); return calls; }

    Downloads::Hooks hooks(const std::string& romDir) {
        Downloads::Hooks h;
        h.transfer = [this](const Downloads::Part& part, const std::string& path,
                            const std::function<bool(long long, long long)>& progress, long* status, std::string* error) {
            std::string content;
            {
                std::lock_guard<std::mutex> l(m);
                calls.push_back(part.url);
                startSizes.push_back(fileSize(path) < 0 ? 0 : fileSize(path));
                const int callNo = (int)calls.size();
                if (failOnCall.count(callNo)) { *status = failOnCall[callNo]; return Http::Result::Failed; }
                if (failHalfwayOnCall.count(callNo)) {
                    *status = failHalfwayOnCall[callNo];
                    std::string c = files[part.url];
                    std::ofstream out(path, std::ios::binary | std::ios::app);
                    out.write(c.data(), (std::streamsize)(c.size() / 2));
                    return Http::Result::Failed;
                }
                if (!failures.empty()) {
                    auto f = failures.front();
                    failures.pop_front();
                    *status = f.second;
                    if (error) *error = "fake failure";
                    return f.first;
                }
                content = files[part.url];
            }
            *status = 200;
            long long have = std::max(0LL, fileSize(path));
            std::ofstream out(path, std::ios::binary | std::ios::app);
            const long long total = (long long)content.size();
            const long long half = total / 2;
            while (have < total) {
                long long chunk = std::min<long long>(total - have, std::max<long long>(1, total / 8));
                if (have < half && have + chunk > half) chunk = half - have;
                out.write(content.data() + have, chunk);
                out.flush();
                have += chunk;
                if (!progress(have, total)) return Http::Result::Canceled;
                if (have == half) {
                    std::unique_lock<std::mutex> l(m);
                    if (hold) {
                        ++holding;
                        while (hold) {
                            l.unlock();
                            bool go = progress(have, total);
                            l.lock();
                            if (!go) {
                                --holding;
                                cv.wait(l, [this] { return !holdStop; });
                                return Http::Result::Canceled;
                            }
                            cv.wait_for(l, std::chrono::milliseconds(10));
                        }
                        --holding;
                    }
                }
            }
            return Http::Result::Ok;
        };
        h.refreshLinks = [this](Downloads::Entry& e, bool& needsCheck) { return refresh ? refresh(e, needsCheck) : false; };
        h.romDir = [romDir](const std::string& console) { return console == "NONE" ? std::string() : romDir; };
        h.freeBytes = [this](const std::string&) { return freeBytes; };
        h.remoteSize = [this](const Downloads::Part& p) {
            std::lock_guard<std::mutex> l(m);
            ++sizeCalls;
            if (sizes.count(p.url)) return sizes[p.url];
            return files.count(p.url) ? (long long)files[p.url].size() : -1LL;
        };
        h.fetchRange = [this](const std::string& url, long long offset, long long length, const std::string&, std::string& out) {
            std::lock_guard<std::mutex> l(m);
            ranges.push_back(url + " " + std::to_string(offset) + "+" + std::to_string(length));
            auto f = files.find(url);
            if (f == files.end() || offset < 0 || offset + length > (long long)f->second.size()) return false;
            out = f->second.substr((size_t)offset, (size_t)length);
            return true;
        };
        h.torrentStallMs = 300;
        h.install = [this](const std::string& file, const std::string& romDir, const std::string& consoleId,
                           const std::string& tempDir) {
            { std::lock_guard<std::mutex> l(m); ++installCalls; }
            return Downloads::Install(file, romDir, consoleId, tempDir);
        };
        h.installSet = [this](const std::vector<std::string>& files, const std::string& romDir, const std::string& folder,
                              const std::string&, const std::function<void(long long, long long)>& progress) {
            Downloads::InstallResult r;
            if (progress) { progress(25, 100); progress(50, 100); }
            std::unique_lock<std::mutex> l(m);
            setFiles.push_back(files);
            setFolders.push_back(folder);
            if (holdSet) {
                setHolding = true;
                cv.wait(l, [this] { return !holdSet; });
                setHolding = false;
            }
            if (setFailures > 0) { --setFailures; r.text = "Couldn't unpack (fake)"; return r; }
            mkdir((romDir + "/" + folder).c_str(), 0755);
            writeFile(romDir + "/" + folder + "/setup.exe", "MZ");
            for (const auto& f : files) std::remove(f.c_str());
            r.ok = true;
            r.text = "Unpacked to " + folder;
            r.files = {romDir + "/" + folder};
            return r;
        };
        h.sleepMs = [this](int ms) { std::lock_guard<std::mutex> l(m); sleeps.push_back(ms); };
        return h;
    }
};

Downloads::Entry game(const std::string& name, const std::vector<std::string>& urls, const std::string& console = "GBA") {
    Downloads::Entry e;
    e.title = name;
    e.site = "test";
    e.gameUrl = "https://example.org/" + name;
    e.consoleId = console;
    e.consoleName = console;
    for (const auto& u : urls) e.parts.push_back({u, u.substr(u.find_last_of('/') + 1)});
    return e;
}

std::optional<Downloads::Entry> entry(const Downloads::Queue& q, int id) {
    for (const auto& e : q.snapshot()) if (e.id == id) return e;
    return std::nullopt;
}
State stateOf(const Downloads::Queue& q, int id) {
    auto e = entry(q, id);
    return e ? e->state : State::Canceled;
}
// Polls until `pred` holds (or 5 s pass).
bool waitFor(const std::function<bool()>& pred) {
    for (int i = 0; i < 500; ++i) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}
int idOf(const Downloads::Queue& q, const std::string& title) {
    for (const auto& e : q.snapshot()) if (e.title == title) return e.id;
    return -1;
}
std::string stateName(State s) {
    const char* names[] = {"Queued", "Downloading", "Paused", "Finishing", "Done", "Failed", "Canceled", "NeedsCheck"};
    return names[(int)s];
}
void checkState(const Downloads::Queue& q, int id, State want, const std::string& what) {
    auto e = entry(q, id);
    check(e && e->state == want, what, "expected " + stateName(want) + ", got " + (e ? stateName(e->state) + " (" + e->status + ")" : "no entry"));
}

void testQueue() {
    std::printf("queue\n");
    const std::string big = pattern(80000, 3);

    {   // downloads_one_game_into_rom_folder
        std::string rom = tempDir("q_one");
        FakeNet net;
        net.files["u/a.gba"] = big;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        check(q.add(game("A", {"u/a.gba"})) == Downloads::Queue::AddResult::Added, "one: added");
        int id = idOf(q, "A");
        check(q.waitIdle(5000), "one: finishes");
        checkState(q, id, State::Done, "one: done");
        check(readFile(rom + "/a.gba") == big, "one: file in the ROM folder");
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(id)), "one: work folder removed");
        check(!exists(rom + "/.plunder-downloads"), "one: no empty .plunder-downloads left in the ROM folder");
        auto titles = q.takeFinishedTitles();
        check(titles.size() == 1 && titles[0] == "A", "one: finished title for the toast");
        check(q.takeFinishedTitles().empty(), "one: title given once");
        auto e = entry(q, id);
        check(e && e->status.rfind("Saved to ", 0) == 0, "one: status says where", e ? e->status : "");
    }
    {   // adding_the_same_game_twice
        std::string rom = tempDir("q_twice");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        check(q.add(game("A", {"u/a.gba"})) == Downloads::Queue::AddResult::AlreadyThere, "twice: already there");
        checkNum((long long)q.snapshot().size(), 1, "twice: one entry");
        check(q.forGame("https://example.org/A").has_value(), "twice: forGame finds it");
        net.release();
        q.waitIdle(5000);
    }
    {   // two_slots_run_two_at_once (and one slot runs one)
        for (int slots : {2, 1}) {
            std::string rom = tempDir("q_slots" + std::to_string(slots));
            FakeNet net;
            net.files["u/a.gba"] = big; net.files["u/b.gba"] = big; net.files["u/c.gba"] = big;
            net.hold = true;
            Downloads::Queue q(net.hooks(rom), rom + "/queue.json", slots);
            q.add(game("A", {"u/a.gba"})); q.add(game("B", {"u/b.gba"})); q.add(game("C", {"u/c.gba"}));
            check(waitFor([&] { return net.holdingNow() == slots; }), "slots: transfers started");
            int downloading = 0, queued = 0;
            for (const auto& e : q.snapshot()) { downloading += e.state == State::Downloading; queued += e.state == State::Queued; }
            checkNum(downloading, slots, "slots " + std::to_string(slots) + ": downloading");
            checkNum(queued, 3 - slots, "slots " + std::to_string(slots) + ": queued");
            check(q.summary().active == 3, "slots: summary counts all three");
            net.release();
            check(q.waitIdle(5000), "slots: all finish");
            for (const auto& e : q.snapshot()) check(e.state == State::Done, "slots: " + e.title + " done");
        }
    }
    {   // discs_download_in_order
        std::string rom = tempDir("q_discs");
        FakeNet net;
        net.files["u/d1.bin"] = big; net.files["u/d2.bin"] = big; net.files["u/d3.bin"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("FF", {"u/d1.bin", "u/d2.bin", "u/d3.bin"}, "PS"));
        int id = idOf(q, "FF");
        check(waitFor([&] { return net.holdingNow() == 1; }), "discs: disc 1 started");
        net.release();
        check(waitFor([&] { auto e = entry(q, id); return e && e->currentPart >= 1; }), "discs: on to disc 2");
        q.waitIdle(5000);
        auto calls = net.callList();
        check(calls == std::vector<std::string>({"u/d1.bin", "u/d2.bin", "u/d3.bin"}), "discs: in order");
        auto e = entry(q, id);
        check(e && e->state == State::Done && e->status.rfind("All 3 discs: ", 0) == 0, "discs: done, all 3", e ? e->status : "");
        check(exists(rom + "/d1.bin") && exists(rom + "/d3.bin"), "discs: files installed");
    }
    {   // disc status text while downloading
        std::string rom = tempDir("q_discstatus");
        FakeNet net;
        net.files["u/d1.bin"] = big; net.files["u/d2.bin"] = big;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        net.hold = true;
        q.add(game("Two", {"u/d1.bin", "u/d2.bin"}, "PS"));
        int id = idOf(q, "Two");
        check(waitFor([&] { return net.holdingNow() == 1; }), "disc status: started");
        check(waitFor([&] { auto e = entry(q, id); return e && e->status.rfind("Disc 1 of 2", 0) == 0; }), "disc status: \"Disc 1 of 2\"",
              entry(q, id) ? entry(q, id)->status : "");
        net.release();
        q.waitIdle(5000);
    }
    {   // pause_keeps_partial_and_resume_continues
        std::string rom = tempDir("q_pause");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        check(waitFor([&] { return net.holdingNow() == 1; }), "pause: halfway");
        q.pause(id);
        check(waitFor([&] { return stateOf(q, id) == State::Paused; }), "pause: paused");
        std::string part = rom + "/.plunder-downloads/" + std::to_string(id) + "/a.gba.part";
        checkNum(fileSize(part), 40000, "pause: .part kept");
        net.hold = false;
        q.resume(id);
        check(q.waitIdle(5000), "pause: finishes after resume");
        checkState(q, id, State::Done, "pause: done");
        check(net.startSizes.size() == 2 && net.startSizes[1] == 40000, "pause: resumed from the .part");
        check(readFile(rom + "/a.gba") == big, "pause: file complete and right");
    }
    {   // pausing shows at once, before the transfer has stopped
        std::string rom = tempDir("q_pausing");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        net.holdStop = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        check(waitFor([&] { return net.holdingNow() == 1; }), "pausing: halfway");
        q.pause(id);
        auto e = entry(q, id);
        check(e && e->state == State::Downloading && Downloads::ProgressLine(*e) == "Pausing\xE2\x80\xA6", "pausing: says so right away",
              e ? Downloads::ProgressLine(*e) : "");
        net.releaseStop();
        check(waitFor([&] { return stateOf(q, id) == State::Paused; }), "pausing: then paused");
        e = entry(q, id);
        check(e && Downloads::ProgressLine(*e).find("Pausing") == std::string::npos, "pausing: no longer once paused");
        net.release();
        q.cancel(id);
        q.waitIdle(5000);
    }
    {   // pause all: a queued one is paused at once, a downloading one says Pausing first
        std::string rom = tempDir("q_pauseall");
        FakeNet net;
        net.files["u/a.gba"] = big; net.files["u/b.gba"] = big;
        net.hold = true;
        net.holdStop = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(game("A", {"u/a.gba"})); q.add(game("B", {"u/b.gba"}));
        int a = idOf(q, "A"), b = idOf(q, "B");
        check(waitFor([&] { return net.holdingNow() == 1; }), "pause all: A halfway");
        q.pauseAll();
        auto ea = entry(q, a);
        check(stateOf(q, b) == State::Paused, "pause all: the queued one is paused");
        check(ea && ea->state == State::Downloading && ea->pausing, "pause all: the downloading one is pausing");
        net.releaseStop();
        check(waitFor([&] { return stateOf(q, a) == State::Paused; }), "pause all: then paused");
        check(Downloads::BulkFor(q.snapshot()) == Downloads::BulkAction::ResumeAll, "pause all: Resume all is offered");
        net.release();
        q.cancel(a); q.cancel(b);
        q.waitIdle(5000);
    }
    {   // canceling shows at once, before the transfer has stopped
        std::string rom = tempDir("q_canceling");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        net.holdStop = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        check(waitFor([&] { return net.holdingNow() == 1; }), "canceling: halfway");
        q.cancel(id);
        auto e = entry(q, id);
        check(e && e->state == State::Downloading && Downloads::ProgressLine(*e) == "Canceling\xE2\x80\xA6", "canceling: says so right away",
              e ? Downloads::ProgressLine(*e) : "");
        net.releaseStop();
        check(waitFor([&] { return stateOf(q, id) == State::Canceled; }), "canceling: then canceled");
        net.release();
        q.waitIdle(5000);
    }
    {   // cancel_removes_partial_files
        FakeNet net2;
        net2.files["u/d1.bin"] = big; net2.files["u/d2.bin"] = big; net2.files["u/d3.bin"] = big;
        std::string rom2 = tempDir("q_cancel2");
        Downloads::Queue q2(net2.hooks(rom2), rom2 + "/queue.json", 2);
        net2.hold = true;
        q2.add(game("FF", {"u/d1.bin", "u/d2.bin", "u/d3.bin"}, "PS"));
        int id2 = idOf(q2, "FF");
        check(waitFor([&] { return net2.holdingNow() == 1; }), "cancel: disc 1 halfway");
        net2.release();
        check(waitFor([&] { auto e = entry(q2, id2); return e && e->currentPart >= 1; }), "cancel: on disc 2");
        { std::lock_guard<std::mutex> l(net2.m); net2.hold = true; }
        // disc 2 may already be past halfway; cancel works either way
        q2.cancel(id2);
        check(waitFor([&] { return stateOf(q2, id2) == State::Canceled || stateOf(q2, id2) == State::Done; }), "cancel: stopped");
        if (stateOf(q2, id2) == State::Canceled) {
            check(!exists(rom2 + "/.plunder-downloads/" + std::to_string(id2)), "cancel: work folder removed");
            check(exists(rom2 + "/d1.bin"), "cancel: disc 1 stays installed");
        }
        net2.release();
        q2.waitIdle(5000);
    }
    {   // cancel a queued and a paused entry
        std::string rom = tempDir("q_cancel3");
        FakeNet net;
        net.files["u/a.gba"] = big; net.files["u/b.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(game("A", {"u/a.gba"})); q.add(game("B", {"u/b.gba"}));
        int a = idOf(q, "A"), b = idOf(q, "B");
        check(waitFor([&] { return net.holdingNow() == 1; }), "cancel paused: halfway");
        q.cancel(b);
        checkState(q, b, State::Canceled, "cancel queued: canceled");
        q.pause(a);
        check(waitFor([&] { return stateOf(q, a) == State::Paused; }), "cancel paused: paused");
        q.cancel(a);
        checkState(q, a, State::Canceled, "cancel paused: canceled");
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(a)), "cancel paused: .part removed");
        net.release();
    }
    {   // network_errors_retry_with_backoff
        std::string rom = tempDir("q_retry");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.failures = {{Http::Result::Failed, 0}, {Http::Result::Failed, 503}};
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        check(q.waitIdle(5000), "retry: finishes");
        checkState(q, idOf(q, "A"), State::Done, "retry: done after two failures");
        check(net.sleeps == std::vector<int>({5000, 15000}), "retry: waits 5 s then 15 s");
    }
    {   // gives up after five retries
        std::string rom = tempDir("q_retry2");
        FakeNet net;
        net.files["u/a.gba"] = big;
        for (int i = 0; i < 6; ++i) net.failures.push_back({Http::Result::Failed, i % 2 ? 429 : 0});
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        check(q.waitIdle(5000), "retry2: stops");
        checkState(q, idOf(q, "A"), State::Failed, "retry2: failed");
        check(net.sleeps == std::vector<int>({5000, 15000, 30000, 60000, 120000}), "retry2: backoff 5/15/30/60/120 s");
        checkNum((long long)net.callList().size(), 6, "retry2: six tries");
    }
    {   // expired_link_refreshes_once_then_needs_check
        std::string rom = tempDir("q_refresh");
        FakeNet net;
        net.files["u/new.gba"] = big;
        net.failures = {{Http::Result::Failed, 403}};
        int refreshes = 0;
        net.refresh = [&](Downloads::Entry& e, bool&) { ++refreshes; e.parts = {{"u/new.gba", "a.gba"}}; return true; };
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/old.gba"}));
        check(q.waitIdle(5000), "refresh: finishes");
        checkState(q, idOf(q, "A"), State::Done, "refresh: done with the fresh link");
        checkNum(refreshes, 1, "refresh: once");
        auto calls = net.callList();
        check(calls.size() == 2 && calls[1] == "u/new.gba", "refresh: retried with the new URL");
        check(exists(rom + "/a.gba"), "refresh: installed");
    }
    {   // the refresh needs Vimm's human check
        std::string rom = tempDir("q_check");
        FakeNet net;
        net.failures = {{Http::Result::Failed, 403}};
        net.refresh = [&](Downloads::Entry&, bool& needsCheck) { needsCheck = true; return false; };
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/old.gba"}));
        check(q.waitIdle(5000), "check: stops");
        checkState(q, idOf(q, "A"), State::NeedsCheck, "check: needs the human check");
    }
    {   // a 403 after a refresh fails with the reason
        std::string rom = tempDir("q_403");
        FakeNet net;
        net.failures = {{Http::Result::Failed, 403}, {Http::Result::Failed, 403}};
        net.refresh = [&](Downloads::Entry&, bool&) { return true; };
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/old.gba"}));
        check(q.waitIdle(5000), "403: stops");
        auto e = entry(q, idOf(q, "A"));
        check(e && e->state == State::Failed && e->status.find("HTTP 403") != std::string::npos, "403: failed with the reason",
              e ? e->status : "");
        check(net.sleeps.empty(), "403: no backoff waits");
    }
    {   // not_enough_space_fails_before_downloading
        std::string rom = tempDir("q_space");
        FakeNet net;
        net.sizes["u/big.zip"] = 4LL << 30;
        net.freeBytes = 6LL << 30;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("Big", {"u/big.zip"}, "PS"));
        check(q.waitIdle(5000), "space: stops");
        auto e = entry(q, idOf(q, "Big"));
        check(e && e->state == State::Failed, "space: failed");
        if (e) checkEq(e->status, "Not enough space (needs 8 GB)", "space: says how much");
        check(net.callList().empty(), "space: nothing downloaded");
        checkEq(Downloads::HumanSize(6871947674LL), "6.4 GB", "human size 6.4 GB");
        checkEq(Downloads::HumanSize(512LL << 20), "512 MB", "human size 512 MB");
        checkEq(Downloads::PeersText(1, 0), "1 peer", "peers: one");
        checkEq(Downloads::PeersText(1, 1), "1 peer", "peers: one of one");
        checkEq(Downloads::PeersText(3, 3), "3 peers", "peers: all known connected");
        checkEq(Downloads::PeersText(1, 9), "1 of 9 peers", "peers: one of many");
        checkEq(Downloads::PeersText(2, 14), "2 of 14 peers", "peers: some of many");
    }
    {   // a plain file only needs its own size
        std::string rom = tempDir("q_space2");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.freeBytes = 100000;   // > 80000, < 2 * 80000
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        check(q.waitIdle(5000), "space2: finishes");
        checkState(q, idOf(q, "A"), State::Done, "space2: enough room for a plain file");
    }
    {   // no_rom_folder_fails_before_downloading
        std::string rom = tempDir("q_norom");
        FakeNet net;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}, "NONE"));
        check(q.waitIdle(5000), "norom: stops");
        checkState(q, idOf(q, "A"), State::Failed, "norom: failed");
        check(net.callList().empty(), "norom: nothing downloaded");
    }
    {   // move_to_top_reorders_queued
        std::string rom = tempDir("q_top");
        FakeNet net;
        net.files["u/a.gba"] = big; net.files["u/b.gba"] = big; net.files["u/c.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(game("A", {"u/a.gba"})); q.add(game("B", {"u/b.gba"})); q.add(game("C", {"u/c.gba"}));
        check(waitFor([&] { return net.holdingNow() == 1; }), "top: A started");
        q.moveToTop(idOf(q, "C"));
        net.release();
        q.waitIdle(5000);
        auto calls = net.callList();
        check(calls == std::vector<std::string>({"u/a.gba", "u/c.gba", "u/b.gba"}), "top: C before B");
    }
    {   // persisted_downloads_come_back_paused
        std::string rom = tempDir("q_persist");
        std::string stateFile = rom + "/queue.json";
        FakeNet net;
        net.files["u/a.gba"] = big; net.files["u/b.gba"] = big; net.files["u/c.gba"] = big;
        int a = 0, b = 0;
        {
            net.hold = true;
            Downloads::Queue q(net.hooks(rom), stateFile, 2);
            q.add(game("A", {"u/a.gba"}));
            q.add(game("B", {"u/b.gba"}));
            q.add(game("C", {"u/c.gba"}));
            a = idOf(q, "A"); b = idOf(q, "B");
            check(waitFor([&] { return net.holdingNow() == 2; }), "persist: two halfway");
            q.cancel(idOf(q, "C"));
        }   // Plunder closes mid-download
        net.hold = false;
        Downloads::Queue q(net.hooks(rom), stateFile, 2);
        q.load();
        auto snap = q.snapshot();
        checkNum((long long)snap.size(), 2, "persist: two unfinished entries back (canceled one dropped)");
        checkState(q, a, State::Paused, "persist: A paused");
        checkState(q, b, State::Paused, "persist: B paused");
        auto ea = entry(q, a);
        check(ea && ea->bytesDone == 40000 && ea->parts.size() == 1 && ea->title == "A", "persist: progress and details kept",
              ea ? std::to_string(ea->bytesDone) : "");
        check(q.add(game("New", {"u/c.gba"})) == Downloads::Queue::AddResult::Added, "persist: new entry after load");
        check(idOf(q, "New") > std::max(a, b), "persist: ids keep counting up");
        q.resumeAll();
        check(q.waitIdle(5000), "persist: resume all finishes");
        checkState(q, a, State::Done, "persist: A done");
        check(readFile(rom + "/a.gba") == big, "persist: A complete and right");
        q.clearFinished();
        check(q.snapshot().empty(), "persist: clear finished");
        Downloads::Queue q3(net.hooks(rom), stateFile, 2);
        q3.load();
        check(q3.snapshot().empty(), "persist: finished entries not restored");
    }
    {   // summary: percent over the active downloads
        std::string rom = tempDir("q_summary");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        checkNum(q.summary().active, 0, "summary: empty");
        q.add(game("A", {"u/a.gba"}));
        check(waitFor([&] { return net.holdingNow() == 1; }), "summary: halfway");
        check(waitFor([&] { return q.summary().percent == 50; }), "summary: 50%", std::to_string(q.summary().percent));
        net.release();
        q.waitIdle(5000);
        checkNum(q.summary().active, 0, "summary: nothing active when done");
    }
}
void testGameParts() {
    std::printf("progress line\n");
    {
        Downloads::Entry e;
        e.parts = {{"u", "a.iso"}};
        e.bytesDone = 1181116006LL;      // 1.1 GB
        e.bytesTotal = 6764573491LL;     // 6.3 GB
        e.bytesPerSecond = 2202009.6;    // 2.1 MB/s -> 5.6 GB left / 2.1 MB/s = ~43 min
        checkEq(Downloads::ProgressLine(e), "1.1 GB of 6.3 GB \xC2\xB7 2.1 MB/s \xC2\xB7 43 min", "progress: sizes, speed, time left");
        e.bytesPerSecond = 0;
        checkEq(Downloads::ProgressLine(e), "1.1 GB of 6.3 GB", "progress: no speed yet");
        e.bytesTotal = 0;
        checkEq(Downloads::ProgressLine(e), "1.1 GB", "progress: size unknown");
        e.parts.push_back({"u2", "b.iso"});
        e.currentPart = 1;
        checkEq(Downloads::ProgressLine(e), "Disc 2 of 2 \xC2\xB7 1.1 GB", "progress: disc");
        e.status = "Retrying in 15 s";
        checkEq(Downloads::ProgressLine(e), "Disc 2 of 2 \xC2\xB7 Retrying in 15 s", "progress: retrying");
        Downloads::Entry f;
        f.parts = {{"u", "a"}};
        f.bytesDone = 0; f.bytesTotal = 100 << 20; f.bytesPerSecond = 1 << 20;   // 100 s
        checkEq(Downloads::ProgressLine(f), "0 B of 100 MB \xC2\xB7 1 MB/s \xC2\xB7 2 min", "progress: minutes round up");
        f.bytesPerSecond = 100 << 20;
        checkEq(Downloads::ProgressLine(f), "0 B of 100 MB \xC2\xB7 100 MB/s \xC2\xB7 1 s", "progress: seconds");
        f.bytesTotal = 20LL << 30; f.bytesPerSecond = 1 << 20;   // 20480 s = 5 h 41.3 min
        checkEq(Downloads::ProgressLine(f), "0 B of 20 GB \xC2\xB7 1 MB/s \xC2\xB7 5 h 42 min", "progress: hours");
    }
    std::printf("notification\n");
    {
        auto mk = [](const std::string& title, State st, long long done, long long total) {
            Downloads::Entry e; e.title = title; e.state = st; e.bytesDone = done; e.bytesTotal = total; return e;
        };
        Downloads::Notice n = Downloads::NoticeFor({mk("Final Fantasy VII", State::Downloading, 45, 100)}, false);
        checkNum(n.active, 1, "notice: one active");
        checkNum(n.percent, 45, "notice: percent");
        checkEq(n.text, "Final Fantasy VII \xC2\xB7 45%", "notice: one game by name");
        n = Downloads::NoticeFor({mk("A", State::Downloading, 10, 100), mk("B", State::Queued, 0, 100), mk("C", State::Paused, 50, 100)}, false);
        checkNum(n.active, 2, "notice: paused ones don't count");
        checkEq(n.text, "2 games \xC2\xB7 5%", "notice: several games");
        n = Downloads::NoticeFor({mk("A", State::Downloading, 10, 0)}, false);
        checkEq(n.text, "A", "notice: size unknown");
        checkNum(n.percent, -1, "notice: percent unknown");
        n = Downloads::NoticeFor({mk("A", State::Done, 100, 100)}, true);
        checkNum(n.active, 0, "notice: nothing active");
        checkEq(n.text, "Downloads finished", "notice: finished after downloading");
        n = Downloads::NoticeFor({mk("A", State::Canceled, 0, 100)}, true);
        checkEq(n.text, "", "notice: nothing to say when all were canceled");
        n = Downloads::NoticeFor({mk("A", State::Done, 100, 100)}, false);
        checkEq(n.text, "", "notice: nothing to say when nothing was going on");
    }
    std::printf("game parts\n");
    GameDetails d;
    d.title = "Final Fantasy VII";
    d.downloadUrl = "https://dl.example.org/files/Final%20Fantasy%20VII%20(Disc%201).zip?token=abc";
    d.moreDownloads = {{"https://dl.example.org/2", "FF7 (Disc 2).zip"}, {"https://dl.example.org/3", "a/b.zip"}, {"https://dl.example.org/4", ".."}};
    auto parts = Downloads::PartsFor(d);
    checkNum((long long)parts.size(), 4, "parts: main + 3 discs");
    if (parts.size() == 4) {
        checkEq(parts[0].fileName, "Final Fantasy VII (Disc 1).zip", "parts: decoded URL name, no query");
        checkEq(parts[1].fileName, "FF7 (Disc 2).zip", "parts: disc name");
        checkEq(parts[2].fileName, "a_b.zip", "parts: no folders");
        checkEq(parts[3].fileName, "part4.bin", "parts: unusable name replaced");
        checkEq(parts[1].url, "https://dl.example.org/2", "parts: disc url");
    }
    d.downloadFileName = "Site Name.7z";
    checkEq(Downloads::PartsFor(d)[0].fileName, "Site Name.7z", "parts: the site's file name wins");
    d.iconUrl = "https://example.org/cover.jpg";
    d.consoleName = "PlayStation (1234)";
    d.mappedFolder = "PS";
    Downloads::Entry e = Downloads::EntryFor(d, "Vimm's Lair", "https://vimm.net/vault/123");
    checkEq(e.title, "Final Fantasy VII", "entry: title");
    checkEq(e.site, "Vimm's Lair", "entry: site");
    checkEq(e.gameUrl, "https://vimm.net/vault/123", "entry: game page");
    checkEq(e.coverUrl, "https://example.org/cover.jpg", "entry: cover");
    checkEq(e.consoleId, "PS", "entry: ROM folder id");
    checkEq(e.consoleName, "PlayStation", "entry: console name without the count");
    checkNum((long long)e.parts.size(), 4, "entry: parts");
    GameDetails empty;
    empty.downloadUrl = "https://example.org/";
    checkEq(Downloads::PartsFor(empty)[0].fileName, "download.bin", "parts: no name at all");
}

void testQueueFixes() {
    std::printf("queue: review fixes\n");
    const std::string big = pattern(80000, 5);
    {   // remove_failed_entry_deletes_work_folder
        std::string rom = tempDir("f_remove");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.failHalfwayOnCall[1] = 404;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        check(q.waitIdle(5000), "remove: stops");
        checkState(q, id, State::Failed, "remove: failed");
        std::string work = rom + "/.plunder-downloads/" + std::to_string(id);
        check(exists(work + "/a.gba.part"), "remove: partial kept for Retry");
        q.remove(id);
        check(!exists(work), "remove: work folder deleted");
        check(!entry(q, id).has_value(), "remove: entry gone");
    }
    {   // clear_finished_deletes_failed_work_folders
        std::string rom = tempDir("f_clear");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.failHalfwayOnCall[1] = 404;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        q.waitIdle(5000);
        q.clearFinished();
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(id)), "clear: failed work folder deleted");
    }
    {   // remove_while_downloading_stops_and_deletes
        std::string rom = tempDir("f_remove2");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int id = idOf(q, "A");
        check(waitFor([&] { return net.holdingNow() == 1; }), "remove active: halfway");
        q.remove(id);
        check(waitFor([&] { return !entry(q, id).has_value(); }), "remove active: entry gone");
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(id)), "remove active: work folder deleted");
        net.release();
    }
    {   // failed_entries_survive_restart_and_retry_resumes
        std::string rom = tempDir("f_persist");
        std::string stateFile = rom + "/queue.json";
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.failHalfwayOnCall[1] = 404;
        int id;
        {
            Downloads::Queue q(net.hooks(rom), stateFile, 2);
            q.add(game("A", {"u/a.gba"}));
            id = idOf(q, "A");
            q.waitIdle(5000);
        }
        Downloads::Queue q(net.hooks(rom), stateFile, 2);
        q.load();
        checkState(q, id, State::Failed, "failed persist: still Failed after restart");
        auto e = entry(q, id);
        check(e && e->status.find("HTTP 404") != std::string::npos, "failed persist: reason kept", e ? e->status : "");
        q.retry(id);
        check(q.waitIdle(5000), "failed persist: retry finishes");
        checkState(q, id, State::Done, "failed persist: done");
        check(net.startSizes.size() == 2 && net.startSizes[1] == 40000, "failed persist: retry resumed from the .part");
        check(readFile(rom + "/a.gba") == big, "failed persist: file right");
    }
    {   // readding_a_failed_game_cleans_the_old_attempt
        std::string rom = tempDir("f_readd");
        FakeNet net;
        net.files["u/a.gba"] = big;
        net.failHalfwayOnCall[1] = 404;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        int first = idOf(q, "A");
        q.waitIdle(5000);
        q.add(game("A", {"u/a.gba"}));
        q.waitIdle(5000);
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(first)), "re-add: old work folder deleted");
        check(readFile(rom + "/a.gba") == big, "re-add: downloaded");
    }
    {   // ids_never_reused_after_restart
        std::string rom = tempDir("f_ids");
        std::string stateFile = rom + "/queue.json";
        FakeNet net;
        net.files["u/a.gba"] = big; net.files["u/b.gba"] = big;
        int a;
        {
            Downloads::Queue q(net.hooks(rom), stateFile, 2);
            q.add(game("A", {"u/a.gba"}));
            a = idOf(q, "A");
            q.waitIdle(5000);   // done: not saved
        }
        Downloads::Queue q(net.hooks(rom), stateFile, 2);
        q.load();
        q.add(game("B", {"u/b.gba"}));
        check(idOf(q, "B") > a, "ids: a new entry never takes an old id");
        q.waitIdle(5000);
    }
    {   // each_disc_may_refresh_its_expired_link
        std::string rom = tempDir("f_discs");
        FakeNet net;
        net.files["u/d1.bin"] = big; net.files["u/d2.bin"] = big; net.files["u/d3.bin"] = big;
        net.failOnCall[1] = 403;   // disc 1's link expired
        net.failOnCall[4] = 403;   // and later disc 3's
        int refreshes = 0;
        net.refresh = [&](Downloads::Entry&, bool&) { ++refreshes; return true; };
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("FF", {"u/d1.bin", "u/d2.bin", "u/d3.bin"}, "PS"));
        int id = idOf(q, "FF");
        check(q.waitIdle(5000), "discs refresh: stops");
        checkState(q, id, State::Done, "discs refresh: all discs done");
        checkNum(refreshes, 2, "discs refresh: refreshed for disc 1 and disc 3");
    }
}

void testUninstall() {
    std::printf("queue: remove an installed game\n");
    const std::string zip = readFile("tests/fixtures/downloads/game.zip");
    const std::string url = "https://example.org/G";
    {   // extracted game: its files go, other games stay
        std::string rom = tempDir("u_extract");
        writeFile(rom + "/Other Game.bin", "keep me");
        FakeNet net;
        net.files["u/game.zip"] = zip;
        net.files["u/d2.bin"] = pattern(1000, 1);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("G", {"u/game.zip", "u/d2.bin"}, "PS"));
        check(q.waitIdle(5000), "uninstall: downloaded");
        check(exists(rom + "/Game (USA).gba") && exists(rom + "/d2.bin"), "uninstall: installed");
        auto g = q.installedGame(url);
        checkNum(g ? (long long)g->files.size() : -1, 2, "uninstall: knows its files");
        std::string message;
        check(q.uninstall(url, message), "uninstall: ok", message);
        check(!exists(rom + "/Game (USA).gba") && !exists(rom + "/d2.bin"), "uninstall: files deleted");
        check(exists(rom + "/Other Game.bin"), "uninstall: other games untouched");
        check(!q.installedGame(url).has_value(), "uninstall: no longer installed");
        check(!q.forGame(url).has_value(), "uninstall: no Done row left (the game can be downloaded again)");
    }
    {   // the record outlives Clear finished and a restart
        std::string rom = tempDir("u_persist");
        std::string stateFile = rom + "/queue.json";
        FakeNet net;
        net.files["u/game.zip"] = zip;
        {
            Downloads::Queue q(net.hooks(rom), stateFile, 2);
            q.add(game("G", {"u/game.zip"}));
            q.waitIdle(5000);
            q.clearFinished();
            check(q.installedGame(url).has_value(), "installed persist: kept after Clear finished");
        }
        Downloads::Queue q(net.hooks(rom), stateFile, 2);
        q.load();
        check(q.installedGame(url).has_value(), "installed persist: kept after restart");
        auto e = q.forGame(url);
        check(e && e->state == State::Done, "installed persist: game page sees it as installed");
        std::string message;
        check(q.uninstall(url, message), "installed persist: removable after restart", message);
        check(!exists(rom + "/Game (USA).gba"), "installed persist: files deleted");
    }
    {   // files deleted outside Plunder: the record goes on the next start
        std::string rom = tempDir("u_gone");
        std::string stateFile = rom + "/queue.json";
        FakeNet net;
        net.files["u/a.gba"] = pattern(1000, 3);
        {
            Downloads::Queue q(net.hooks(rom), stateFile, 2);
            q.add(game("G", {"u/a.gba"}));
            q.waitIdle(5000);
        }
        std::remove((rom + "/a.gba").c_str());
        Downloads::Queue q(net.hooks(rom), stateFile, 2);
        q.load();
        check(!q.installedGame(url).has_value(), "installed gone: record dropped");
    }
    {   // files deleted outside Plunder while it runs: forgetDeleted drops the record and the Done row
        std::string rom = tempDir("u_gone_live");
        FakeNet net;
        net.files["u/a.gba"] = pattern(1000, 3);
        net.files["u/b.gba"] = pattern(1000, 4);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        Downloads::Entry a = game("G", {"u/a.gba"});
        Downloads::Entry b = game("H", {"u/b.gba"});
        q.add(a);
        q.add(b);
        check(q.waitIdle(5000), "gone live: downloaded");
        q.forgetDeleted();
        check(q.installedGame(url).has_value() && q.installedGame(b.gameUrl).has_value(), "gone live: files there, both kept");
        std::remove((rom + "/a.gba").c_str());
        q.forgetDeleted(b.gameUrl);
        check(q.installedGame(url).has_value(), "gone live: only the game asked for is checked");
        q.forgetDeleted(url);
        check(!q.installedGame(url).has_value(), "gone live: record dropped");
        check(!q.forGame(url).has_value(), "gone live: no Done row left (Download again)");
        check(q.installedGame(b.gameUrl).has_value() && exists(rom + "/b.gba"), "gone live: the other game stays");
    }
    {   // only finished games can be removed this way
        std::string rom = tempDir("u_notdone");
        FakeNet net;
        net.files["u/a.gba"] = pattern(80000, 2);
        net.hold = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(game("A", {"u/a.gba"}));
        check(waitFor([&] { return net.holdingNow() == 1; }), "uninstall busy: downloading");
        std::string message;
        check(!q.uninstall("https://example.org/A", message), "uninstall busy: refused while downloading");
        net.release();
        q.waitIdle(5000);
    }
}

void testArtPackEntries() {
    std::printf("queue: cover packs\n");
    Art::PackInfo info;
    info.key = "GBA";
    info.name = "Game Boy Advance";
    info.url = "https://github.com/StefanAngelovski/plunder-art/releases/download/packs-2026-12-13/GBA.zip";
    info.bytes = 80000;
    Downloads::Entry e = Downloads::EntryForPack(info);
    checkEq(e.consoleId, "art/GBA", "pack entry: console id");
    checkEq(e.title, "Game Boy Advance covers", "pack entry: title");
    checkEq(e.gameUrl, "plunder-art:GBA", "pack entry: game url");
    checkEq(e.site, "Plunder", "pack entry: site");
    checkEq(e.consoleName, "Artwork", "pack entry: console name");
    check(e.parts.size() == 1 && e.parts[0].fileName == "GBA.zip" && e.parts[0].url == info.url, "pack entry: one zip part");
    check(Downloads::IsArtEntry("art/GBA") && !Downloads::IsArtEntry("GBA") && !Downloads::IsArtEntry("PS"), "IsArtEntry");
    checkEq(Downloads::PackVersionFromUrl(info.url), "2026-12-13", "version from url");
    checkEq(Downloads::PackVersionFromUrl("https://x/y/GBA.zip"), "", "no version in url");

    const std::string zip = pattern(80000, 9);
    {   // a pack needs room for the zip and its contents
        std::string rom = tempDir("art_space");
        FakeNet net;
        net.files[info.url] = zip;
        net.freeBytes = 120000;   // 1.5x
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        q.add(e);
        check(q.waitIdle(5000), "art space: stops");
        auto got = q.forGame("plunder-art:GBA");
        check(got && got->state == State::Failed && got->status.find("Not enough space") == 0, "art space: needs 2x",
              got ? got->status : "");
    }
    {   // with room: installs through the hook; no game record, no ROM refresh
        std::string rom = tempDir("art_ok");
        FakeNet net;
        net.files[info.url] = zip;
        net.freeBytes = 200000;   // 2.5x
        auto hooks = net.hooks(rom);
        std::string installedFrom, installedConsole;
        int romRefreshes = 0;
        hooks.install = [&](const std::string& file, const std::string&, const std::string& consoleId, const std::string&) {
            installedFrom = file;
            installedConsole = consoleId;
            Downloads::InstallResult r;
            r.ok = true;
            r.text = "GBA covers installed";
            return r;
        };
        hooks.installed = [&] { ++romRefreshes; };
        Downloads::Queue q(hooks, rom + "/queue.json", 2);
        q.add(e);
        check(q.waitIdle(5000), "art ok: stops");
        auto got = q.forGame("plunder-art:GBA");
        check(got && got->state == State::Done, "art ok: done", got ? got->status : "");
        checkEq(installedConsole, "art/GBA", "art ok: install hook got the pack");
        check(installedFrom.size() > 7 && installedFrom.compare(installedFrom.size() - 7, 7, "GBA.zip") == 0, "art ok: the zip", installedFrom);
        check(!q.installedGame("plunder-art:GBA").has_value(), "art ok: not an installed game");
        check(romRefreshes == 0, "art ok: no ROM list refresh");
    }
}
}  // namespace

void testSiteOutcome() {
    std::printf("queue: site outcomes\n");
    const std::string big = pattern(80000, 5);
    std::string rom = tempDir("q_outcome");
    FakeNet net;
    net.files["u/a.gba"] = big;
    net.failOnCall[2] = 404;   // B: its only try
    std::vector<std::string> seen;
    std::vector<double> speeds;
    std::mutex m;
    auto hooks = net.hooks(rom);
    hooks.finished = [&](const std::string& site, double speed, bool ok) {
        std::lock_guard<std::mutex> l(m);
        seen.push_back(site + (ok ? ":ok" : ":failed"));
        speeds.push_back(speed);
    };
    Downloads::Queue q(hooks, rom + "/queue.json", 1);
    auto a = game("A", {"u/a.gba"});
    a.site = "Hexrom";
    q.add(a);
    check(q.waitIdle(5000), "outcome: A finishes");
    auto b = game("B", {"u/b.gba"});
    b.site = "Romspedia";
    q.add(b);
    check(q.waitIdle(5000), "outcome: B ends");
    std::lock_guard<std::mutex> l(m);
    std::string all;
    for (auto& x : seen) all += (all.empty() ? "" : " ") + x;
    check(all == "Hexrom:ok Romspedia:failed", "outcome: one report each", all);
    check(speeds.size() == 2 && speeds[0] > 0, "outcome: a finished download has a speed");
}

// A FitGirl-style game: every part downloads first, then the set is unpacked once.
Downloads::Entry setGame(const std::string& name) {
    Downloads::Entry e = game(name, {"u/p1.rar", "u/p2.rar", "u/p3.rar"}, "Windows");
    e.unpackTogether = true;
    e.folderName = "Game";
    return e;
}
void serveParts(FakeNet& net) {
    net.files["u/p1.rar"] = pattern(30000, 1);
    net.files["u/p2.rar"] = pattern(30000, 2);
    net.files["u/p3.rar"] = pattern(20000, 3);
}

void testUnpackTogether() {
    std::printf("unpack together\n");
    const std::vector<std::string> all = {"u/p1.rar", "u/p2.rar", "u/p3.rar"};
    {
        std::string rom = tempDir("ut_three");
        FakeNet net;
        serveParts(net);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        const std::string work = rom + "/.plunder-downloads/" + std::to_string(id);
        check(q.waitIdle(5000), "set: finishes");
        checkState(q, id, State::Done, "set: done");
        check(net.callList() == all, "set: three transfers in order");
        checkNum((long long)net.setFiles.size(), 1, "set: unpacked once");
        if (!net.setFiles.empty())
            check(net.setFiles[0] == std::vector<std::string>({work + "/p1.rar", work + "/p2.rar", work + "/p3.rar"}),
                  "set: all three files, in order");
        if (!net.setFolders.empty()) checkEq(net.setFolders[0], "Game", "set: folder name");
        checkNum(net.installCalls, 0, "set: parts not installed one by one");
        auto e = entry(q, id);
        check(e && e->installedFiles == std::vector<std::string>({rom + "/Game"}), "set: installed files = the folder");
        check(e && e->status == "Unpacked to Game", "set: status is the unpack text", e ? e->status : "");
        check(e && e->bytesDone == 80000, "set: all bytes counted", e ? std::to_string(e->bytesDone) : "");
        check(exists(rom + "/Game/setup.exe"), "set: game folder in the ROM folder");
        check(!exists(work), "set: work folder removed");
        check(q.installedGame("https://example.org/G").has_value(), "set: remembered as installed");
    }
    {   // testUnpackTogetherNeedsCheckKeepsParts
        std::string rom = tempDir("ut_check");
        FakeNet net;
        serveParts(net);
        net.failOnCall = {{2, 403}};
        bool askCheck = true;
        net.refresh = [&](Downloads::Entry&, bool& needsCheck) { needsCheck = askCheck; return false; };
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        check(q.waitIdle(5000), "set check: stops");
        checkState(q, id, State::NeedsCheck, "set check: needs the check");
        check(exists(rom + "/.plunder-downloads/" + std::to_string(id) + "/p1.rar"), "set check: part 1 kept");
        askCheck = false;
        q.retry(id);
        check(q.waitIdle(5000), "set check: retry finishes");
        checkState(q, id, State::Done, "set check: done after retry");
        check(net.callList() == std::vector<std::string>({"u/p1.rar", "u/p2.rar", "u/p2.rar", "u/p3.rar"}),
              "set check: only parts 2 and 3 again");
        checkNum((long long)net.setFiles.size(), 1, "set check: unpacked once");
    }
    {   // testUnpackTogetherRetryAfterFailedUnpack
        std::string rom = tempDir("ut_unpackfail");
        FakeNet net;
        serveParts(net);
        net.setFailures = 1;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        const std::string work = rom + "/.plunder-downloads/" + std::to_string(id);
        check(q.waitIdle(5000), "set unpack fail: stops");
        auto e = entry(q, id);
        check(e && e->state == State::Failed && e->status == "Couldn't unpack (fake)", "set unpack fail: failed with the reason",
              e ? stateName(e->state) + " " + e->status : "");
        for (const char* f : {"/p1.rar", "/p2.rar", "/p3.rar"}) check(exists(work + f), std::string("set unpack fail: kept ") + f);
        q.retry(id);
        check(q.waitIdle(5000), "set unpack fail: retry finishes");
        checkState(q, id, State::Done, "set unpack fail: done after retry");
        checkNum((long long)net.callList().size(), 3, "set unpack fail: nothing downloaded again");
        checkNum((long long)net.setFiles.size(), 2, "set unpack fail: unpacked again");
        check(!exists(work), "set unpack fail: work folder removed at the end");
    }
    {   // testUnpackTogetherSurvivesReload
        std::string rom = tempDir("ut_reload");
        const std::string stateFile = rom + "/queue.json";
        int id = 0;
        {
            FakeNet net;
            serveParts(net);
            net.failOnCall = {{2, 403}};
            net.refresh = [&](Downloads::Entry&, bool& needsCheck) { needsCheck = true; return false; };
            Downloads::Queue q(net.hooks(rom), stateFile, 1);
            q.add(setGame("G"));
            id = idOf(q, "G");
            q.waitIdle(5000);
            check(net.callList().size() == 2, "set reload: stopped after part 1");
        }   // Plunder closes
        FakeNet net;
        serveParts(net);
        Downloads::Queue q(net.hooks(rom), stateFile, 1);
        q.load();
        auto e = entry(q, id);
        check(e && e->unpackTogether, "set reload: unpack together kept");
        check(e && e->folderName == "Game", "set reload: folder name kept", e ? e->folderName : "");
        q.resumeAll();
        check(q.waitIdle(5000), "set reload: finishes");
        checkState(q, id, State::Done, "set reload: done");
        check(net.callList() == std::vector<std::string>({"u/p2.rar", "u/p3.rar"}), "set reload: part 1 not downloaded again");
        if (!net.setFiles.empty()) checkNum((long long)net.setFiles[0].size(), 3, "set reload: all three unpacked");
    }
    {   // parts already in the work folder aren't downloaded again
        std::string rom = tempDir("ut_skip");
        FakeNet net;
        serveParts(net);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        const std::string work = rom + "/.plunder-downloads/1";   // the first id of a fresh queue
        mkdir((rom + "/.plunder-downloads").c_str(), 0755);
        mkdir(work.c_str(), 0755);
        writeFile(work + "/p1.rar", net.files["u/p1.rar"]);
        q.add(setGame("G"));
        checkNum(idOf(q, "G"), 1, "set skip: id 1");
        check(q.waitIdle(5000), "set skip: finishes");
        checkState(q, 1, State::Done, "set skip: done");
        check(net.callList() == std::vector<std::string>({"u/p2.rar", "u/p3.rar"}), "set skip: finished part skipped");
        if (!net.setFiles.empty()) checkNum((long long)net.setFiles[0].size(), 3, "set skip: all three unpacked");
        auto e = entry(q, 1);
        check(e && e->bytesDone == 80000, "set skip: skipped part counted", e ? std::to_string(e->bytesDone) : "");
    }
    {   // space: the parts and what they unpack to
        std::string rom = tempDir("ut_space");
        FakeNet net;
        serveParts(net);
        net.freeBytes = 120000;   // 1.5 x the 80000 bytes of parts
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        check(q.waitIdle(5000), "set space: stops");
        auto e = entry(q, id);
        check(e && e->state == State::Failed && e->status.rfind("Not enough space", 0) == 0, "set space: not enough space",
              e ? e->status : "");
        check(net.callList().empty(), "set space: nothing downloaded");
    }
    {   // the status says which part
        Downloads::Entry e = setGame("G");
        e.currentPart = 1;
        e.bytesDone = 1000;
        checkEq(Downloads::ProgressLine(e), "Part 2 of 3 \xC2\xB7 1000 B", "set: part prefix");
    }
    {   // EntryFor
        GameDetails d;
        d.title = "Kingdom Two Crowns: Royal Edition";
        d.downloadUrl = "https://fuckingfast.co/a#K.part1.rar";
        d.unpackTogether = true;
        d.mappedFolder = "Windows";
        Downloads::Entry e = Downloads::EntryFor(d, "FitGirl", "https://fitgirl-repacks.site/k/");
        check(e.unpackTogether, "set entry: unpack together");
        checkEq(e.folderName, Downloads::FolderNameFor(d.title), "set entry: folder name from the title");
        GameDetails plain;
        plain.downloadUrl = "https://example.org/a.zip";
        check(!Downloads::EntryFor(plain, "x", "y").unpackTogether, "set entry: others not together");
        checkNum(e.expectedBytes, 0, "set entry: no stated size, no expected bytes");
        d.fileSize = "1.3 GB";
        checkNum(Downloads::EntryFor(d, "FitGirl", "k").expectedBytes, (long long)(1.3 * 1024 * 1024 * 1024), "set entry: size from the repack size");
    }
    {   // ParseSize
        checkNum(Downloads::ParseSize("1.3 GB"), (long long)(1.3 * 1024 * 1024 * 1024), "size: 1.3 GB");
        checkNum(Downloads::ParseSize("23.6 GB"), (long long)(23.6 * 1024 * 1024 * 1024), "size: 23.6 GB");
        checkNum(Downloads::ParseSize("850 MB"), 850LL * 1024 * 1024, "size: 850 MB");
        checkNum(Downloads::ParseSize("2 gb"), 2LL << 30, "size: lower case");
        checkNum(Downloads::ParseSize(""), 0, "size: empty");
        checkNum(Downloads::ParseSize("big"), 0, "size: not a size");
        checkNum(Downloads::ParseSize("12 parsecs"), 0, "size: unknown unit");
    }
    {   // a stated set size: no size request per part; it's the total and the space check's base
        std::string rom = tempDir("ut_expected");
        FakeNet net;
        serveParts(net);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        Downloads::Entry g = setGame("G");
        g.expectedBytes = 75000;   // a little under the real 80000
        q.add(g);
        int id = idOf(q, "G");
        check(q.waitIdle(5000), "set expected: finishes");
        checkState(q, id, State::Done, "set expected: done");
        checkNum(net.sizeCalls, 0, "set expected: no size requests");
        auto e = entry(q, id);
        check(e && e->bytesTotal == 75000, "set expected: total is the stated size", e ? std::to_string(e->bytesTotal) : "");
    }
    {   // the space check from the stated size: 2 x 80000 needed
        std::string rom = tempDir("ut_expected_space");
        FakeNet net;
        serveParts(net);
        net.freeBytes = 150000;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        Downloads::Entry g = setGame("G");
        g.expectedBytes = 80000;
        q.add(g);
        int id = idOf(q, "G");
        check(q.waitIdle(5000), "set expected space: stops");
        auto e = entry(q, id);
        check(e && e->state == State::Failed && e->status == "Not enough space (needs " + Downloads::HumanSize(160000) + ")",
              "set expected space: needs 2 x the stated size", e ? e->status : "");
        check(net.callList().empty() && net.sizeCalls == 0, "set expected space: nothing requested");
    }
    {   // ... and with a part downloaded: 2 x what's left + the part
        std::string rom = tempDir("ut_expected_space2");
        FakeNet net;
        serveParts(net);
        net.freeBytes = 130000 - 1;   // needs 2 x 50000 + 30000
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        mkdir((rom + "/.plunder-downloads").c_str(), 0755);
        mkdir((rom + "/.plunder-downloads/1").c_str(), 0755);
        writeFile(rom + "/.plunder-downloads/1/p1.rar", net.files["u/p1.rar"]);
        Downloads::Entry g = setGame("G");
        g.expectedBytes = 80000;
        q.add(g);
        check(q.waitIdle(5000), "set expected space 2: stops");
        auto e = entry(q, 1);
        check(e && e->status == "Not enough space (needs " + Downloads::HumanSize(130000) + ")", "set expected space 2: counts the part",
              e ? e->status : "");
    }
    {   // expectedBytes is saved and loaded
        std::string rom = tempDir("ut_expected_reload");
        const std::string stateFile = rom + "/queue.json";
        int id = 0;
        {
            FakeNet net;
            serveParts(net);
            net.hold = true;
            Downloads::Queue q(net.hooks(rom), stateFile, 1);
            Downloads::Entry g = setGame("G");
            g.expectedBytes = 80000;
            q.add(g);
            id = idOf(q, "G");
            waitFor([&] { return net.holdingNow() == 1; });
            q.pause(id);
            net.release();
            q.waitIdle(5000);
        }
        FakeNet net;
        Downloads::Queue q(net.hooks(rom), stateFile, 1);
        q.load();
        auto e = entry(q, id);
        check(e && e->expectedBytes == 80000, "set expected: kept across a restart", e ? std::to_string(e->expectedBytes) : "");
    }
    {   // unpack progress shows in the status
        std::string rom = tempDir("ut_unpack_progress");
        FakeNet net;
        serveParts(net);
        net.holdSet = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        check(waitFor([&] { return net.setHoldingNow(); }), "unpack progress: unpacking");
        auto e = entry(q, id);
        check(e && e->state == State::Finishing && e->status == "Unpacking\xE2\x80\xA6 50%", "unpack progress: percent shown",
              e ? stateName(e->state) + " " + e->status : "");
        net.releaseSet();
        check(q.waitIdle(5000), "unpack progress: finishes");
        checkState(q, id, State::Done, "unpack progress: done");
    }
    {   // Remove while unpacking, and the unpack fails: work folder and entry gone
        std::string rom = tempDir("ut_remove_unpack");
        FakeNet net;
        serveParts(net);
        net.holdSet = true;
        net.setFailures = 1;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        const std::string work = rom + "/.plunder-downloads/" + std::to_string(id);
        check(waitFor([&] { return net.setHoldingNow(); }), "remove unpack: unpacking");
        q.remove(id);
        net.releaseSet();
        check(q.waitIdle(5000), "remove unpack: stops");
        check(waitFor([&] { return !entry(q, id).has_value(); }), "remove unpack: entry gone");
        check(!exists(work), "remove unpack: work folder gone");
    }
    {   // Cancel while unpacking, and the unpack fails: Canceled, work folder gone
        std::string rom = tempDir("ut_cancel_unpack");
        FakeNet net;
        serveParts(net);
        net.holdSet = true;
        net.setFailures = 1;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        const std::string work = rom + "/.plunder-downloads/" + std::to_string(id);
        check(waitFor([&] { return net.setHoldingNow(); }), "cancel unpack: unpacking");
        q.cancel(id);
        net.releaseSet();
        check(q.waitIdle(5000), "cancel unpack: stops");
        checkState(q, id, State::Canceled, "cancel unpack: canceled");
        check(!exists(work), "cancel unpack: work folder gone");
    }
    {   // Remove while unpacking, and the unpack works: the game stays installed, the entry goes
        std::string rom = tempDir("ut_remove_unpack_ok");
        FakeNet net;
        serveParts(net);
        net.holdSet = true;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        check(waitFor([&] { return net.setHoldingNow(); }), "remove unpack ok: unpacking");
        q.remove(id);
        net.releaseSet();
        check(q.waitIdle(5000), "remove unpack ok: stops");
        check(waitFor([&] { return !entry(q, id).has_value(); }), "remove unpack ok: entry gone");
        check(exists(rom + "/Game/setup.exe"), "remove unpack ok: game kept");
        check(q.installedGame("https://example.org/G").has_value(), "remove unpack ok: still known as installed");
    }
    {   // FuckingFast: a 4xx from a resolved file link (expired) is retried, then the part finishes
        checkNum(FuckingFast::StatusAfterResolvedDownload(410), 0, "ff status: 410 is transient");
        checkNum(FuckingFast::StatusAfterResolvedDownload(403), 0, "ff status: 403 is transient");
        checkNum(FuckingFast::StatusAfterResolvedDownload(500), 500, "ff status: 5xx unchanged");
        checkNum(FuckingFast::StatusAfterResolvedDownload(0), 0, "ff status: no status unchanged");
        std::string rom = tempDir("ut_ff_expired");
        FakeNet net;
        serveParts(net);
        net.failOnCall = {{2, 410}};
        int refreshes = 0;
        net.refresh = [&](Downloads::Entry&, bool& needsCheck) { ++refreshes; needsCheck = false; return false; };
        Downloads::Hooks h = net.hooks(rom);
        auto inner = h.transfer;   // as RealHooks does for a resolved FuckingFast link
        h.transfer = [inner](const Downloads::Part& part, const std::string& path,
                             const std::function<bool(long long, long long)>& progress, long* status, std::string* error) {
            Http::Result r = inner(part, path, progress, status, error);
            if (r == Http::Result::Failed) *status = FuckingFast::StatusAfterResolvedDownload(*status);
            return r;
        };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        q.add(setGame("G"));
        int id = idOf(q, "G");
        check(q.waitIdle(5000), "ff expired: finishes");
        checkState(q, id, State::Done, "ff expired: done");
        checkNum(refreshes, 0, "ff expired: not sent to refreshLinks");
        check(net.callList() == std::vector<std::string>({"u/p1.rar", "u/p2.rar", "u/p2.rar", "u/p3.rar"}), "ff expired: part 2 retried");
        checkNum((long long)net.sleeps.size(), 1, "ff expired: one backoff");
    }
}

void testSiteCheck() {
    std::printf("site check: pages behind a check the user passes\n");
    using SiteCheck::Outcome;
    check(SiteCheck::Judge(200, "<html><title>Download mario Torrents | 1337x</title>") == Outcome::Page, "sc: a page");
    check(SiteCheck::Judge(403, "<title>Just a moment...</title>") == Outcome::NeedsCheck, "sc: 403 check page");
    check(SiteCheck::Judge(200, "<html><head><title>Just a moment...</title>") == Outcome::NeedsCheck, "sc: check page with 200");
    check(SiteCheck::Judge(403, "") == Outcome::NeedsCheck, "sc: bare 403");
    check(SiteCheck::Judge(0, "") == Outcome::Failed, "sc: no answer");
    check(SiteCheck::Judge(404, "not found") == Outcome::Failed, "sc: other error");

    // Windows: the page is fetched by the browser itself and posted back.
    const std::string js = SiteCheck::PageScript("https://1337x.to/sub/82/1/", 7);
    check(js.find("fetch(\"https://1337x.to/sub/82/1/\"") != std::string::npos, "sc: script fetches the url", js);
    check(js.find("credentials:'include'") != std::string::npos && js.find("kind:'page'") != std::string::npos, "sc: script sends it back", js);
    check(SiteCheck::PageScript("https://1337x.to/\"x", 1).find("\\\"x") != std::string::npos, "sc: url quoted");
    SiteCheck::PageAnswer pa;
    check(SiteCheck::ParsePageAnswer("{\"id\":7,\"kind\":\"page\",\"status\":200,\"body\":\"<html>\\u00e9</html>\"}", pa), "sc: answer read");
    checkNum(pa.id, 7, "sc: answer id");
    checkNum(pa.status, 200, "sc: answer status");
    checkEq(pa.body, "<html>\xC3\xA9</html>", "sc: answer body");
    check(SiteCheck::ParsePageAnswer("{\"id\":8,\"kind\":\"page\",\"status\":0,\"error\":\"TypeError\"}", pa) && pa.error == "TypeError" && pa.body.empty(), "sc: error answer");
    check(!SiteCheck::ParsePageAnswer("{\"id\":3,\"status\":200,\"redirect\":\"\"}", pa), "sc: FuckingFast's answer isn't one");
    check(!SiteCheck::ParsePageAnswer("nope", pa), "sc: not json");

    // A pretend browser: the test plays the main thread (Pump) and the user (passes or closes).
    struct World {
        std::mutex m;
        int opened = 0;
        std::string openedUrl, openedTitle;
        bool ended = false, passResult = false;
        std::vector<std::string> gets;   // "url|cookies"
        std::string goodCookies = "cf_clearance=ok";
    };
    auto w = std::make_shared<World>();
    SiteCheck::Gate::Hooks hooks;
    hooks.openCheck = [w](const std::string& url, const std::string& title) {
        std::lock_guard<std::mutex> l(w->m);
        ++w->opened; w->openedUrl = url; w->openedTitle = title; w->ended = false;
    };
    hooks.takeCheck = [w](SiteCheck::Session& out) {
        std::lock_guard<std::mutex> l(w->m);
        if (!w->ended) return false;
        w->ended = false;
        out = SiteCheck::Session{w->passResult, w->passResult ? w->goodCookies : "", w->passResult ? "UA/1" : ""};
        return true;
    };
    hooks.get = [w](const std::string& url, const SiteCheck::Session& s, long& status, std::string& body) {
        std::lock_guard<std::mutex> l(w->m);
        w->gets.push_back(url + "|" + s.cookies);
        if (s.passed && s.cookies == w->goodCookies && s.userAgent == "UA/1") { status = 200; body = "<title>Games | 1337x</title>" + url; }
        else { status = 403; body = "<title>Just a moment...</title>"; }
    };
    long long clock = 0;
    SiteCheck::Gate gate(hooks);
    gate.SetClock([&clock] { return clock; });
    // Runs Fetch on its own thread while the test pumps; `user` is what the user does once the check is open.
    auto run = [&](const std::string& url, std::function<void()> user) {
        std::string got;
        std::atomic<bool> done{false};
        int before;
        { std::lock_guard<std::mutex> l(w->m); before = w->opened; }
        std::thread t([&] { got = gate.Fetch(url, "https://1337x.to/", "Checking 1337x"); done = true; });
        bool acted = false;
        for (int i = 0; i < 2000 && !done; ++i) {
            gate.Pump();
            bool open;   // this call's check, not an earlier one
            { std::lock_guard<std::mutex> l(w->m); open = w->opened > before && !w->ended; }
            if (open && !acted && user) { acted = true; user(); }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        t.join();
        return got;
    };
    auto userPasses = [w] { std::lock_guard<std::mutex> l(w->m); w->passResult = true; w->ended = true; };
    auto userCloses = [w] { std::lock_guard<std::mutex> l(w->m); w->passResult = false; w->ended = true; };

    // No session: the check opens on the main thread, the user passes it, the page comes.
    std::string page = run("https://1337x.to/sub/82/1/", userPasses);
    check(page.find("/sub/82/1/") != std::string::npos, "sc: page after the check", page);
    checkNum(w->opened, 1, "sc: one check opened");
    checkEq(w->openedUrl, "https://1337x.to/", "sc: check url");
    checkEq(w->openedTitle, "Checking 1337x", "sc: check title");
    check(gate.HasSession(), "sc: session kept");
    // With the session: straight to the page, no check.
    page = run("https://1337x.to/sub/82/2/", nullptr);
    check(page.find("/sub/82/2/") != std::string::npos, "sc: session reused", page);
    checkNum(w->opened, 1, "sc: no new check");
    // The site stops taking the session: dropped, the check again, then the page.
    { std::lock_guard<std::mutex> l(w->m); w->goodCookies = "cf_clearance=new"; }
    // The new check's cookies are the new good ones.
    page = run("https://1337x.to/sub/82/3/", userPasses);
    check(page.find("/sub/82/3/") != std::string::npos, "sc: page after a second check", page);
    checkNum(w->opened, 2, "sc: refused session: one more check");
    // The user closes the check: nothing, and no new check right away (fetches queued behind it).
    gate.ClearSession();
    page = run("https://1337x.to/sub/82/4/", userCloses);
    check(page.empty(), "sc: closed: no page");
    checkNum(w->opened, 3, "sc: that check");
    check(!gate.HasSession(), "sc: no session");
    page = run("https://1337x.to/sub/82/5/", nullptr);
    check(page.empty(), "sc: within the cooldown: nothing");
    checkNum(w->opened, 3, "sc: within the cooldown: no check");
    clock += 5000;   // later: opening the list again asks again
    page = run("https://1337x.to/sub/82/6/", userPasses);
    check(page.find("/sub/82/6/") != std::string::npos, "sc: after the cooldown: check, page", page);
    checkNum(w->opened, 4, "sc: after the cooldown: a check");
    // Two scrapers at once with no session: one check for both.
    gate.ClearSession();
    std::string a, b;
    std::atomic<int> finished{0};
    std::thread ta([&] { a = gate.Fetch("https://1337x.to/a/", "https://1337x.to/", "Checking 1337x"); ++finished; });
    std::thread tb([&] { b = gate.Fetch("https://1337x.to/b/", "https://1337x.to/", "Checking 1337x"); ++finished; });
    bool acted = false;
    for (int i = 0; i < 2000 && finished < 2; ++i) {
        gate.Pump();
        bool open;
        { std::lock_guard<std::mutex> l(w->m); open = w->opened > 4 && !w->ended; }
        if (open && !acted) { acted = true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); userPasses(); }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ta.join(); tb.join();
    check(a.find("/a/") != std::string::npos && b.find("/b/") != std::string::npos, "sc: both pages");
    checkNum(w->opened, 5, "sc: one check for both");
}

void testFuckingFast() {
    std::printf("fuckingfast: links and session\n");
    const std::string page = "https://fuckingfast.co/n9ppgxae4ldr#Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar";
    check(FuckingFast::IsPageUrl(page), "ff: part page is a page url");
    check(!FuckingFast::IsPageUrl("https://dl.fuckingfast.co/dl/abc"), "ff: dl host is not a page");
    check(!FuckingFast::IsPageUrl("https://datanodes.to/x/y.rar"), "ff: other host is not a page");
    check(FuckingFast::GoUrl("https://fuckingfast.co/n9ppgxae4ldr#x.rar") == "https://fuckingfast.co/f/n9ppgxae4ldr/go", "ff: go url");
    check(FuckingFast::RedirectFrom("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nHx-Redirect: https://dl.fuckingfast.co/dl/q0o_Ik\r\nServer: cloudflare\r\n\r\n") == "https://dl.fuckingfast.co/dl/q0o_Ik", "ff: redirect header");
    check(FuckingFast::RedirectFrom("HTTP/2 200\r\nhx-redirect:  https://dl.fuckingfast.co/dl/z \r\n\r\n") == "https://dl.fuckingfast.co/dl/z", "ff: lower-case redirect header");
    check(FuckingFast::RedirectFrom("HTTP/1.1 200 OK\r\nServer: x\r\n\r\n").empty(), "ff: no redirect header");
    check(FuckingFast::IsChallenge(403, "<title>Just a moment...</title>"), "ff: challenge page");
    check(!FuckingFast::IsChallenge(200, "OK"), "ff: OK is no challenge");
    FuckingFast::ClearSession();
    check(!FuckingFast::HasSession(), "ff: no session at first");
    std::string url;
    check(FuckingFast::Resolve(page, url) == FuckingFast::Resolved::NeedsCheck, "ff: no session needs the check");
    FuckingFast::SetSession("cf_clearance=x", "UA");
    check(FuckingFast::HasSession(), "ff: session set");
    FuckingFast::ClearSession();
    check(!FuckingFast::HasSession(), "ff: session cleared");
    // Cloudflare may let a device through without a challenge: no cookie at all,
    // yet the check passed. That's a session too, or the game loops on the check.
    FuckingFast::SetSession("", "UA");
    check(FuckingFast::HasSession(), "ff: a passed check without cookies is a session");
    FuckingFast::ClearSession();
    check(!FuckingFast::HasSession(), "ff: cookieless session cleared");

    // Windows asks for the link from inside the page the check was passed in (its own fetch):
    // the script posts the answer back with the request's id.
    const std::string js = FuckingFast::InPageGoScript(page, 7);
    check(js.find("\"https://fuckingfast.co/f/n9ppgxae4ldr/go\"") != std::string::npos, "ff page: the go url, quoted");
    check(js.find("method:'POST'") != std::string::npos && js.find("'HX-Request':'true'") != std::string::npos, "ff page: htmx POST");
    check(js.find("\"https://fuckingfast.co/n9ppgxae4ldr\"") != std::string::npos, "ff page: current url without the #name");
    check(js.find("postMessage") != std::string::npos && js.find("id:7") != std::string::npos, "ff page: answers with its id");
    check(FuckingFast::InPageGoScript("https://dl.fuckingfast.co/dl/x", 1).empty(), "ff page: not a part page, no script");
    check(FuckingFast::InPageGoScript("https://fuckingfast.co/a\"b", 1).empty(), "ff page: odd ids refused");
    FuckingFast::InPageAnswer a;
    check(FuckingFast::ParseInPageAnswer("{\"id\":7,\"status\":200,\"redirect\":\"https://dl.fuckingfast.co/dl/z\",\"challenge\":false}", a) &&
          a.id == 7 && a.status == 200 && a.redirect == "https://dl.fuckingfast.co/dl/z" && !a.challenge, "ff page: answer read");
    check(FuckingFast::ParseInPageAnswer("{\"id\":3,\"status\":0,\"error\":\"TypeError: Failed to fetch\"}", a) && a.id == 3 &&
          a.status == 0 && a.error == "TypeError: Failed to fetch", "ff page: a failed fetch");
    check(!FuckingFast::ParseInPageAnswer("not json", a) && !FuckingFast::ParseInPageAnswer("{\"status\":200}", a), "ff page: junk refused");
    // What an answer means, the same rules as a direct request.
    std::string link, err;
    FuckingFast::SetSession("", "UA");
    check(FuckingFast::Decide(200, false, "https://dl.fuckingfast.co/dl/z", "", link, &err) == FuckingFast::Resolved::Ok &&
          link == "https://dl.fuckingfast.co/dl/z", "ff decide: link");
    check(FuckingFast::Decide(200, false, "", "", link, &err) == FuckingFast::Resolved::Failed && err == "HTTP 200, no link",
          "ff decide: no link");
    check(FuckingFast::Decide(0, false, "", "Failed to fetch", link, &err) == FuckingFast::Resolved::Failed && err == "Failed to fetch",
          "ff decide: no answer");
    check(FuckingFast::Decide(200, true, "", "", link, &err) == FuckingFast::Resolved::NeedsCheck && !FuckingFast::HasSession(),
          "ff decide: the challenge again clears the session");
    FuckingFast::SetSession("", "UA");
    check(FuckingFast::Decide(403, false, "", "", link, &err) == FuckingFast::Resolved::NeedsCheck && !FuckingFast::HasSession(),
          "ff decide: 403 needs the check");
}

void testDownloadsScreenLogic() {
    using namespace Downloads;
    auto mk = [](State st, double bps = 0) { Entry e; e.state = st; e.bytesPerSecond = bps; return e; };
    const long long MB = 1024 * 1024, GB = 1024 * MB;
    checkEq(SummaryLine({}, 41 * GB), "Nothing downloading · 41 GB free", "summary: nothing");
    checkEq(SummaryLine({}, -1), "Nothing downloading", "summary: nothing, free unknown");
    checkEq(SummaryLine({mk(State::Downloading, 10 * MB), mk(State::Downloading, 12 * MB)}, 41 * GB),
            "2 in the queue · 22 MB/s · 41 GB free", "summary: two active");
    checkEq(SummaryLine({mk(State::Downloading, 3 * MB)}, 41 * GB), "1 in the queue · 3 MB/s · 41 GB free", "summary: one");
    checkEq(SummaryLine({mk(State::Downloading, 0), mk(State::Queued)}, 41 * GB), "2 in the queue · 41 GB free", "summary: speed 0");
    checkEq(SummaryLine({mk(State::Downloading, 10 * MB), mk(State::Queued)}, -1), "2 in the queue · 10 MB/s", "summary: free unknown");
    checkEq(SummaryLine({mk(State::Downloading, 10 * MB)}, -5), "1 in the queue · 10 MB/s", "summary: free negative");
    checkEq(SummaryLine({mk(State::Paused), mk(State::Paused)}, 5 * GB), "2 paused · 5 GB free", "summary: paused only");
    checkEq(SummaryLine({mk(State::Paused)}, -1), "1 paused", "summary: one paused");
    checkEq(SummaryLine({mk(State::Paused), mk(State::Queued)}, -1), "2 in the queue", "summary: paused and queued");
    checkEq(SummaryLine({mk(State::Done), mk(State::Failed), mk(State::Canceled)}, 2 * GB), "Nothing downloading · 2 GB free",
            "summary: only finished ones");
    {
        Entry pausing = mk(State::Downloading, 9 * MB);
        pausing.pausing = true;
        checkEq(SummaryLine({pausing, mk(State::Downloading, 1 * MB)}, -1), "2 in the queue · 1 MB/s", "summary: a pausing entry's speed is not counted");
    }

    Entry d = mk(State::Downloading);
    checkEq(TransitionLabel(d, false, false), "", "transition: none");
    d.pausing = true;
    checkEq(TransitionLabel(d, false, false), "Pausing…", "transition: pausing");
    d.pausing = false; d.canceling = true;
    checkEq(TransitionLabel(d, false, false), "Canceling…", "transition: canceling");
    checkEq(TransitionLabel(d, false, true), "Canceling…", "transition: canceling wins over removing");
    d.canceling = false;
    checkEq(TransitionLabel(d, false, true), "Removing…", "transition: removing");
    Entry n = mk(State::NeedsCheck);
    checkEq(TransitionLabel(n, true, false), "Checking…", "transition: checking");
    checkEq(TransitionLabel(n, false, false), "", "transition: needs check, none open");
    checkEq(TransitionLabel(mk(State::Paused), true, false), "", "transition: checking only applies to NeedsCheck");

    check(ToneFor(State::Failed) == Tone::Danger, "tone: failed is red");
    check(ToneFor(State::NeedsCheck) == Tone::Warning, "tone: needs check is amber");
    check(ToneFor(State::Canceled) == Tone::Warning, "tone: canceled is amber");
    check(ToneFor(State::Done) == Tone::Accent, "tone: done is the accent");
    check(ToneFor(State::Downloading) == Tone::Normal && ToneFor(State::Paused) == Tone::Normal &&
          ToneFor(State::Queued) == Tone::Normal && ToneFor(State::Finishing) == Tone::Normal, "tone: the rest are plain");

    check(BulkFor({}) == BulkAction::None, "bulk: empty");
    check(BulkFor({mk(State::Done), mk(State::Failed)}) == BulkAction::None, "bulk: only finished");
    check(BulkFor({mk(State::Downloading)}) == BulkAction::PauseAll, "bulk: downloading");
    check(BulkFor({mk(State::Queued), mk(State::Paused)}) == BulkAction::PauseAll, "bulk: queued and paused");
    check(BulkFor({mk(State::Paused), mk(State::Paused)}) == BulkAction::ResumeAll, "bulk: all paused");
    check(BulkFor({mk(State::Paused), mk(State::Done)}) == BulkAction::ResumeAll, "bulk: paused and done");
    check(BulkFor({mk(State::Paused), mk(State::NeedsCheck)}) == BulkAction::ResumeAll, "bulk: needs-check does not count as running");
    {
        Entry pausing = mk(State::Downloading);
        pausing.pausing = true;
        check(BulkFor({pausing, mk(State::Paused)}) == BulkAction::ResumeAll, "bulk: everything pausing or paused");
    }
}

// The Library: what's installed, removing it off the UI thread, grouping and sizes.
void testLibrary() {
    std::printf("library: installed games, async remove, groups, sizes\n");
    const std::string zip = readFile("tests/fixtures/downloads/game.zip");
    {   // installedGames lists a finished install
        std::string rom = tempDir("lib_list");
        FakeNet net;
        net.files["u/a.gba"] = pattern(1000, 4);
        net.files["u/b.gba"] = pattern(500, 5);
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        check(q.installedGames().empty(), "library: nothing installed at first");
        q.add(game("A", {"u/a.gba"}, "GBA"));
        q.add(game("B", {"u/b.gba"}, "PS"));
        check(q.waitIdle(5000), "library: downloaded");
        auto games = q.installedGames();
        checkNum((long long)games.size(), 2, "library: both installed games listed");
        bool sawA = false;
        for (const auto& g : games)
            if (g.gameUrl == "https://example.org/A") {
                sawA = true;
                checkEq(g.title, "A", "library: title");
                checkEq(g.consoleName, "GBA", "library: console");
                checkNum((long long)g.files.size(), 1, "library: files");
                checkEq(g.files.empty() ? "" : g.files[0], rom + "/a.gba", "library: file path");
            }
        check(sawA, "library: A listed");
    }
    {   // uninstallAsync: removing until done, then success on the worker
        std::string rom = tempDir("lib_async");
        FakeNet net;
        net.files["u/game.zip"] = zip;
        auto hooks = net.hooks(rom);
        // Hold the uninstall in its `installed` hook (it runs after the files go) so
        // "removing" can be seen before done fires.
        std::mutex gm;
        std::condition_variable gcv;
        bool gate = false, gateOpen = false, inHook = false;
        hooks.installed = [&] {
            std::unique_lock<std::mutex> l(gm);
            if (!gate) return;
            inHook = true;
            gcv.notify_all();
            gcv.wait(l, [&] { return gateOpen; });
        };
        Downloads::Queue q(hooks, rom + "/queue.json", 2);
        const std::string url = "https://example.org/G";
        q.add(game("G", {"u/game.zip"}, "PS"));   // extracted
        check(q.waitIdle(5000), "async remove: downloaded");
        check(exists(rom + "/Game (USA).gba"), "async remove: installed");
        { std::lock_guard<std::mutex> l(gm); gate = true; }
        std::atomic<bool> done{false}, ok{false}, removingInDone{true};
        std::string message;
        std::mutex mm;
        const std::thread::id caller = std::this_thread::get_id();
        std::atomic<bool> onWorker{false};
        check(!q.removing(url), "async remove: not removing before");
        q.uninstallAsync(url, [&](bool success, std::string text) {
            { std::lock_guard<std::mutex> l(mm); message = text; }
            ok = success;
            removingInDone = q.removing(url);
            onWorker = std::this_thread::get_id() != caller;
            done = true;
        });
        check(q.removing(url), "async remove: removing right after the call");
        {
            std::unique_lock<std::mutex> l(gm);
            check(gcv.wait_for(l, std::chrono::seconds(5), [&] { return inHook; }), "async remove: worker reached the hook");
        }
        check(q.removing(url), "async remove: still removing while it works");
        check(!done, "async remove: not done yet");
        // A re-download now would be deleted by the removal: refused until it's done.
        check(q.add(game("G", {"u/game.zip"}, "PS")) == Downloads::Queue::AddResult::BeingRemoved,
              "async remove: a re-download is refused while the removal runs");
        {
            const auto again = q.forGame(url);
            check(!again || again->state == Downloads::State::Done, "async remove: nothing queued for it");
        }
        // The Library shows it as removing (and offers no second removal) whoever asked for it.
        check(LibraryIsRemoving(url, {}, &q), "library: a removal the queue runs counts as removing");
        { std::lock_guard<std::mutex> l(gm); gateOpen = true; }
        gcv.notify_all();
        check(waitFor([&] { return done.load(); }), "async remove: done called");
        check(ok, "async remove: reports success");
        { std::lock_guard<std::mutex> l(mm); checkEq(message, "Removed G.", "async remove: message"); }
        check(!removingInDone, "async remove: no longer removing when done fires");
        check(!q.removing(url), "async remove: not removing after");
        check(onWorker, "async remove: done runs on the worker, not the caller");
        check(!exists(rom + "/Game (USA).gba"), "async remove: files deleted");
        check(q.installedGames().empty(), "async remove: no longer listed");
        check(!LibraryIsRemoving(url, {}, &q), "library: not removing once done");
        check(q.add(game("G", {"u/game.zip"}, "PS")) == Downloads::Queue::AddResult::Added, "async remove: downloads again after it");
        check(q.waitIdle(5000), "async remove: downloaded again");
    }
    {   // The search and the PC tab's store filter
        check(LibraryTitleMatch("Hades II", "") && LibraryTitleMatch("Hades II", "  "), "library search: blank matches all");
        check(LibraryTitleMatch("The Witcher 3: Wild Hunt", "witcher HUNT"), "library search: every word, case aside");
        check(!LibraryTitleMatch("The Witcher 3", "witcher hunt"), "library search: a missing word");
        const auto& f = LibraryStoreFilters();
        check(f.size() == 8 && f.front() == "All" && f[4] == "Ubisoft" && f.back() == "Other", "library filter: labels");
        check(LibraryStoreFilterMatch("gog", 0) && LibraryStoreFilterMatch("", 0), "library filter: All");
        check(LibraryStoreFilterMatch("steam", 1) && !LibraryStoreFilterMatch("epic", 1), "library filter: Steam");
        check(LibraryStoreFilterMatch("epic", 2) && LibraryStoreFilterMatch("itch", 5) && LibraryStoreFilterMatch("ea", 6), "library filter: stores");
        check(LibraryStoreFilterMatch("", 7) && LibraryStoreFilterMatch("amazon", 7) && !LibraryStoreFilterMatch("steam", 7),
              "library filter: Other is downloads and the other launchers");
    }
    {   // LibraryIsRemoving: the screen's own removals, with or without a queue
        std::map<std::string, Downloads::InstalledGame> own;
        own["u/A"] = Downloads::InstalledGame{};
        check(LibraryIsRemoving("u/A", own, nullptr), "library: own removal, no queue");
        check(!LibraryIsRemoving("u/B", own, nullptr), "library: another game isn't removing");
        check(!LibraryIsRemoving("u/A", {}, nullptr), "library: nothing asked");
    }
    {   // a game Plunder didn't install: done(false, why)
        std::string rom = tempDir("lib_async_unknown");
        FakeNet net;
        Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
        std::atomic<bool> done{false}, ok{true};
        q.uninstallAsync("https://example.org/Nope", [&](bool success, std::string) { ok = success; done = true; });
        check(waitFor([&] { return done.load(); }), "async remove unknown: done called");
        check(!ok, "async remove unknown: reports failure");
        check(!q.removing("https://example.org/Nope"), "async remove unknown: not removing");
    }
    {   // the queue going away waits for a removal in flight (no worker left behind)
        std::string rom = tempDir("lib_async_exit");
        FakeNet net;
        net.files["u/a.gba"] = pattern(1000, 6);
        std::atomic<bool> done{false};
        {
            Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 2);
            q.add(game("A", {"u/a.gba"}));
            check(q.waitIdle(5000), "async remove exit: downloaded");
            q.uninstallAsync("https://example.org/A", [&](bool, std::string) { done = true; });
        }
        check(done, "async remove exit: finished before the queue was gone");
        check(!exists(rom + "/a.gba"), "async remove exit: files deleted");
    }
    {   // GroupLibrary: consoles A-Z, games A-Z in each (case aside)
        auto g = [](const std::string& title, const std::string& console) {
            Downloads::InstalledGame x;
            x.title = title;
            x.consoleName = console;
            x.gameUrl = "u/" + title;
            return x;
        };
        auto groups = GroupLibrary({g("zelda", "SNES"), g("Metroid Fusion", "Game Boy Advance"), g("Chrono Trigger", "SNES"),
                                    g("Advance Wars", "Game Boy Advance"), g("Crash", "PlayStation"), g("earthbound", "SNES")});
        std::string got;
        for (const auto& grp : groups) {
            got += grp.consoleName + ":";
            for (const auto& x : grp.games) got += x.title + ",";
            got += " ";
        }
        checkEq(got, "Game Boy Advance:Advance Wars,Metroid Fusion, PlayStation:Crash, SNES:Chrono Trigger,earthbound,zelda, ",
                "groups: consoles and games A-Z");
        check(GroupLibrary({}).empty(), "groups: none");
        auto other = GroupLibrary({g("B", ""), g("A", "NES")});
        checkEq(other.size() == 2 ? other[0].consoleName + "|" + other[1].consoleName : "", "NES|Other",
                "groups: no console goes last, as Other");
    }
    {   // SizeOnDisk: files and folders (walked), missing ones count 0
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / ("plunder-size-" + std::to_string(getpid()));
        fs::remove_all(dir);
        fs::create_directories(dir / "set" / "deeper");
        writeFile((dir / "a.bin").string(), pattern(1000, 1));
        writeFile((dir / "set" / "b.bin").string(), pattern(500, 2));
        writeFile((dir / "set" / "deeper" / "c.bin").string(), pattern(250, 3));
        checkNum(SizeOnDisk({(dir / "a.bin").string()}), 1000, "size: one file");
        checkNum(SizeOnDisk({(dir / "a.bin").string(), (dir / "set").string(), (dir / "missing.bin").string()}), 1750,
                 "size: a file, a folder walked, a missing file");
        checkNum(SizeOnDisk({}), 0, "size: nothing");
        checkNum(SizeOnDisk({(dir / "nope").string()}), 0, "size: missing folder");
        fs::remove_all(dir);
        check(!fs::exists(dir), "size: temp folder cleaned up");
    }
}

// ---- torrents in the queue, with a fake engine ----

// Serves a fixed torrent ("Pack": two files) in steps: each status() call while downloading
// adds a chunk; a magnet first sits in FetchingInfo until `reveal`.
struct FakeEngine : Torrent::Engine {
    struct T { std::string saveDir, source; bool magnet = false, paused = true, finished = false, info = false;
               std::vector<bool> wanted; long long done = 0; };
    std::mutex m;
    std::map<std::string, T> torrents;
    std::vector<std::pair<std::string, bool>> removed;   // id, deleteFiles
    std::vector<std::string> sources;                    // what add() was given
    std::vector<std::pair<std::string, std::string>> content = {{"Pack/Game (USA).gba", std::string(5000, 'g')},
                                                                {"Pack/Readme.txt", std::string(700, 'r')}};
    bool reveal = true;     // a magnet gets its file list at once
    bool stall = false;     // downloads make no progress
    int found = 0;          // peers heard of while none is connected (Status::available)
    // Pieces (a web-seed test): `pieceLength` > 0 lays the content out in pieces of that size;
    // the `stuck` ones never arrive (their bytes on disk stay '?'), so it stops short.
    long long pieceLength = 0;
    std::set<int> stuck;
    int statusCalls = 0;   // while stuck the count rises and falls (libtorrent counts the failing piece's blocks)
    std::vector<std::string> seeds;
    std::string error;      // non-empty: the torrent goes to Error

    std::string add(const std::string& src, const std::string& saveDir, const std::string&, bool paused, std::string* err) override {
        std::lock_guard<std::mutex> l(m);
        sources.push_back(src);
        const bool magnet = Torrent::IsMagnet(src);
        if (!magnet && readFile(src) != "d8:announce") { if (err) *err = "That .torrent file can't be read."; return ""; }
        T t;
        t.saveDir = saveDir;
        t.source = src;
        t.magnet = magnet;
        t.paused = paused;
        t.info = !magnet;
        t.wanted.assign(content.size(), true);
        torrents["abc"] = t;
        return "abc";
    }
    std::vector<Torrent::File> files(const std::string& id) const override {
        std::lock_guard<std::mutex> l(const_cast<std::mutex&>(m));
        std::vector<Torrent::File> out;
        auto it = torrents.find(id);
        if (it == torrents.end() || !it->second.info) return out;
        for (auto& c : content) out.push_back({c.first, (long long)c.second.size()});
        return out;
    }
    void setWanted(const std::string& id, const std::vector<bool>& w) override { std::lock_guard<std::mutex> l(m); torrents[id].wanted = w; }
    void pause(const std::string& id) override { std::lock_guard<std::mutex> l(m); torrents[id].paused = true; }
    void resume(const std::string& id) override { std::lock_guard<std::mutex> l(m); if (!torrents[id].finished) torrents[id].paused = false; }
    void remove(const std::string& id, bool deleteFiles) override {
        std::lock_guard<std::mutex> l(m);
        removed.push_back({id, deleteFiles});
        torrents.erase(id);
    }
    long long wantedTotal(const T& t) const {
        long long n = 0;
        for (size_t i = 0; i < content.size(); ++i) if (t.wanted[i]) n += (long long)content[i].second.size();
        return n;
    }
    std::optional<Torrent::Status> status(const std::string& id) const override {
        auto* self = const_cast<FakeEngine*>(this);
        std::lock_guard<std::mutex> l(self->m);
        auto it = self->torrents.find(id);
        if (it == self->torrents.end()) return std::nullopt;
        T& t = it->second;
        Torrent::Status s;
        s.name = "Pack";
        if (!error.empty()) { s.phase = Torrent::Phase::Error; s.error = error; return s; }
        if (t.magnet && !t.info) {
            if (!reveal) { s.phase = Torrent::Phase::FetchingInfo; s.available = found; return s; }
            t.info = true;   // paused once the list is in, as the real engine does
        }
        s.total = wantedTotal(t);
        if (t.finished) { s.phase = Torrent::Phase::Finished; s.done = s.total; return s; }
        if (t.paused) { s.phase = Torrent::Phase::Paused; s.done = t.done; return s; }
        if (pieceLength > 0 && !stuck.empty()) {   // gets all but the stuck pieces, then nowhere
            const long long cap = s.total - stuckWanted(t);
            t.done = std::min(cap, t.done + 1000);
            writePartial(t);
            s.done = t.done == cap && (++self->statusCalls % 3) ? t.done + 300 : t.done;
            s.phase = Torrent::Phase::Downloading;
            return s;
        }
        if (!stall) t.done = std::min(s.total, t.done + 1000);
        s.done = t.done;
        s.downRate = 1000;
        s.peers = 3;
        s.available = 14;   // 3 connected out of a swarm of 14
        s.phase = Torrent::Phase::Downloading;
        if (t.done >= s.total) {
            for (size_t i = 0; i < content.size(); ++i) {
                if (!t.wanted[i]) continue;
                std::filesystem::create_directories(std::filesystem::path(t.saveDir + "/" + content[i].first).parent_path());
                writeFile(t.saveDir + "/" + content[i].first, content[i].second);
            }
            t.finished = true;
            t.paused = true;
            s.phase = Torrent::Phase::Finished;
        }
        return s;
    }
    // The content as one stream, and which file each of its bytes is in.
    std::string stream() const { std::string all; for (auto& c : content) all += c.second; return all; }
    int fileAt(long long at) const {
        for (size_t i = 0; i < content.size(); ++i) { if (at < (long long)content[i].second.size()) return (int)i; at -= (long long)content[i].second.size(); }
        return -1;
    }
    long long fileStart(int f) const { long long at = 0; for (int i = 0; i < f; ++i) at += (long long)content[(size_t)i].second.size(); return at; }
    std::vector<Torrent::Piece> piecesOf(const T& t) const {
        std::vector<Torrent::Piece> out;
        const long long total = (long long)stream().size();
        for (long long start = 0, index = 0; start < total; start += pieceLength, ++index) {
            Torrent::Piece p;
            p.index = (int)index;
            p.have = !stuck.count((int)index);
            bool wanted = false;
            for (long long at = start; at < std::min(total, start + pieceLength);) {
                const int f = fileAt(at);
                const long long end = std::min({total, start + pieceLength, fileStart(f) + (long long)content[(size_t)f].second.size()});
                p.slices.push_back({f, at - fileStart(f), end - at});
                (t.wanted[(size_t)f] ? wanted : p.shared) = true;
                at = end;
            }
            if (wanted) out.push_back(p);
        }
        return out;
    }
    long long stuckWanted(const T& t) const {
        long long n = 0;
        for (const auto& p : piecesOf(t))
            if (!p.have) for (const auto& sl : p.slices) if (t.wanted[(size_t)sl.file]) n += sl.length;
        return n;
    }
    void writePartial(const T& t) const {   // what a real engine leaves: every piece but the stuck ones
        for (size_t i = 0; i < content.size(); ++i) {
            if (!t.wanted[i]) continue;
            std::string bytes = content[i].second;
            for (const auto& p : piecesOf(t))
                if (!p.have) for (const auto& sl : p.slices)
                    if (sl.file == (int)i) bytes.replace((size_t)sl.offset, (size_t)sl.length, (size_t)sl.length, '?');
            std::filesystem::create_directories(std::filesystem::path(t.saveDir + "/" + content[i].first).parent_path());
            writeFile(t.saveDir + "/" + content[i].first, bytes);
        }
    }
    std::vector<std::string> webSeeds(const std::string&) const override { return seeds; }
    std::vector<Torrent::Piece> wantedPieces(const std::string& id) const override {
        std::lock_guard<std::mutex> l(const_cast<std::mutex&>(m));
        auto it = torrents.find(id);
        return it == torrents.end() || pieceLength <= 0 ? std::vector<Torrent::Piece>{} : piecesOf(it->second);
    }
    bool pieceMatches(const std::string&, int piece, const std::string& data) const override {
        const std::string all = stream();
        const long long start = (long long)piece * pieceLength;
        return pieceLength > 0 && start < (long long)all.size() && all.substr((size_t)start, (size_t)pieceLength) == data;
    }
    void saveResume(const std::string&) override {}
    bool saveTorrentFile(const std::string&, const std::string& path) override { writeFile(path, "d8:announce"); return true; }
    void apply(const Torrent::Settings&) override {}
    int listenPort() const override { return 0; }
    void connectPeer(const std::string&, const std::string&, int) override {}
    bool removedWith(bool deleteFiles) {
        std::lock_guard<std::mutex> l(m);
        for (auto& r : removed) if (r.second == deleteFiles) return true;
        return false;
    }
    size_t count() { std::lock_guard<std::mutex> l(m); return torrents.size(); }
};

Downloads::Entry torrentGame(const std::string& name, const std::string& source, std::vector<std::string> wanted = {}) {
    Downloads::Entry e;
    e.title = name;
    e.site = "";
    e.gameUrl = "torrent:" + name;
    e.consoleId = "GBA";
    e.consoleName = "GBA";
    e.torrent = true;
    e.torrentSource = source;
    e.torrentWanted = std::move(wanted);
    return e;
}

void testTorrentQueue() {
    std::printf("torrents in the queue\n");
    const std::string magnet = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=Pack";

    {   // a magnet, one of its two files wanted: installed, nothing seeded, work folder gone
        std::string rom = tempDir("t_magnet");
        FakeNet net;
        FakeEngine engine;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        q.add(torrentGame("Game", magnet, {"Pack/Game (USA).gba"}));
        int id = idOf(q, "Game");
        check(q.waitIdle(5000), "torrent: finishes");
        checkState(q, id, State::Done, "torrent: done");
        check(readFile(rom + "/Game (USA).gba") == std::string(5000, 'g'), "torrent: wanted file in the ROM folder");
        check(!exists(rom + "/Readme.txt"), "torrent: unwanted file not downloaded");
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(id)), "torrent: work folder removed");
        check(engine.count() == 0 && engine.removedWith(false), "torrent: dropped from the engine when done (no seeding)");
        check(q.installedGame("torrent:Game").has_value(), "torrent: remembered as installed");
        check(net.callList().empty(), "torrent: a magnet needs no HTTP request");
    }
    {   // FitGirl: every file but the optional ones (names starting with a skipped prefix)
        std::string rom = tempDir("t_skip");
        FakeNet net;
        FakeEngine engine;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        {
            Downloads::Queue q(h, rom + "/queue.json", 1);
            Downloads::Entry e = torrentGame("Skip", magnet);
            e.torrentSkip = {"Readme"};
            q.add(e);
            check(q.waitIdle(5000), "torrent skip: finishes");
            checkState(q, idOf(q, "Skip"), State::Done, "torrent skip: done");
        }
        check(exists(rom + "/Pack/Game (USA).gba") || exists(rom + "/Game (USA).gba"), "torrent skip: the game downloaded");
        check(!exists(rom + "/Pack/Readme.txt") && !exists(rom + "/Readme.txt"), "torrent skip: the skipped file left out");
    }
    {   // a .torrent from a site (Internet Archive): fetched over HTTP, then given to the engine
        std::string rom = tempDir("t_http");
        FakeNet net;
        net.files["https://archive.org/download/x/x_archive.torrent"] = "d8:announce";
        FakeEngine engine;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        // The item's path, without the torrent's top folder (Internet Archive's torrents add one).
        q.add(torrentGame("Site", "https://archive.org/download/x/x_archive.torrent", {"Game (USA).gba"}));
        check(q.waitIdle(5000), "torrent http: finishes");
        checkState(q, idOf(q, "Site"), State::Done, "torrent http: done");
        auto calls = net.callList();
        check(calls.size() == 1 && calls[0] == "https://archive.org/download/x/x_archive.torrent", "torrent http: fetched once");
        check(!engine.sources.empty() && engine.sources[0].find("/source.torrent") != std::string::npos,
              "torrent http: engine gets the downloaded file", engine.sources.empty() ? "" : engine.sources[0]);
        check(exists(rom + "/Game (USA).gba") && !exists(rom + "/Readme.txt"), "torrent http: the file matched under the top folder");
    }
    {   // the user's own .torrent file, all files wanted; a bad one fails with the reason
        std::string rom = tempDir("t_file");
        writeFile(rom + "/mine.torrent", "d8:announce");
        writeFile(rom + "/bad.torrent", "nonsense");
        FakeNet net;
        FakeEngine engine;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        q.add(torrentGame("Mine", rom + "/mine.torrent"));
        check(q.waitIdle(5000), "torrent file: finishes");
        checkState(q, idOf(q, "Mine"), State::Done, "torrent file: done");
        check(exists(rom + "/Game (USA).gba") && exists(rom + "/Readme.txt"), "torrent file: every file installed");
        auto done = entry(q, idOf(q, "Mine"));
        check(done && done->status.rfind("2 files: ", 0) == 0, "torrent file: status counts the files", done ? done->status : "");
        q.add(torrentGame("Bad", rom + "/bad.torrent"));
        check(q.waitIdle(5000), "torrent bad: stops");
        auto bad = entry(q, idOf(q, "Bad"));
        check(bad && bad->state == State::Failed && bad->status == "That .torrent file can't be read.", "torrent bad: failed with why",
              bad ? bad->status : "");
    }
    {   // pause keeps the data (resume file), resume finishes; cancel deletes it
        std::string rom = tempDir("t_pause");
        FakeNet net;
        FakeEngine engine;
        engine.stall = true;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        q.add(torrentGame("P", magnet));
        int id = idOf(q, "P");
        check(waitFor([&] { auto e = entry(q, id); return e && e->peers == 3; }), "torrent pause: downloading with peers");
        auto e = entry(q, id);
        check(e && e->peersAvailable == 14, "torrent pause: swarm size kept");
        check(e && Downloads::ProgressLine(*e).find(" \xC2\xB7 3 of 14 peers") != std::string::npos, "torrent pause: progress line shows peers",
              e ? Downloads::ProgressLine(*e) : "");
        q.pause(id);
        check(waitFor([&] { return stateOf(q, id) == State::Paused; }), "torrent pause: paused");
        check(engine.removedWith(false) && !engine.removedWith(true), "torrent pause: data kept");
        engine.stall = false;
        q.resume(id);
        check(q.waitIdle(5000), "torrent pause: resumes and finishes");
        checkState(q, id, State::Done, "torrent pause: done");

        engine.stall = true;
        q.add(torrentGame("C", magnet));
        int c = idOf(q, "C");
        check(waitFor([&] { auto x = entry(q, c); return x && x->peers == 3; }), "torrent cancel: downloading");
        q.cancel(c);
        check(waitFor([&] { return stateOf(q, c) == State::Canceled; }), "torrent cancel: canceled");
        check(engine.removedWith(true), "torrent cancel: data deleted");
        check(!exists(rom + "/.plunder-downloads/" + std::to_string(c)), "torrent cancel: work folder removed");
    }
    {   // a magnet whose file list never comes says so; files not in the torrent fail
        std::string rom = tempDir("t_wait");
        FakeNet net;
        FakeEngine engine;
        engine.reveal = false;
        auto h = net.hooks(rom);
        h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
        Downloads::Queue q(h, rom + "/queue.json", 1);
        q.add(torrentGame("W", magnet));
        int id = idOf(q, "W");
        check(waitFor([&] { auto e = entry(q, id); return e && e->status == "Looking for peers\xE2\x80\xA6"; }), "torrent wait: looking for peers");
        auto e = entry(q, id);
        check(e && Downloads::ProgressLine(*e) == "Looking for peers\xE2\x80\xA6", "torrent wait: progress line", e ? Downloads::ProgressLine(*e) : "");
        engine.found = 5;   // heard of some, none connected yet
        check(waitFor([&] { auto x = entry(q, id); return x && x->status == "Looking for peers\xE2\x80\xA6 (5 found)"; }),
              "torrent wait: says how many peers it found");
        q.remove(id);
        check(waitFor([&] { return !entry(q, id); }), "torrent wait: removed");

        engine.reveal = true;
        q.add(torrentGame("X", magnet, {"Pack/Other.gba"}));
        check(q.waitIdle(5000), "torrent missing: stops");
        auto x = entry(q, idOf(q, "X"));
        check(x && x->state == State::Failed && x->status == "The torrent doesn't have the chosen files.", "torrent missing: failed",
              x ? x->status : "");
        engine.error = "disk full";
        q.add(torrentGame("E", magnet));
        check(q.waitIdle(5000), "torrent error: stops");
        auto er = entry(q, idOf(q, "E"));
        check(er && er->state == State::Failed && er->status == "Torrent error: disk full", "torrent error: failed with why",
              er ? er->status : "");
    }
    {   // stuck on pieces it shares with files not chosen (Internet Archive): finished from the web seed
        // Pieces of 1024: 0-3 and the start of 4 are the game; 4 also holds the readme's start (shared).
        std::string game;
        for (int i = 0; i < 5000; ++i) game += (char)('a' + (i * 7 + i / 26) % 26);
        const std::string gameUrl = "https://seed.example/items/Pack/Game%20%28USA%29.gba";
        auto setUp = [&](FakeEngine& engine) {
            engine.content = {{"Pack/Game (USA).gba", game}, {"Pack/Readme.txt", std::string(700, 'r')}};
            engine.pieceLength = 1024;
            engine.stuck = {2, 4};   // 2 is the game's own (checked against its hash), 4 is shared
            engine.seeds = {"http://mirror.example/items/", "udp://not.a.seed/", "https://seed.example/items/"};
        };
        {
            std::string rom = tempDir("t_webseed");
            FakeNet net;
            net.files[gameUrl] = game;
            FakeEngine engine;
            setUp(engine);
            auto h = net.hooks(rom);
            h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
            Downloads::Queue q(h, rom + "/queue.json", 1);
            q.add(torrentGame("S", magnet, {"Pack/Game (USA).gba"}));
            const int id = idOf(q, "S");
            check(q.waitIdle(10000), "web seed: finishes");
            checkState(q, id, State::Done, "web seed: done");
            check(readFile(rom + "/Game (USA).gba") == game, "web seed: the whole game, the stuck pieces filled in");
            check(!exists(rom + "/Readme.txt"), "web seed: only the chosen file");
            std::lock_guard<std::mutex> l(net.m);
            const auto& r = net.ranges;
            check(std::find(r.begin(), r.end(), gameUrl + " 0+1024") != r.end(), "web seed: a piece of its own checked first",
                  r.empty() ? "" : r[0]);
            check(std::find(r.begin(), r.end(), gameUrl + " 2048+1024") != r.end() &&
                  std::find(r.begin(), r.end(), gameUrl + " 4096+904") != r.end(), "web seed: only the missing bytes fetched");
            check(std::none_of(r.begin(), r.end(), [](const std::string& x) { return x.find("Readme") != std::string::npos; }),
                  "web seed: nothing of the files not chosen");
        }
        {   // the seed's copy isn't the torrent's (same size, other bytes): refused, it keeps waiting
            std::string rom = tempDir("t_webseed_changed");
            FakeNet net;
            std::string changed = game;
            changed[100] = '#';
            net.files[gameUrl] = changed;
            FakeEngine engine;
            setUp(engine);
            auto h = net.hooks(rom);
            h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
            Downloads::Queue q(h, rom + "/queue.json", 1);
            q.add(torrentGame("C", magnet, {"Pack/Game (USA).gba"}));
            const int id = idOf(q, "C");
            check(waitFor([&] { std::lock_guard<std::mutex> l(net.m); return !net.ranges.empty(); }), "web seed changed: asked");
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            checkState(q, id, State::Downloading, "web seed changed: still downloading");
            check(!exists(rom + "/Game (USA).gba"), "web seed changed: nothing installed");
            {
                std::lock_guard<std::mutex> l(net.m);
                check(net.ranges.size() == 1, "web seed changed: tried once, only the check", std::to_string(net.ranges.size()));
            }
            q.cancel(id);
            check(waitFor([&] { return stateOf(q, id) == State::Canceled; }), "web seed changed: canceled");
        }
        {   // the seed's file is another size: refused before fetching anything
            std::string rom = tempDir("t_webseed_size");
            FakeNet net;
            net.files[gameUrl] = game + "more";
            FakeEngine engine;
            setUp(engine);
            auto h = net.hooks(rom);
            h.torrents = [&engine] { return (Torrent::Engine*)&engine; };
            Downloads::Queue q(h, rom + "/queue.json", 1);
            q.add(torrentGame("Z", magnet, {"Pack/Game (USA).gba"}));
            const int id = idOf(q, "Z");
            check(waitFor([&] { std::lock_guard<std::mutex> l(net.m); return net.sizeCalls > 0; }), "web seed size: asked its size");
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            checkState(q, id, State::Downloading, "web seed size: still downloading");
            std::lock_guard<std::mutex> l(net.m);
            check(net.ranges.empty(), "web seed size: no bytes fetched");
        }
    }
    {   // no engine in this build: fails at once, saved torrent fields survive a restart
        std::string rom = tempDir("t_none");
        FakeNet net;
        {
            Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
            Downloads::Entry e = torrentGame("N", magnet, {"Pack/Game (USA).gba"});
            e.torrentSkip = {"fg-optional-"};
            q.add(e);
            auto n = entry(q, idOf(q, "N"));
            check(n && n->state == State::Failed && n->status.find("Torrents aren't available") == 0, "torrent none: failed",
                  n ? n->status : "");
        }
        {
            Downloads::Queue q(net.hooks(rom), rom + "/queue.json", 1);
            q.load();
            auto n = entry(q, idOf(q, "N"));
            check(n && n->torrent && n->torrentSource == magnet && n->torrentWanted.size() == 1 &&
                  n->torrentWanted[0] == "Pack/Game (USA).gba", "torrent none: torrent fields saved and loaded");
            check(n && n->torrentSkip.size() == 1 && n->torrentSkip[0] == "fg-optional-", "torrent none: skipped names saved and loaded");
        }
    }
}

int main() {
    testSiteCheck();
    testFuckingFast();
    testSiteOutcome();
    testResume();
    testInstall();
    testInstallSet();
    testQueue();
    testQueueFixes();
    testUninstall();
    testLibrary();
    testArtPackEntries();
    testGameParts();
    testUnpackTogether();
    testDownloadsScreenLogic();
    testTorrentQueue();
    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
