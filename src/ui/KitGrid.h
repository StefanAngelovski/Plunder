#pragma once
#include <string>
#include <vector>
#include "../app/Screen.h"
#include "Grid.h"

// ui::Row above a ui::Grid of fixture cards, for screenshots and trying focus and
// scrolling by hand (PLUNDER_START=kit-grid; kit-grid-scrolled starts with the focus
// deep in the grid). D-pad moves, Up from the grid reaches the row, A "opens" a card
// (shows its number), Down past the last card loads 12 more, B goes back.
class KitGridScreen : public Screen {
public:
    explicit KitGridScreen(bool scrolled);
    ~KitGridScreen() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool dragX(int dxPixels) override;

private:
    void loadCovers(SDL_Renderer* renderer);
    std::vector<SDL_Texture*> covers_;
    bool coversLoaded_ = false;
    ui::Grid grid_;
    ui::Row row_;
    int gridCount_ = 36, opened_ = -1;
    bool inRow_ = false, scrolledStart_ = false, started_ = false;
};
