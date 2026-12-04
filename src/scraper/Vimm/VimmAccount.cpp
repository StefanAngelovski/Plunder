#include "include/VimmAccount.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sys/stat.h>

namespace VimmAccount {

namespace {
const char* kSessionFile = "vimm_session.txt";
std::mutex g_mutex;
bool g_loaded = false, g_hasSession = false;
int g_generation = 0;

void loadLocked() {
    if (g_loaded) return;
    g_loaded = true;
    std::ifstream f(kSessionFile);
    for (std::string line; std::getline(f, line);)
        if (line.find("\tPHPSESSID\t") != std::string::npos) g_hasSession = true;
}

std::string host(const std::string& url) {
    const std::string https = "https://";
    if (url.compare(0, https.size(), https) != 0) return "";
    size_t end = url.find_first_of("/?#:", https.size());
    std::string h = url.substr(https.size(), end == std::string::npos ? std::string::npos : end - https.size());
    for (auto& c : h) c = (char)std::tolower((unsigned char)c);
    return h;
}
}  // namespace

std::string ParseSessionId(const std::string& input) {
    std::string s = input;
    const std::string key = "PHPSESSID";
    size_t at = s.find(key);
    if (at != std::string::npos) {
        size_t start = s.find_first_not_of(" =:\t", at + key.size());
        s = start == std::string::npos ? "" : s.substr(start);
        s = s.substr(0, s.find_first_of("; \t\r\n"));
    }
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    s = b == std::string::npos ? "" : s.substr(b, e - b + 1);
    // PHP session ids: letters, digits, '-' and ',' (22-256 characters).
    if (s.size() < 22 || s.size() > 256) return "";
    for (char c : s)
        if (!std::isalnum((unsigned char)c) && c != '-' && c != ',') return "";
    return s;
}

bool SetSession(const std::string& input, std::string& error) {
    std::string id = ParseSessionId(input);
    if (id.empty()) {
        error = "That doesn't look like a session code (the PHPSESSID value, e.g. 32 letters and digits).";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string tmp = std::string(kSessionFile) + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        // Netscape cookie file: domain, subdomains, path, https only, expiry (0 = session), name, value.
        f << "# Netscape HTTP Cookie File\nvimm.net\tFALSE\t/\tTRUE\t0\tPHPSESSID\t" << id << "\n";
        if (!f) { error = "Couldn't save the session."; return false; }
    }
    chmod(tmp.c_str(), 0600);
    if (std::rename(tmp.c_str(), kSessionFile) != 0) { error = "Couldn't save the session."; return false; }
    g_loaded = g_hasSession = true;
    ++g_generation;
    return true;
}

void Clear() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::remove(kSessionFile);
    g_loaded = true;
    g_hasSession = false;
}

bool HasSession() {
    std::lock_guard<std::mutex> lock(g_mutex);
    loadLocked();
    return g_hasSession;
}

int Generation() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_generation;
}

bool IsVimmUrl(const std::string& url) {
    std::string h = host(url);
    const std::string domain = "vimm.net";
    return h == domain || (h.size() > domain.size() && h.compare(h.size() - domain.size() - 1, domain.size() + 1, "." + domain) == 0);
}

std::string CookieFileFor(const std::string& url) {
    return host(url) == "vimm.net" && HasSession() ? kSessionFile : "";
}

}  // namespace VimmAccount
