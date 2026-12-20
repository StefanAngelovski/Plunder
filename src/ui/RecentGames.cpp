#include "RecentGames.h"
#include <algorithm>
#include <cstdio>
#include <set>
#include <json-c/json.h>

namespace ui {
namespace {
std::string str(json_object* o, const char* key) {
    json_object* v = nullptr;
    return json_object_object_get_ex(o, key, &v) && json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
}
}  // namespace

void RecentGames::load(const std::string& path, const std::string& fixtureDir) {
    games_.clear();
    json_object* root = json_object_from_file(path.c_str());
    if (!root) return;
    json_object* list = nullptr;
    std::vector<RecentGame> read;
    if (json_object_is_type(root, json_type_object) && json_object_object_get_ex(root, "games", &list) &&
        json_object_is_type(list, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(list); ++i) {
            json_object* o = json_object_array_get_idx(list, i);
            if (!json_object_is_type(o, json_type_object)) continue;
            RecentGame g;
            g.gameUrl = str(o, "gameUrl");
            g.title = str(o, "title");
            g.site = str(o, "site");
            g.coverUrl = str(o, "coverUrl");
            g.consoleName = str(o, "consoleName");
            g.heroUrl = str(o, "heroUrl");
            json_object* at = nullptr;
            if (json_object_object_get_ex(o, "openedAt", &at)) g.openedAt = json_object_get_int64(at);
            for (std::string* u : {&g.coverUrl, &g.heroUrl})
                if (!fixtureDir.empty() && u->rfind("@DIR@", 0) == 0) *u = fixtureDir + u->substr(5);
            if (!g.gameUrl.empty()) read.push_back(std::move(g));
        }
    }
    json_object_put(root);
    // Newest first (the file may be in any order), each URL once, at most kMax.
    std::stable_sort(read.begin(), read.end(), [](const RecentGame& a, const RecentGame& b) { return a.openedAt > b.openedAt; });
    std::set<std::string> seen;
    for (auto& g : read) {
        if (games_.size() >= kMax) break;
        if (seen.insert(g.gameUrl).second) games_.push_back(std::move(g));
    }
}

bool RecentGames::save(const std::string& path) const {
    json_object* root = json_object_new_object();
    json_object_object_add(root, "version", json_object_new_int(1));
    json_object* list = json_object_new_array();
    for (const auto& g : games_) {
        json_object* o = json_object_new_object();
        json_object_object_add(o, "gameUrl", json_object_new_string(g.gameUrl.c_str()));
        json_object_object_add(o, "title", json_object_new_string(g.title.c_str()));
        json_object_object_add(o, "site", json_object_new_string(g.site.c_str()));
        json_object_object_add(o, "coverUrl", json_object_new_string(g.coverUrl.c_str()));
        json_object_object_add(o, "consoleName", json_object_new_string(g.consoleName.c_str()));
        if (!g.heroUrl.empty()) json_object_object_add(o, "heroUrl", json_object_new_string(g.heroUrl.c_str()));
        json_object_object_add(o, "openedAt", json_object_new_int64(g.openedAt));
        json_object_array_add(list, o);
    }
    json_object_object_add(root, "games", list);
    const std::string tmp = path + ".tmp";
    bool ok = json_object_to_file_ext(tmp.c_str(), root, JSON_C_TO_STRING_PRETTY) == 0;
    json_object_put(root);
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

void RecentGames::add(RecentGame game) {
    if (game.gameUrl.empty()) return;
    for (const auto& g : games_)
        if (g.gameUrl == game.gameUrl && game.heroUrl.empty()) game.heroUrl = g.heroUrl;
    ++revision_;
    games_.erase(std::remove_if(games_.begin(), games_.end(), [&](const RecentGame& g) { return g.gameUrl == game.gameUrl; }),
                 games_.end());
    games_.insert(games_.begin(), std::move(game));
    if (games_.size() > kMax) games_.resize(kMax);
}

bool RecentGames::setHero(const std::string& gameUrl, const std::string& heroUrl) {
    if (heroUrl.empty()) return false;
    for (auto& g : games_) {
        if (g.gameUrl != gameUrl) continue;
        if (g.heroUrl == heroUrl) return false;
        g.heroUrl = heroUrl;
        ++revision_;
        return true;
    }
    return false;
}

}  // namespace ui
