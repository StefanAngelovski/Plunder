#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

class MenuSystem;

class Screen {
public:
    virtual ~Screen() {}
    virtual void render(SDL_Renderer* renderer, TTF_Font* font) = 0;
    virtual void handleInput(const SDL_Event& e, MenuSystem& menuSystem) = 0;
    // A tapped item, registered with Touch::AddItem(rect, id) while rendering.
    virtual void handleTap(int id, MenuSystem& menuSystem) { (void)id; (void)menuSystem; }
    // A finger dragged the content by `dyPixels` (UI pixels, + = down). False if
    // the screen doesn't scroll by pixels (the drag then becomes D-pad presses).
    virtual bool scrollBy(int dyPixels) { (void)dyPixels; return false; }
    // A finger on the scrollbar: show the part of the list at `fraction` (0 = top,
    // 1 = bottom). False if the screen has no draggable scrollbar.
    virtual bool scrollToFraction(float fraction) { (void)fraction; return false; }
    // Horizontal finger drag (UI pixels, + = finger moved right). False if the
    // screen doesn't follow drags sideways (a flick then becomes D-pad presses).
    virtual bool dragX(int dxPixels) { (void)dxPixels; return false; }
    // A finger went down at (x, y) (UI pixels): before any dragX, so a screen can tell which
    // part of it a sideways drag started on.
    virtual void touchDown(int x, int y) { (void)x; (void)y; }
    // The finger lifted after dragX; `vx` = its speed in UI pixels per second.
    virtual void dragXEnd(float vx) { (void)vx; }
    // Called every frame before render (continuous input such as the analog stick).
    virtual void tick() {}
    // The focus is on the screen's top row, so Up has nowhere to go here: on a PC window it goes
    // up into the top bar (MenuSystem).
    virtual bool atTopEdge() const { return false; }
};
