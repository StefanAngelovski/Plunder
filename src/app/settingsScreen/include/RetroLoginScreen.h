#pragma once
#include <memory>
#include <mutex>
#include <string>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"

// Settings -> RetroAchievements: sign in (username + password, as in RetroArch) or out.
// Signing in runs in the background; only the token it returns is stored, never the password.
class RetroLoginScreen : public Screen {
public:
    RetroLoginScreen();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;

private:
    // Shared with the login thread, which may finish after the screen is closed.
    struct Status {
        std::mutex mutex;
        bool busy = false;
        bool error = false;
        std::string message;
    };

    void startLogin();
    int rowCount() const;   // signed out: username, password, button; signed in: button

    std::shared_ptr<Status> status_ = std::make_shared<Status>();
    std::string user_, password_;
    int focus_ = 0;
    bool keyboardOpen_ = false;
    OnscreenKeyboard keyboard_;
};
