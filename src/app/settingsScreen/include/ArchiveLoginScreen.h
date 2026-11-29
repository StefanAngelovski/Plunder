#pragma once
#include <memory>
#include <mutex>
#include <string>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"

// Settings -> Internet Archive: log in (email + password) or out.
// Logging in runs in the background; the password is never stored.
class ArchiveLoginScreen : public Screen {
public:
    ArchiveLoginScreen();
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
    int rowCount() const;   // logged out: email, password, button; logged in: button

    std::shared_ptr<Status> status_ = std::make_shared<Status>();
    std::string email_, password_;
    int focus_ = 0;
    bool keyboardOpen_ = false;
    OnscreenKeyboard keyboard_;
};
