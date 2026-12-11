#pragma once
#include <string>
#include <vector>
#include "../app/Screen.h"

// Every kit component in each state, for screenshots (PLUNDER_START=kit, kit-cards,
// kit-rows, kit-dialog, kit-touch). Covers come from the fixtures (fixtures/ui/covers).
// D-pad scrolls, Y opens the dialog, B goes back.
class KitGallery : public Screen {
public:
    // start: "" (top), or a section to scroll to: "controls", "cards", "rows"; "dialog"
    // opens the dialog.
    explicit KitGallery(const std::string& start);
    ~KitGallery() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;

private:
    void loadCovers(SDL_Renderer* renderer);
    std::vector<SDL_Texture*> covers_;
    bool coversLoaded_ = false;
    std::string startSection_;
    std::vector<std::pair<std::string, int>> anchors_;   // section -> content y
    float scroll_ = 0, target_ = 0, maxScroll_ = 0;
    Uint32 tick_ = 0;
    bool dialogOpen_ = false;
    int dialogFocus_ = 0;
};
