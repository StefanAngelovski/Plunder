#include "KitGallery.h"
#include <algorithm>
#include <cmath>
#include <SDL2/SDL_image.h>
#include "Components.h"
#include "Layout.h"
#include "Type.h"
#include "../app/ControllerButtons.h"
#include "../app/menuApp/include/MenuSystem.h"
#include "../platform/Platform.h"
#include "../utils/include/Theme.h"

using namespace UiUtils;

namespace {
constexpr int kOpenDialog = 50, kBack = 60, kDialogButtons = 100;

const char* className(ui::SizeClass c) {
    switch (c) {
        case ui::SizeClass::Compact: return "Compact";
        case ui::SizeClass::TV: return "TV";
        case ui::SizeClass::Portrait: return "Portrait";
        default: return "Handheld";
    }
}

// Left to right, wrapping at `right`.
struct Flow {
    int left, right, gap, x, y, rowH = 0;
    Flow(int l, int r, int top, int g) : left(l), right(r), gap(g), x(l), y(top) {}
    SDL_Point place(int w, int h) {
        if (x > left && x + w > right) { x = left; y += rowH + gap; rowH = 0; }
        SDL_Point p{x, y};
        x += w + gap;
        rowH = std::max(rowH, h);
        return p;
    }
    int bottom() const { return y + rowH; }
};
}  // namespace

KitGallery::KitGallery(const std::string& start) : startSection_(start) {
    if (startSection_ == "dialog") { dialogOpen_ = true; startSection_.clear(); }
    // "touch": as after a tap (screenshots of the touch look: no focus, back chevron, no hints).
    if (startSection_ == "touch") { UiUtils::SetTouchMode(true); startSection_.clear(); }
}

KitGallery::~KitGallery() {
    for (SDL_Texture* t : covers_) {
        if (!t) continue;
        ui::ForgetTexture(t);
        SDL_DestroyTexture(t);
    }
}

void KitGallery::loadCovers(SDL_Renderer* renderer) {
    coversLoaded_ = true;
    for (int i = 1; i <= 8; ++i) {
        const std::string path = Platform::AppPath("fixtures/ui/covers/cover" + std::to_string(i) + ".png");
        covers_.push_back(IMG_LoadTexture(renderer, path.c_str()));
    }
}

