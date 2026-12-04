#pragma once
#include <string>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"

// Settings -> Vimm's Lair: the session that gets past the site's human check
// (VimmAccount). Android: pass the check in the web view. Everywhere: type the
// session code from a browser that passed it, or forget the saved session.
class VimmSessionScreen : public Screen {
public:
    VimmSessionScreen();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    void tick() override;

private:
    enum Row { kCheck, kCode, kForget };
    std::vector<Row> rows() const;
    void activate(Row row);
    void saveCode();

    int focus_ = 0;
    bool keyboardOpen_ = false;
    bool browserOpen_ = false;
    std::string code_;
    std::string message_;
    bool error_ = false;
    OnscreenKeyboard keyboard_;
};
