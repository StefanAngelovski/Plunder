#include "ConsolesScreen.h"
#include <algorithm>
#include "../ControllerButtons.h"
#include "../consolePolicies/ConsoleIcons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../model/Consoles.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/ImageLoader.h"
#include "../../utils/include/NameMatch.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;

namespace {
constexpr int kTapBack = 60, kTapTile = 1000;
const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
}  // namespace

ConsolesScreen::ConsolesScreen(std::string siteId, std::vector<ListItem> consoles, std::string note,
                               std::function<void(const ListItem&)> onOpen)
    : siteId_(std::move(siteId)), note_(std::move(note)), onOpen_(std::move(onOpen)), bar_("Search consoles") {
    for (auto& c : consoles) {
        Entry e;
        SplitTrailingCount(c.label, e.name, e.line);
        e.line = SitesModel::ConsoleTileLine(e.line);
        if (e.name.empty()) e.name = c.label;
        e.iconKey = c.consoleKey.empty() ? c.label : "#" + c.consoleKey;
        e.item = std::move(c);
        all_.push_back(std::move(e));
    }
    shown_ = all_;
    grid_.onActivate = [this](int i) { open(i); };
    grid_.onLeaveUp = [this]() { bar_.focus(); };
}

ConsolesScreen::~ConsolesScreen() {
    for (auto& kv : icons_) if (kv.second) SDL_DestroyTexture(kv.second);
}

