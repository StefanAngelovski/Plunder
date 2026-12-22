#pragma once
// The RetroAchievements sign-in (Settings -> RetroAchievements). Signing in sends the username
// and password once (r=login2, as RetroArch and PPSSPP do) for a token; the token, the username
// and the points are saved in retroachievements_login.txt next to the app. The password itself
// is never stored.
#include <string>

namespace Retro {

struct Account {
    std::string user, token;
    int score = 0;
};

// The sign-in file (tested on its own): false when it can't be written or a field has a line break.
bool SaveAccount(const std::string& path, const Account& account);
bool LoadAccount(const std::string& path, Account& account);

// The app's sign-in. LogIn blocks (a network request): call it off the UI thread.
bool LogIn(const std::string& user, const std::string& password, std::string& error);
void LogOut();
bool IsLoggedIn();
Account CurrentAccount();   // empty when signed out
// The server said the token has run out: signed out, with a note for Settings.
void SignInExpired();
bool SignInHasExpired();    // since the last sign-in

// User-Agent for every request to RetroAchievements.
std::string UserAgent();

}  // namespace Retro
