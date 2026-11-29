#pragma once
#include <string>

// Internet Archive login (Settings -> Internet Archive).
//
// Logging in exchanges the email and password for IA's session cookies,
// which are saved in archive_login.txt next to the app (a curl cookie file).
// The password itself is never stored. The cookies are sent only to
// archive.org hosts, and let the user download login-only items (ROM packs).
namespace ArchiveAccount {
    // Logs in; on failure returns false and a message for the user in `error`.
    bool LogIn(const std::string& email, const std::string& password, std::string& error);
    void LogOut();
    bool IsLoggedIn();
    // Account name shown in Settings ("@name"); empty when logged out.
    std::string ScreenName();
    // Cookie file to send with a request to `url`: the login file when logged in
    // and `url` is on archive.org, else empty.
    std::string CookieFileFor(const std::string& url);
    // The cookie file from a successful login response (json), for tests.
    bool ParseLoginResponse(const std::string& json, std::string& cookieFile, std::string& screenName, std::string& error);
}