SDL_Texture* ConsolesScreen::iconOf(SDL_Renderer* r, const Entry& e) {
    auto it = icons_.find(e.iconKey);
    if (it != icons_.end()) return it->second;
    SDL_Texture* tex = nullptr;
    const ListItem& item = e.item;
    const std::string path = item.consoleKey.empty() ? ConsoleIconPath(item.label) : ConsoleIconPathForKey(item.consoleKey);
    if (SDL_Surface* surface = ImageLoader::Load(path)) {
        tex = SDL_CreateTextureFromSurface(r, surface);
        SDL_FreeSurface(surface);
        if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    icons_[e.iconKey] = tex;   // misses too
    return tex;
}

// Consoles matching the search text: by name ("game boy"), initials ("snes", "n64") or
// folder key ("gba", "psx").
void ConsolesScreen::applySearch() {
    shown_.clear();
    for (const Entry& e : all_) {
        std::vector<std::string> names{e.name};
        const std::string key = e.item.consoleKey.empty() ? getFolderForScrapedConsole(e.name) : e.item.consoleKey;
        if (!key.empty()) names.push_back(key[0] == '@' ? key.substr(1) : key);
        for (const auto& c : AllConsoles())   // full name too: All Sites lists "GB", sites "GBA ROMs"
            if (c.id == key) names.push_back(c.name);
        if (NameMatch::Matches(bar_.text(), names)) shown_.push_back(e);
    }
    grid_.setFocused(0);
}

void ConsolesScreen::open(int index) {
    if (index >= 0 && index < (int)shown_.size() && onOpen_) onOpen_(shown_[index].item);
}

// The search field: the kit's glass look. Tapping it types (Y), or brings the keyboard back (A).
SDL_Rect ConsolesScreen::drawField(SDL_Renderer* r, SDL_Rect f) {
    const ui::LayoutInfo& L = ui::Layout();
    const bool ring = bar_.typing() || (bar_.focused() && !TouchMode());
    const int rad = ui::radius::md;
    if (ring) DrawGlow(r, f, rad, 18, WithAlpha(T().accentPrimary, 90));
    FillRoundedRect(r, f, rad, WithAlpha(T().textPrimary, ring ? 30 : 20));
    StrokeRoundedRect(r, f, rad, 1, WithAlpha(T().textPrimary, 32));
    if (ring) DrawFocusRing(r, f, rad, T().accentPrimary, 3, 3);
    Touch::AddButton(f, bar_.typing() ? BUTTON_A : BUTTON_Y);
    const int pad = f.h * 14 / 46;
    DrawIcon(r, Icon::Search, f.x + pad + f.h * 9 / 46, f.y + f.h / 2, f.h * 22 / 46, ring ? T().accentPrimary : lo());
    TTF_Font* tf = ui::Font(ui::Style::Body);
    const int tx = f.x + pad + f.h * 18 / 46 + 10, maxW = f.x + f.w - pad - tx;
    const bool empty = bar_.text().empty();
    const int ty = f.y + (f.h - TextHeight(tf)) / 2;
    const int w = DrawText(r, tf, Ellipsize(tf, empty ? "Search consoles" : bar_.text(), maxW), tx, ty,
                           empty ? lo() : T().textPrimary);
    if (bar_.typing() && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{tx + (empty ? 0 : w) + 2, f.y + f.h / 5, 2, f.h - 2 * (f.h / 5)}, 0, T().accentPrimary);
    (void)L;
    return f;
}

void ConsolesScreen::drawTile(SDL_Renderer* r, int index, SDL_Rect box, bool focused) {
    const Entry& e = shown_[index];
    const SDL_Rect c = ui::Tile(r, box, focused, kTapTile + index);
    const bool f = focused && !TouchMode();
    const int pad = c.h * 18 / 96;
    const int is = c.h * 44 / 96;
    if (SDL_Texture* icon = iconOf(r, e)) {
        const SDL_Color col = f ? T().accentPrimary : Mix(T().textSecondary, T().textPrimary, 0.3f);
        SDL_SetTextureColorMod(icon, col.r, col.g, col.b);
        const SDL_Rect dst{c.x + pad, c.y + (c.h - is) / 2, is, is};
        SDL_RenderCopy(r, icon, nullptr, &dst);
    }
    const int tx = c.x + pad + is + pad * 9 / 10, tw = std::max(0, c.x + c.w - pad - tx);
    TTF_Font* nf = GetFont(ui::SpecFor(ui::Style::Body, ui::Layout().cls).size, Weight::Bold);
    TTF_Font* sf = ui::Font(ui::Style::Caption);
    const int nh = TextHeight(nf), sh = e.line.empty() ? 0 : TextHeight(sf) + 3;
    int ty = c.y + (c.h - nh - sh) / 2;
    DrawText(r, nf, Ellipsize(nf, e.name, tw), tx, ty, T().textPrimary);
    if (!e.line.empty()) DrawText(r, sf, Ellipsize(sf, e.line, tw), tx, ty + nh + 3, lo());
}

void ConsolesScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    ui::Backdrop(r, nullptr);

    const int fieldH = ui::Kit().buttonH * 7 / 8;
    const int fieldW = portrait ? W - 2 * M : std::max(220, (W - 2 * M) * 3 / 10);
    const SDL_Rect hr = ui::Header(r, SitesModel::ConsolesEyebrow(siteId_, all_.size()), "Consoles", portrait ? 0 : fieldW + 24, kTapBack);
    SDL_Rect field;
    if (portrait) field = SDL_Rect{M, hr.y + hr.h + L.gap / 2, fieldW, fieldH};
    else field = SDL_Rect{W - M - fieldW, std::max(hr.y + hr.h - fieldH, ui::kOverlayPillBottom + 4), fieldW, fieldH};
    drawField(r, field);

    const bool typing = bar_.typing();
    const int lift = ui::kGridLift;
    const int top = std::max(hr.y + hr.h, field.y + field.h) + L.gap;
    const int bottom = typing ? bar_.keyboardTop() - 34 : H - L.footerH;
    const ui::GridMetrics gm = SitesModel::ConsolesGridFor(W - 2 * M, L.cls);
    const SDL_Rect area{M - lift, top, W - 2 * M + 2 * lift, std::max(gm.cardH, bottom - top)};
    grid_.layout(area, gm, (int)shown_.size());
    const bool barFocus = bar_.focused() || typing;
    grid_.render(r, [&](int i, SDL_Rect box, bool f) { drawTile(r, i, box, f && !barFocus); });

    if (shown_.empty()) {
        TTF_Font* hf = GetFont(ui::SpecFor(ui::Style::Heading, L.cls).size, Weight::Bold);
        TTF_Font* bf = ui::Font(ui::Style::Body);
        const std::string head = all_.empty() ? "No consoles found" : "No consoles match";
        const std::string sub = all_.empty() ? "Check your connection and try again." : "Try another name, like \"snes\" or \"game boy\".";
        const int cy = (top + bottom) / 2;
        RenderTextCentered(r, hf, head, W / 2, cy - 14, Color(T().textPrimary));
        RenderTextCentered(r, bf, Ellipsize(bf, sub, W - 2 * M), W / 2, cy + 18, Color(lo()));
    }

    // The footer: what is focused (left), the hints (right).
    if (!typing) {
        if (!portrait && !shown_.empty()) {
            const Entry& e = shown_[std::min((int)shown_.size() - 1, grid_.focused())];
            std::string status = e.name + (e.line.empty() ? "" : " \xC2\xB7 " + e.line);
            if (!note_.empty()) status += " \xC2\xB7 " + note_;
            TTF_Font* lf = ui::Font(ui::Style::Label);
            DrawText(r, lf, Ellipsize(lf, status, (W - 2 * M) / 2 - 16), M, H - L.footerH / 2 - TextHeight(lf) / 2, WithAlpha(T().textPrimary, 173));
        }
        std::vector<Hint> hints = {{"A", "Open"}};
        if (!TouchMode()) hints.push_back({"Y", "Search"});
        hints.push_back({"B", "Back"});
        ui::HintBar(r, hints);
    }
    bar_.renderKeyboard(r);
}

void ConsolesScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (bar_.handleInput(e)) {
        if (bar_.changed()) applySearch();
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    if (e.cbutton.button == BUTTON_B) { menuSystem.popScreen(); return; }
    grid_.handle(e);
}

void ConsolesScreen::handleTap(int id, MenuSystem& menuSystem) {
    bar_.finishTyping();
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    const int i = id - kTapTile;
    if (i < 0 || i >= (int)shown_.size()) return;
    grid_.setFocused(i);
    open(i);
}

bool ConsolesScreen::scrollBy(int dy) { return grid_.scrollBy(dy); }
