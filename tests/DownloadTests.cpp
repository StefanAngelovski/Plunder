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
}  // namespace

int main() {
    testResume();
    testInstall();
    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
