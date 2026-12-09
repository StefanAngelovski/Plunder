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
}  // namespace

int main() {
    testResume();
    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
