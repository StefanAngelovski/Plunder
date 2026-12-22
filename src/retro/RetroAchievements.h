#pragma once
// RetroAchievements without the network: which of its consoles a Plunder console is, matching a
// game page's title to its games, and reading its server's answers (dorequest.php, the API
// RetroArch and PPSSPP use). Pure: no I/O. RetroService does the fetching.
#include <optional>
#include <string>
#include <vector>

namespace Retro {

// RetroAchievements' console id for a Plunder console id ("GBA" -> 5); 0 = it has none.
int ConsoleFor(const std::string& plunderConsole);

// A game RetroAchievements has, from its console's list (r=systemgames).
struct GameRef {
    int id = 0;
    std::string title;
    int achievements = 0;
    int points = 0;
};
std::vector<GameRef> ParseSystemGames(const std::string& json);

// A title folded for comparing: tags in () and [] dropped, a leading "The" / ", The" dropped,
// accents taken off, then lowercase letters and digits only.
// "Legend of Zelda, The - A Link to the Past (USA)" -> "legendofzeldaalinktothepast".
std::string FoldTitle(const std::string& title);

// The game with this name (folded, see FoldTitle, and a trailing "Version" left out on both
// sides, as sites drop it: "Pokemon Emerald"; any of a "A | B" title's names) that has
// achievements. RetroAchievements' hacks, homebrew and the like ("~Hack~ ...") only match a
// title that is one too. nullopt: none.
std::optional<GameRef> MatchByName(const std::string& title, const std::vector<GameRef>& games);

struct Achievement {
    int id = 0;
    std::string title, description, badge;
    int points = 0;
    float rarity = 0, rarityHardcore = 0;   // % of the game's players who have it
};
struct GameSet {
    int id = 0;
    std::string title;
    std::vector<Achievement> achievements;  // the official ones, in RetroAchievements' order
};
// r=patch. false: error set; badToken when the sign-in has run out (sign in again).
bool ParsePatch(const std::string& json, GameSet& out, std::string& error, bool& badToken);
// r=login2. false: error set (the server's words, or a connection message).
bool ParseLogin(const std::string& json, std::string& user, std::string& token, int& score, std::string& error);
// r=unlocks: the achievement ids unlocked (empty on any error).
std::vector<int> ParseUnlocks(const std::string& json);
// r=gameid: the game a hash belongs to; 0 = none (or an error).
int ParseGameId(const std::string& json);
// True when an answer says the sign-in has run out.
bool IsBadToken(const std::string& json);

std::string BadgeUrl(const std::string& badge, bool locked);
std::string AchievementUrl(int id);
std::string GameUrl(int id);
int TotalPoints(const GameSet& set);

}  // namespace Retro
