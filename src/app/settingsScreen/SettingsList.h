#pragma once
// A grouped list of settings on the UI kit: per group a heading, then its rows (ui::ListRow),
// each with its control inline: a segmented choice, a toggle, colour swatches, a chevron
// (opens a screen) or a button. The screen gives the rows every frame (setGroups) and acts
// on the Changes the list hands back. Focus is kept by row key, so it stays on the same
// row when the layout changes (interface size, rotation) or rows come and go.
//
// Controller: Up/Down move; Left/Right and L/R change a choice / swatch / toggle; A cycles
// it, flips a toggle, or opens / presses the row. Touch: tap a segment, swatch or toggle
// directly, tap a row to open it (a row cut by the band's edge only scrolls into view); drag to scroll. On wide screens (Handheld, TV) a sidebar
// lists the groups (the focused row's is lit; tapping one goes there).
// Everything that scrolls stays inside the band given to render (R17): clipped to it, and
// touch targets only count for their part inside it.
#include <string>
#include <vector>
#include <SDL2/SDL.h>

class SettingsList {
public:
    enum class Kind { Choice, Toggle, Swatches, Open, Button, Slider };   // Slider: options as steps on a track
    struct Item {
        int key = 0;                       // the caller's id for the row
        std::string title, sub;
        Kind kind = Kind::Open;
        std::vector<std::string> options;  // Choice
        std::vector<SDL_Color> swatches;   // Swatches
        int selected = 0;                  // Choice, Swatches: the chosen option
        bool on = false;                   // Toggle
        std::string value;                 // Open: shown before the chevron ("Plunder")
        std::string button;                // Button: its label ("" = none, e.g. while busy)
        SDL_Color subColor{0, 0, 0, 0};    // a tinted second line (a > 0)
    };
    struct Group {
        std::string name;
        std::vector<Item> items;
    };
    // What the user did to a row: a new value (Choice, Swatches: the option; Toggle: 0/1),
    // or activate (Open, Button: A or a tap).
    struct Change {
        int key = 0;
        Kind kind = Kind::Open;
        int value = 0;
        bool activate = false;
    };

    // Touch ids the list uses: [kTapFirst, kTapLast]. The screen keeps its own below.
    static constexpr int kTapFirst = 2000, kTapLast = 9999;

    void setGroups(std::vector<Group> groups);
    // Draws the list (and the sidebar on wide screens) in `band`. interactive = false while
    // a dialog covers it: no focus, no touch targets.
    void render(SDL_Renderer* r, SDL_Rect band, bool interactive);

    // A controller button (SDL_CONTROLLERBUTTONDOWN). True if the list used it; `out` is
    // filled (and true returned by changed()) when a row's value changed or it was activated.
    bool handle(const SDL_Event& e, Change& out, bool& changed);
    // A tap on one of the list's ids. True if it was the list's; `changed` as above.
    bool tap(int id, Change& out, bool& changed);
    bool scrollBy(int dyPixels);
    bool scrollToFraction(float fraction);

    int focusedKey() const { return focusKey_; }
    const Item* focusedItem() const;
    void setFocusedKey(int key);
    // Scrolls so that the row with `key` is in view at the next render (screenshots).
    void revealKey(int key) { setFocusedKey(key); }

private:
    struct Placed { int group, item; int top, height; bool tall; };
    void layout(int width);
    int focusIndex() const;              // into flat_ (-1: none)
    void moveFocus(int delta);
    Item* itemAt(int flatIndex);
    void drawItem(SDL_Renderer* r, const Item& it, SDL_Rect row, bool tall, bool focused, int tapBase, bool tappable);
    void drawSidebar(SDL_Renderer* r, SDL_Rect area, bool interactive);
    int controlWidth(const Item& it, int rowW) const;

    std::vector<Group> groups_;
    std::vector<std::pair<int, int>> flat_;   // (group, item) of every row, in order
    std::vector<Placed> placed_;              // flat_'s rows laid out (content coordinates)
    std::vector<int> headTops_;               // per group: its heading's top
    int contentH_ = 0;
    int focusKey_ = -1;
    float scroll_ = 0, maxScroll_ = 0;
    bool reveal_ = true;                      // bring the focused row into view at the next render
    SDL_Rect lastBand_{0, 0, 0, 0};
    int lastCls_ = -1;
    // The layout (placed_, contentH_) is redone only when the rows' texts, the width or the size class change.
    std::string layoutSig_;
    bool layoutDirty_ = true;
    int laidW_ = -1, laidCls_ = -1;
};
