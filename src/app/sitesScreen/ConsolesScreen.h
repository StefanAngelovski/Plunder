#pragma once
// The consoles of a site (or of All Sites): a grid of tiles with the console's icon, its name
// and its game count, and a "Search consoles" field (Y, or Up from the first row). A on a tile
// calls onOpen with the console's list item; the app loads its games.
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "SitesModel.h"
#include "../Screen.h"
#include "../screenListing/include/SearchBar.h"
#include "../../model/ListItem.h"
#include "../../ui/Grid.h"

class ConsolesScreen : public Screen {
public:
    // siteId: "Hexrom", "All Sites". note: the footer's "catalog updated 3 h ago" ("" = none).
    ConsolesScreen(std::string siteId, std::vector<ListItem> consoles, std::string note,
                   std::function<void(const ListItem&)> onOpen);
    ~ConsolesScreen() override;

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    void setTitle(std::string title) { title_ = std::move(title); }   // "Consoles" unless set

private:
    struct Entry { ListItem item; std::string name, line, iconKey; };
    std::string siteId_, note_, title_ = "Consoles";
    std::function<void(const ListItem&)> onOpen_;
    std::vector<Entry> all_, shown_;
    SearchBar bar_;
    ui::Grid grid_;
    std::map<std::string, SDL_Texture*> icons_;   // by Entry::iconKey (nullptr: none)

    void applySearch();
    SDL_Texture* iconOf(SDL_Renderer* r, const Entry& e);
    void drawTile(SDL_Renderer* r, int index, SDL_Rect box, bool focused);
    void open(int index);
};
