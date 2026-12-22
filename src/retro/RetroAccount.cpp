#include "RetroAccount.h"
#include "RetroAchievements.h"

#include "../net/Http.h"
#include "../Version.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>

namespace Retro {

namespace {
const char* kLoginFile = "retroachievements_login.txt";
std::mutex g_mutex;
bool g_loaded = false, g_expired = false;
Account g_account;

void loadLocked() {
    if (g_loaded) return;
    g_loaded = true;
    if (!LoadAccount(kLoginFile, g_account)) g_account = Account{};
}

std::string formEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}
}  // namespace

bool SaveAccount(const std::string& path, const Account& a) {
    for (const std::string* s : {&a.user, &a.token})
        if (s->empty() || s->find_first_of("\r\n") != std::string::npos) return false;
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        f << "user=" << a.user << "\ntoken=" << a.token << "\nscore=" << a.score << "\n";
        if (!f) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool LoadAccount(const std::string& path, Account& a) {
    std::ifstream f(path);
    if (!f) return false;
    Account r;
    for (std::string line; std::getline(f, line);) {
        if (line.rfind("user=", 0) == 0) r.user = line.substr(5);
        else if (line.rfind("token=", 0) == 0) r.token = line.substr(6);
        else if (line.rfind("score=", 0) == 0) r.score = std::atoi(line.c_str() + 6);
    }
    if (r.user.empty() || r.token.empty()) return false;
    a = r;
    return true;
}

std::string UserAgent() { return std::string("Plunder/") + PLUNDER_VERSION; }

bool LogIn(const std::string& user, const std::string& password, std::string& error) {
    if (user.empty() || password.empty()) { error = "Enter your RetroAchievements username and password."; return false; }
    Http::Request req;
    req.url = "https://retroachievements.org/dorequest.php";
    req.postData = "r=login2&u=" + formEncode(user) + "&p=" + formEncode(password);
    req.userAgent = UserAgent();
    req.timeoutSeconds = 20;
    req.failOnHttpError = false;   // a wrong password is an HTTP error with a message in the body
    const Http::Response res = Http::Fetch(req);
    Account a;
    if (!ParseLogin(res.body, a.user, a.token, a.score, error)) return false;
    std::lock_guard<std::mutex> l(g_mutex);
    g_loaded = true;
    g_expired = false;
    g_account = a;
    if (!SaveAccount(kLoginFile, a)) { error = "Signed in, but Plunder couldn't save it."; return false; }
    return true;
}

void LogOut() {
    std::lock_guard<std::mutex> l(g_mutex);
    g_loaded = true;
    g_account = Account{};
    std::remove(kLoginFile);
}

bool IsLoggedIn() {
    std::lock_guard<std::mutex> l(g_mutex);
    loadLocked();
    return !g_account.token.empty();
}

Account CurrentAccount() {
    std::lock_guard<std::mutex> l(g_mutex);
    loadLocked();
    return g_account;
}

void SignInExpired() {
    std::lock_guard<std::mutex> l(g_mutex);
    g_loaded = true;
    g_expired = true;
    g_account = Account{};
    std::remove(kLoginFile);
}

bool SignInHasExpired() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_expired;
}

}  // namespace Retro
