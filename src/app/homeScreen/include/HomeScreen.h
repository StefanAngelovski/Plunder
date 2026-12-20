#pragma once
// Home, the start screen: a hero (the current download, the last game opened, or "Pick a
// site" on first run) above rows of games: Downloading, Recently added on your sites,
// Continue browsing. Drawn on the UI kit; never waits on the network (the Recently added
// row fills in when MenuApplication's background load answers).
//
// HomeScreen.cpp: data, focus, input, rows. HomeHero.cpp: the header and the hero.
#include <functional>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "../../Screen.h"
#include "../HomeCovers.h"
#include "../HomeModel.h"
#include "../../../ui/Grid.h"

class HomeScreen : public Screen {
public:
    struct Actions {
        // The game page (A on a card, Details). cover: Home's texture of it, borrowed (may be nullptr).
        std::function<void(const ListItem& game, SDL_Texture* cover)> openGame;
        std::function<void()> openSites;
        // Start loading the newest games of `site` (the console of the user's last game there).
        // Answered later with setRecentlyAdded, or recentlyAddedDropped if the result was dropped.
        std::function<void(const std::string& site, const std::string& consoleName)> loadRecentlyAdded;
    };
    HomeScreen(const ui::RecentGames* recent, Actions actions);

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool atTopEdge() const override;
    bool dragX(int dxPixels) override;
    void dragXEnd(float vx) override;

    void setRecentlyAdded(const std::string& site, std::vector<ListItem> games);
    void recentlyAddedDropped();

private:
    enum class Section { Hero, Downloading, Added, Continue };
    struct Metrics {
        int headerCy, contentTop, heroH, sectionGap, headingGap;
        int cover, coverGap, dlW, dlH;
    };
    static Metrics metrics();

    const ui::RecentGames* recent_;
    Actions actions_;
    HomeModel model_;
    Uint32 builtAt_ = 0;
    size_t recentSeen_ = (size_t)-1;
    long long recentTop_ = -1;
    unsigned recentRev_ = 0;   // RecentGames::revision() at the last rebuild (a game's art came in)
    void rebuild(bool force);

    // Recently added: the site it was loaded for; a load runs / ran for loadSite_.
    std::string addedSite_, loadSite_;
    std::vector<ListItem> added_;
    bool loading_ = false;
    Uint32 answeredAt_ = 0, renderedAt_ = 0;   // the last answer; the last frame Home drew
    void maybeLoadAdded();

    HomeCovers covers_;
    Uint32 sweptAt_ = 0;

    // Focus: a section; in the hero, one of its buttons.
    Section focus_ = Section::Hero;
    int heroButton_ = 0;
    ui::Row rows_[3];   // Downloading, Added, Continue
    ui::Row& rowOf(Section s) { return rows_[(int)s - 1]; }
    std::vector<Section> sections() const;   // the ones shown, top to bottom
    int rowCount(Section s) const;
    void moveSection(int delta);
    void focusSection(Section s);

    // Vertical scroll of everything under the header (units).
    float scroll_ = 0, scrollTarget_ = 0, maxScroll_ = 0;
    Uint32 scrollTick_ = 0;
    Uint32 draggedAt_ = 0;   // a finger last scrolled the page
    bool settle_ = false;    // after a drag: come to rest on whole rows
    struct Placed { Section s; int top, bottom; };   // in content units (scroll 0)
    std::vector<Placed> placed_;
    void revealFocus();
    int viewTop() const;
    int viewBottom() const;
    int dragRow_ = -1;   // the row a sideways drag moves

    // Hero (HomeHero.cpp).
    // opensPage: what a tap on the hero's picture does too (the game page, or Rom Sites).
    struct HeroButton { std::string label; Uint32 icon; bool primary; bool opensPage; std::function<void(MenuSystem&)> run; };
    std::vector<HeroButton> heroButtons();
    void drawHeader(SDL_Renderer* r, int off);
    void drawHero(SDL_Renderer* r, SDL_Rect box);
    // The hero's words, x..x+w from y; at most maxH tall. Returns the height (draw = false: only measures).
    int heroText(SDL_Renderer* r, int x, int y, int w, int maxH, bool draw);
    std::string heroCoverUrl() const;
    void openDownloadGame(const Downloads::Entry& e);
    void openRecent(const ui::RecentGame& g);

    // Rows (HomeScreen.cpp).
    void drawSection(SDL_Renderer* r, Section s, int top, int clipBottom);
    std::string sectionTitle(Section s) const;
    void activate(Section s, int index, MenuSystem& menuSystem);
};
