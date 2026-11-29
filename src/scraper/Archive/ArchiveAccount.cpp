#include "include/ArchiveAccount.h"

#include "../engine/Url.h"
#include "../../utils/include/HttpUtils.h"

#include <json-c/json.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace ArchiveAccount {

namespace {
const char* kLoginFile = "archive_login.txt";
const char* kLoginUrl = "https://archive.org/services/xauthn/?op=login";
std::mutex g_mutex;
// Login state, read from the file once and then kept in memory.
bool g_loaded = false, g_loggedIn = false;
std::string g_screenName;

void loadLocked() {
    if (g_loaded) return;
    g_loaded = true;
    std::ifstream f(kLoginFile);
    const std::string tag = "# plunder-screenname: ";
    for (std::string line; std::getline(f, line);) {
        if (line.compare(0, tag.size(), tag) == 0) g_screenName = line.substr(tag.size());
        else if (line.find("\tlogged-in-sig\t") != std::string::npos) g_loggedIn = true;
    }
}

std::string jsonString(json_object* obj, const char* key) {
    json_object* v = nullptr;
    return obj && json_object_object_get_ex(obj, key, &v) && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}

bool isArchiveHost(const std::string& url) {
    const std::string https = "https://";
    if (url.compare(0, https.size(), https) != 0) return false;
    size_t end = url.find_first_of("/?#", https.size());
    std::string host = url.substr(https.size(), end == std::string::npos ? std::string::npos : end - https.size());
    const std::string domain = "archive.org";
    return host == domain || (host.size() > domain.size() && host.compare(host.size() - domain.size() - 1, domain.size() + 1, "." + domain) == 0);
}
}  // namespace

bool ParseLoginResponse(const std::string& json, std::string& cookieFile, std::string& screenName, std::string& error) {
    json_object* root = json_tokener_parse(json.c_str());
    if (!root) { error = "Internet Archive didn't answer. Check your connection."; return false; }
    json_object *success = nullptr, *values = nullptr, *cookies = nullptr;
    bool ok = json_object_object_get_ex(root, "success", &success) && json_object_get_boolean(success);
    json_object_object_get_ex(root, "values", &values);
    if (!ok) {
        std::string reason = jsonString(values, "reason");
        if (reason == "account_not_found") error = "No Internet Archive account uses that email.";
        else if (reason == "account_bad_password" || reason == "bad_login") error = "Wrong password.";
        else if (reason == "account_not_verified") error = "Verify your email address first (see IA's email).";
        else if (reason == "account_locked") error = "This account is locked.";
        else error = reason.empty() ? "Login failed." : "Login failed (" + reason + ").";
        json_object_put(root);
        return false;
    }
    json_object_object_get_ex(values, "cookies", &cookies);
    // Values may carry cookie attributes ("value; expires=…; path=/"): keep the value.
    auto cookieValue = [&](const char* name) {
        std::string v = jsonString(cookies, name);
        v = v.substr(0, v.find(';'));
        size_t b = v.find_first_not_of(' '), e = v.find_last_not_of(' ');
        return b == std::string::npos ? std::string() : v.substr(b, e - b + 1);
    };
    std::string user = cookieValue("logged-in-user"), sig = cookieValue("logged-in-sig");
    screenName = jsonString(values, "screenname");
    json_object_put(root);
    if (user.empty() || sig.empty()) { error = "Login failed (no session returned)."; return false; }
    // Netscape cookie file: domain, subdomains, path, https only, expiry (0 = session), name, value.
    std::ostringstream out;
    out << "# Netscape HTTP Cookie File\n# plunder-screenname: " << screenName << "\n";
    for (auto& kv : {std::make_pair("logged-in-user", user), std::make_pair("logged-in-sig", sig)})
        out << ".archive.org\tTRUE\t/\tTRUE\t0\t" << kv.first << "\t" << kv.second << "\n";
    cookieFile = out.str();
    return true;
}

bool LogIn(const std::string& email, const std::string& password, std::string& error) {
    if (email.empty() || password.empty()) { error = "Enter your email and password."; return false; }
    // The form goes through a private temp file so the password never appears
    // in a process's command line.
    char formPath[] = "/tmp/plunder-ia-XXXXXX";
    int fd = mkstemp(formPath);
    if (fd < 0) { error = "Couldn't create a temporary file."; return false; }
    std::string form = "email=" + Url::EncodeQuery(email) + "&password=" + Url::EncodeQuery(password);
    bool written = write(fd, form.data(), form.size()) == (ssize_t)form.size();
    close(fd);
    std::string response = written ? HttpUtils::postForm(kLoginUrl, formPath) : "";
    std::remove(formPath);

    std::string cookies, name;
    if (!ParseLoginResponse(response, cookies, name, error)) return false;
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string tmp = std::string(kLoginFile) + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << cookies;
        if (!f) { error = "Couldn't save the login."; return false; }
    }
    chmod(tmp.c_str(), 0600);
    if (std::rename(tmp.c_str(), kLoginFile) != 0) { error = "Couldn't save the login."; return false; }
    g_loaded = g_loggedIn = true;
    g_screenName = name;
    return true;
}

void LogOut() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::remove(kLoginFile);
    g_loaded = true;
    g_loggedIn = false;
    g_screenName.clear();
}

bool IsLoggedIn() {
    std::lock_guard<std::mutex> lock(g_mutex);
    loadLocked();
    return g_loggedIn;
}

std::string ScreenName() {
    std::lock_guard<std::mutex> lock(g_mutex);
    loadLocked();
    return g_loggedIn ? g_screenName : "";
}

std::string CookieFileFor(const std::string& url) {
    return isArchiveHost(url) && IsLoggedIn() ? kLoginFile : "";
}

}  // namespace ArchiveAccount