void KitGallery::render(SDL_Renderer* r, TTF_Font*) {
    if (!coversLoaded_) loadCovers(r);
    auto cover = [&](int i) { return i < (int)covers_.size() ? covers_[i] : nullptr; };
    auto key = [](int i) { return "fixtures/ui/covers/cover" + std::to_string(i + 1) + ".png"; };
    const ui::LayoutInfo& L = ui::Layout();
    const ThemeColors& t = Theme::getInstance().colors();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const int top = L.headerH, bottom = H - L.footerH;

    {   // smooth scrolling, as on the game page
        const Uint32 now = SDL_GetTicks();
        const float dt = tick_ ? std::min(0.1f, (now - tick_) / 1000.0f) : 0.0f;
        tick_ = now;
        target_ = std::max(0.0f, std::min(target_, maxScroll_));
        scroll_ += (target_ - scroll_) * (1.0f - std::exp(-dt * 14.0f));
        if (std::fabs(target_ - scroll_) < 0.5f) scroll_ = target_;
    }
    const int off = -(int)std::lround(scroll_);

    ui::Backdrop(r, cover(0), key(0));

    // ---- Scrolled content, clipped between the header and the footer ----
    SDL_Rect clip{0, top - 6, W, bottom - top + 6};
    SDL_RenderSetClipRect(r, &clip);
    anchors_.clear();
    TTF_Font* hf = ui::Font(ui::Style::Heading);
    TTF_Font* cf = ui::Font(ui::Style::Caption);
    const SDL_Color soft = WithAlpha(t.textPrimary, 173);
    const int gap = L.gap;
    int y = top + 14;
    auto section = [&](const char* key, const std::string& title, const std::string& note) {
        anchors_.push_back({key, y});
        DrawText(r, hf, title, M, y + off, t.textPrimary);
        y += TextHeight(hf);
        if (!note.empty()) { DrawText(r, cf, Ellipsize(cf, note, W - 2 * M), M, y + off, soft); y += TextHeight(cf); }
        y += 14;
    };
    const ui::KitMetrics& k = ui::Kit();

    // Buttons: each kind unfocused then focused; progress buttons.
    section("buttons", "Buttons", "Primary, Secondary, Danger, Icon: unfocused, then focused. Progress fills like Downloading.");
    {
        Flow fl(M, W - M, y, gap + 6);
        using BK = ui::ButtonKind;
        struct B { BK kind; Uint32 icon; const char* label; bool focus; float progress; };
        const B list[] = {
            {BK::Primary, Icon::Download, "Download", false, -1}, {BK::Primary, Icon::Download, "Download", true, -1},
            {BK::Secondary, Icon::Info, "Details", false, -1},    {BK::Secondary, Icon::Info, "Details", true, -1},
            {BK::Danger, Icon::Delete, "Remove", false, -1},       {BK::Danger, Icon::Delete, "Remove", true, -1},
            {BK::Icon, Icon::Pause, "", false, -1},                {BK::Icon, Icon::Pause, "", true, -1},
            {BK::Secondary, 0, "Pause all", false, -1},
            {BK::Primary, Icon::Downloading, "Downloading 42%", false, 0.42f},
            {BK::Primary, Icon::Downloading, "Downloading 80%", true, 0.8f},
        };
        for (const B& b : list) {
            const SDL_Point p = fl.place(ui::ButtonWidth(b.kind, b.icon, b.label), k.buttonH);
            ui::Button(r, p.x, p.y + off, b.kind, b.icon, b.label, b.focus, -1, b.progress);
        }
        y = fl.bottom() + 36;
    }

    // Segmented: the same control with the cursor on each option, then unfocused.
    section("controls", "Segmented controls", "Focused on each option in turn, then unfocused (Auto selected); toggles off / on, then focused.");
    {
        const std::vector<std::string> opts{"Auto", "Compact", "Handheld", "TV"};
        const std::vector<std::string> sml{"S", "M", "L"};
        Flow fl(M, W - M, y, gap + 6);
        for (int i = 0; i < (int)opts.size(); ++i) {
            const SDL_Point p = fl.place(ui::SegmentedWidth(opts), k.segmentedH);
            ui::Segmented(r, p.x, p.y + off, opts, 0, true, i, -1);
        }
        SDL_Point p = fl.place(ui::SegmentedWidth(opts), k.segmentedH);
        ui::Segmented(r, p.x, p.y + off, opts, 0, false, 0, -1);
        p = fl.place(ui::SegmentedWidth(sml), k.segmentedH);
        ui::Segmented(r, p.x, p.y + off, sml, 1, false, 0, -1);
        // Toggles: off, on, focused off, focused on.
        for (int i = 0; i < 4; ++i) {
            p = fl.place(ui::ToggleWidth(), k.segmentedH);
            ui::Toggle(r, p.x, p.y + off + (k.segmentedH - ui::ToggleHeight()) / 2, i % 2 == 1, i >= 2, -1);
        }
        y = fl.bottom() + 36;
    }

    section("chips", "Chips and pills", "Tags, a selected filter, a focused chip; status pills, one focused.");
    {
        Flow fl(M, W - M, y, gap);
        struct C { const char* label; bool sel, focus; };
        const C chips[] = {{"Metroidvania", false, false}, {"Action", false, false}, {"3.4 GB", false, false},
                           {"All consoles", true, false}, {"Game Boy (12)", false, true}};
        for (const C& c : chips) {
            const SDL_Point p = fl.place(ui::ChipWidth(c.label), k.chipH);
            ui::Chip(r, p.x, p.y + off, c.label, c.sel, c.focus, -1);
        }
        fl.x = M; fl.y = fl.bottom() + gap + 4; fl.rowH = 0;
        const SDL_Color dot = t.accentPrimary, none{0, 0, 0, 0};
        SDL_Point p = fl.place(ui::PillWidth("2 downloading · 64%", dot), k.pillH);
        ui::Pill(r, p.x, p.y + off, "2 downloading \xC2\xB7 64%", dot);
        p = fl.place(ui::PillWidth("Newest"), k.pillH);
        ui::Pill(r, p.x, p.y + off, "Newest");
        p = fl.place(ui::PillWidth("All downloads", none, Icon::ChevronRight), k.pillH);
        ui::Pill(r, p.x, p.y + off, "All downloads", none, Icon::ChevronRight);
        p = fl.place(ui::PillWidth("Page 2 of 31"), k.pillH);
        ui::Pill(r, p.x, p.y + off, "Page 2 of 31", none, 0, true);
        y = fl.bottom() + 36;
    }

    section("progress", "Progress", "0%, 31%, 72%, 100% and indeterminate.");
    {
        const float values[] = {0.0f, 0.31f, 0.72f, 1.0f, -1.0f};
        const int bw = std::min(W - 2 * M - 80, 560);
        for (float v : values) {
            ui::Progress(r, SDL_Rect{M, y + off, bw, 6}, v);
            const std::string label = v < 0 ? "Working\xE2\x80\xA6" : std::to_string((int)std::lround(v * 100)) + "%";
            DrawText(r, cf, label, M + bw + 16, y + off + 3 - TextHeight(cf) / 2, soft);
            y += 24;
        }
        y += 24;
    }

    section("cards", "Cards", "Unfocused, focused (lift, ring, glow), no cover, long title, cover only; wide cards.");
    {
        const int n = 5, cw = std::min(170, (W - 2 * M - (n - 1) * gap) / n);
        const int textH = ui::CardTextHeight(true);
        struct Cd { int cover; const char* title; const char* sub; bool focus; };
        const Cd cards[] = {{1, "Pokémon FireRed", "Game Boy Advance", false},
                            {2, "Hot Wheels: World Race", "GameCube", true},
                            {-1, "No cover yet", "PlayStation", false},
                            {3, "The Legend of a Very Long Title That Will Not Fit", "SNES", false},
                            {4, "", "", false}};
        for (int i = 0; i < n; ++i) {
            const Cd& c = cards[i];
            const int h = cw + (c.title[0] ? textH : 0);
            ui::Card(r, SDL_Rect{M + i * (cw + gap), y + off, cw, h}, c.cover >= 0 ? cover(c.cover) : nullptr, c.title, c.sub,
                     c.focus, -1, c.cover >= 0 ? key(c.cover) : "");
        }
        y += cw + textH + 28;
        const int ww = std::min(300, (W - 2 * M - gap) / 2), wh = ww * 9 / 16 + ui::CardTextHeight(false);
        ui::Card(r, SDL_Rect{M, y + off, ww, wh}, cover(5), "Wide cover", "", false, -1, key(5));
        ui::Card(r, SDL_Rect{M + ww + gap, y + off, ww, wh}, cover(6), "Wide cover, focused", "", true, -1, key(6));
        y += wh + 36;
    }

    section("rows", "List rows", "Cursor on a button, on the row, unfocused; without icon or buttons.");
    {
        const int rw = W - 2 * M, rh = k.rowH;
        ui::ListRow(r, SDL_Rect{M, y + off, rw, rh}, cover(1), "Pokémon FireRed Version", "72% \xC2\xB7 4.1 MB/s \xC2\xB7 2 s left",
                    {"Pause", "Cancel"}, 0, true, -1, key(1));
        y += rh + 10;
        ui::ListRow(r, SDL_Rect{M, y + off, rw, rh}, cover(3), "Kingdom Two Crowns", "Waiting for the host's check",
                    {"Pass check"}, -1, true, -1, key(3));
        y += rh + 10;
        ui::ListRow(r, SDL_Rect{M, y + off, rw, rh}, cover(2), "Hot Wheels: World Race", "Done \xC2\xB7 8 MB", {"Remove"}, -1,
                    false, -1, key(2));
        y += rh + 10;
        ui::ListRow(r, SDL_Rect{M, y + off, rw, rh}, nullptr, "Interface size", "Auto picks Handheld on this screen", {}, -1,
                    false, -1);
        y += rh + 36;
    }

    section("dialog", "Dialog", "Y or tap the button to open it (PLUNDER_START=kit-dialog).");
    ui::Button(r, M, y + off, ui::ButtonKind::Secondary, Icon::Layers, "Open dialog", false, kOpenDialog);
    y += k.buttonH + 40;
    SDL_RenderSetClipRect(r, nullptr);

    maxScroll_ = (float)std::max(0, y - bottom);
    if (!startSection_.empty()) {
        for (const auto& a : anchors_)
            if (a.first == startSection_) target_ = scroll_ = std::min(maxScroll_, (float)(a.second - top - 14));
        startSection_.clear();
    }

    // ---- Header and footer over the content ----
    if (scroll_ > 1.0f)
        FillVerticalGradient(r, SDL_Rect{0, 0, W, top + 6}, WithAlpha(t.backgroundDark, 235), WithAlpha(t.backgroundDark, 120));
    // Right of the title, under the global downloads pill: a grid-size control, as on Games
    // (not on Portrait: too narrow next to the title).
    const std::vector<std::string> sizes{"S", "M", "L"};
    const bool side = L.cls != ui::SizeClass::Portrait;
    const int segW = side ? ui::SegmentedWidth(sizes) : 0;
    const SDL_Rect hr = ui::Header(r, std::string("UI kit \xC2\xB7 ") + className(L.cls) + " \xC2\xB7 " + std::to_string(W) + "\xC3\x97" +
                                          std::to_string(H) + " units", "Components", side ? segW + 16 : 0, kBack);
    if (side) ui::Segmented(r, W - M - segW, hr.y + hr.h - k.segmentedH, sizes, 1, false, 0, -1);
    FillVerticalGradient(r, SDL_Rect{0, bottom - 24, W, H - bottom + 24}, WithAlpha(t.backgroundDark, 0), WithAlpha(t.backgroundDark, 235));

    if (dialogOpen_) {
        ui::Dialog(r, "Remove Pocket Quest?",
                   {"These files will be deleted from Game Boy Advance:", "Pocket Quest (USA).gba", "Pocket Quest (USA).sav"},
                   {"Remove", "Keep"}, dialogFocus_, kDialogButtons, ui::ButtonKind::Danger);
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Choose"}, {"B", "Close"}});
    } else {
        ui::HintBar(r, {{"DPAD", "Scroll"}, {"Y", "Dialog"}, {"B", "Back"}});
    }
}

void KitGallery::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const int b = e.cbutton.button;
    if (dialogOpen_) {
        if (b == BUTTON_DPAD_LEFT) dialogFocus_ = 0;
        else if (b == BUTTON_DPAD_RIGHT) dialogFocus_ = 1;
        else if (b == BUTTON_A || b == BUTTON_B) dialogOpen_ = false;
        return;
    }
    if (b == BUTTON_DPAD_DOWN) target_ += 160;
    else if (b == BUTTON_DPAD_UP) target_ -= 160;
    else if (b == BUTTON_Y) { dialogOpen_ = true; dialogFocus_ = 0; }
    else if (b == BUTTON_B) menuSystem.popScreen();
}

void KitGallery::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kBack) menuSystem.popScreen();
    else if (id == kOpenDialog) { dialogOpen_ = true; dialogFocus_ = 0; }
    else if (id >= kDialogButtons) dialogOpen_ = false;
}

bool KitGallery::scrollBy(int dyPixels) {
    if (dialogOpen_) return true;
    target_ = std::max(0.0f, std::min(maxScroll_, target_ - dyPixels));
    scroll_ = target_;
    return true;
}
