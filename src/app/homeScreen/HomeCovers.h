#pragma once
// Home's pictures: covers by URL (site covers, downloaded once into the image cache) or
// local path (cover packs, fixtures), loaded on a background thread and made into
// textures on the render thread. Also the hero's "wash": a tiny blurred copy of a cover,
// darkened toward where the hero's text sits, stretched over the hero.
#include <map>
#include <memory>
#include <set>
#include <string>
#include <SDL2/SDL.h>

class HomeCovers {
public:
    HomeCovers();
    ~HomeCovers();
    HomeCovers(const HomeCovers&) = delete;
    HomeCovers& operator=(const HomeCovers&) = delete;

    // The cover's texture, or nullptr while it loads (it is asked for in the background) or if it can't be had.
    SDL_Texture* get(SDL_Renderer* renderer, const std::string& url);
    // The hero's wash of a cover that get() has loaded: darkened from the left (landscape:
    // text on the left) or toward the bottom (portrait: text below). nullptr until loaded.
    SDL_Texture* wash(SDL_Renderer* renderer, const std::string& url, bool fromLeft);
    // The same shade over the sharp, full-size picture (the game's wide art, not its cover):
    // nullptr until get() has loaded it, or without render targets.
    SDL_Texture* shaded(SDL_Renderer* renderer, const std::string& url, bool fromLeft);
    // Turns finished loads into textures. Once a frame, before drawing.
    void pump(SDL_Renderer* renderer);
    // Frees textures not asked for since the last sweep (call while nothing borrows them).
    void sweep();

private:
    struct Shared;
    std::shared_ptr<Shared> s_;
    struct Pic {
        SDL_Texture* tex = nullptr;
        SDL_Surface* small = nullptr;   // the blurred thumbnail the wash is made from
        SDL_Texture* wash[2] = {nullptr, nullptr};
        SDL_Texture* shade[2] = {nullptr, nullptr};
        bool used = true;
        Uint32 failedAt = 0;   // tex == nullptr: when the load failed (tried again kRetryMs later)
    };
    std::map<std::string, Pic> pics_;   // loaded (tex may be nullptr: failed)
    std::set<std::string> asked_;       // loading
    void drop(Pic& p);
};
