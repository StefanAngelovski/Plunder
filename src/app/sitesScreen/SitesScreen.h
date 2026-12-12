#pragma once
// Rom Sites: the All Sites banner on top, a grid of site cards (logo, name, what it offers)
// under it. A opens a site's consoles (or every site's, for the banner).
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "SitesModel.h"
#include "../Screen.h"
#include "../../ui/Grid.h"

class SitesScreen : public Screen {
public:
    struct Site { std::string id, line, logoPath; };
    struct Info {
        std::vector<Site> sites;
        size_t allConsoles = 0, allGames = 0;   // 0 = the catalog isn't loaded
    };
    SitesScreen(Info info, std::function<void()> openAll, std::function<void(size_t)> openSite);
    ~SitesScreen() override;

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;

private:
    Info info_;
    std::function<void()> openAll_;
    std::function<void(size_t)> openSite_;
    ui::Row hero_;     // the All Sites banner: one item
    ui::Grid grid_;
    bool inGrid_ = false;
    std::map<std::string, SDL_Texture*> logos_;   // by path (nullptr: none)
    SDL_Texture* logo(SDL_Renderer* r, const std::string& path);
    void drawHero(SDL_Renderer* r, SDL_Rect box, bool focused);
    void drawSite(SDL_Renderer* r, int index, SDL_Rect box, bool focused);
};
