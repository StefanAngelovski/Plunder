#include "include/MenuSystem.h"
#include "../../utils/include/Touch.h"
#include "../screenListing/include/OnscreenKeyboard.h"
#include "../downloadsScreen/DownloadsOverlay.h"

MenuSystem::MenuSystem(SDL_Renderer* r, TTF_Font* f) : renderer(r), font(f) {}
void MenuSystem::pushScreen(std::shared_ptr<Screen> screen) { screenStack.push_back(screen); }
void MenuSystem::popScreen() { if (screenStack.size() > 1) screenStack.pop_back(); }
void MenuSystem::replaceScreen(std::shared_ptr<Screen> screen) { if (!screenStack.empty()) screenStack.pop_back(); screenStack.push_back(screen); }
void MenuSystem::render() {
    const Uint32 t0 = SDL_GetTicks();
    Touch::BeginFrame();
    if (!screenStack.empty()) screenStack.back()->render(renderer, font);
    DownloadsOverlay::Draw(renderer);
    OnscreenKeyboard::EndFrame();
    drawMs_ = (float)(SDL_GetTicks() - t0);   // drawing only: no vsync wait, no screenshot save
    if (beforePresent_) beforePresent_();   // the screenshot harness reads the finished frame here
    SDL_RenderPresent(renderer);
}
void MenuSystem::handleInput(const SDL_Event& e) {
    if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
        if (e.cbutton.button == DownloadsOverlay::kOpenDownloadsButton) {   // the downloads pill was tapped
            if (e.type == SDL_CONTROLLERBUTTONDOWN) openDownloads();
            return;
        }
    }
    if (!screenStack.empty()) screenStack.back()->handleInput(e, *this);
}
bool MenuSystem::isRunning() const { return !screenStack.empty(); }
SDL_Renderer* MenuSystem::getRenderer() const { return renderer; }