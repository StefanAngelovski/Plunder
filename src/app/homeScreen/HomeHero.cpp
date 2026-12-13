// Home's header (greeting, clock, menu button) and hero. See HomeScreen.h.
#include "include/HomeScreen.h"
#include <algorithm>
#include <ctime>
#include "HomeShared.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../ui/Components.h"
#include "../../ui/Effects.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;
using namespace HomeIds;

namespace {
const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color soft() { return WithAlpha(T().textPrimary, 173); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
constexpr Uint32 kMenuIcon = 0xe5d2;   // Material "menu"

std::string clockText(int& hour) {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    hour = tm.tm_hour;
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    return buf;
}
std::string greetingFor(int hour) {
    if (hour >= 5 && hour < 12) return "Good morning";
    if (hour >= 12 && hour < 18) return "Good afternoon";
    return "Good evening";
}
}  // namespace

// ===================== What the hero shows ===================== //
std::string HomeScreen::heroCoverUrl() const {
    switch (model_.heroKind) {
        case HomeModel::HeroKind::Download: return model_.heroDownload.coverUrl;
        case HomeModel::HeroKind::Recent: return model_.heroRecent.coverUrl;
        default: return "";
    }
}

std::vector<HomeScreen::HeroButton> HomeScreen::heroButtons() {
    std::vector<HeroButton> b;
    switch (model_.heroKind) {
        case HomeModel::HeroKind::Download: {
            b.push_back({"Downloads", Icon::Download, true, false, [](MenuSystem& ms) { ms.openDownloads(); }});
            const Downloads::Entry& e = model_.heroDownload;
            if (!e.gameUrl.empty() && !Downloads::IsArtEntry(e.consoleId))
                b.push_back({"Details", Icon::Info, false, true, [this](MenuSystem&) { openDownloadGame(model_.heroDownload); }});
            break;
        }
        case HomeModel::HeroKind::Recent:
            b.push_back({"Details", Icon::Info, true, true, [this](MenuSystem&) { openRecent(model_.heroRecent); }});
            break;
        default:
            b.push_back({"Rom Sites", Icon::Public, true, true, [this](MenuSystem&) { if (actions_.openSites) actions_.openSites(); }});
            break;
    }
    return b;
}

namespace {
// A game as the game page's loader takes it (a list item).
ListItem itemFor(const std::string& title, const std::string& cover, const std::string& url, const std::string& site,
                 const std::string& console) {
    ListItem it;
    it.label = title;
    it.imagePath = cover;
    it.downloadUrl = url;
    it.site = site;
    it.console = it.consoleName = console;
    return it;
}
}  // namespace

void HomeScreen::openDownloadGame(const Downloads::Entry& e) {
    if (e.gameUrl.empty() || Downloads::IsArtEntry(e.consoleId) || !actions_.openGame) return;
    actions_.openGame(itemFor(e.title, e.coverUrl, e.gameUrl, e.site, e.consoleName), covers_.get(nullptr, e.coverUrl));
}

void HomeScreen::openRecent(const ui::RecentGame& g) {
    if (g.gameUrl.empty() || !actions_.openGame) return;
    actions_.openGame(itemFor(g.title, g.coverUrl, g.gameUrl, g.site, g.consoleName), covers_.get(nullptr, g.coverUrl));
}

// ===================== Header ===================== //
// Landscape: the greeting on the left; the clock and (touch only) a Menu button on the
// right, left of the global downloads pill. Portrait: the app badge and the greeting over
// the hero (the tab bar is the way around; the phone shows its own clock).
void HomeScreen::drawHeader(SDL_Renderer* r, int off) {
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, M = L.marginX;
    const int cy = metrics().headerCy - off;
    if (cy < -ui::Kit().pillH) return;   // scrolled away with the content
    int hour = 0;
    const std::string clock = clockText(hour);
    TTF_Font* gf = ui::Font(ui::Style::Subheading);
    if (L.cls == ui::SizeClass::Portrait) {
        const int d = ui::Kit().pillH;   // the badge lines up with the downloads pill
        const SDL_Rect badge{M, cy - d / 2, d, d};
        FillRoundedRect(r, badge, ui::radius::sm, T().accentPrimary);
        TTF_Font* pf = ui::Font(ui::Style::Subheading, Weight::ExtraBold);
        DrawText(r, pf, "P", badge.x + (d - TextWidth(pf, "P")) / 2, cy - TextHeight(pf) / 2, SDL_Color{4, 32, 28, 255});
        TTF_Font* sf = ui::Font(ui::Style::Body, Weight::Bold);
        const int gx = badge.x + d + 10;
        DrawText(r, sf, Ellipsize(sf, greetingFor(hour), W - M - ui::kOverlayPillReserve - gx), gx, cy - TextHeight(sf) / 2, T().textPrimary);
        return;
    }
    int right = W - M;
    if (Downloads::Queue* q = Downloads::App())
        if (q->summary().active > 0) right -= ui::kOverlayPillReserve;   // the global downloads pill is there
    // R16: touch-only landscape users need a way into the menu besides the edge swipe.
    if (TouchMode() && L.tabBarH == 0) {
        TTF_Font* lf = ui::Font(ui::Style::Label);
        const int h = ui::Kit().pillH, icon = h * 18 / 34, padX = h * 12 / 34;
        const std::string label = "Menu";
        const int w = padX + icon + 6 + TextWidth(lf, label) + padX + 2;
        const SDL_Rect b{right - w, cy - h / 2, w, h};
        FillRoundedRect(r, b, h / 2, WithAlpha(T().textPrimary, 20));
        StrokeRoundedRect(r, b, h / 2, 1, WithAlpha(T().textPrimary, 28));
        DrawIcon(r, kMenuIcon, b.x + padX + icon / 2, cy, icon, T().textPrimary);
        DrawText(r, lf, label, b.x + padX + icon + 6, cy - TextHeight(lf) / 2, T().textPrimary);
        Touch::AddItem(SDL_Rect{b.x - 6, b.y - 8, b.w + 12, std::max(48, b.h + 16)}, kTapMenu);   // finger-sized
        right = b.x - 14;
    }
    TTF_Font* cf = ui::Font(ui::Style::Label);
    const int cw = TextWidth(cf, clock);
    DrawText(r, cf, clock, right - cw, cy - TextHeight(cf) / 2, lo());
    right -= cw + 16;
    DrawText(r, gf, Ellipsize(gf, greetingFor(hour), std::max(0, right - M)), M, cy - TextHeight(gf) / 2, T().textPrimary);
}

// ===================== Hero ===================== //
int HomeScreen::heroText(SDL_Renderer* r, int x, int y, int w, int maxH, bool draw) {
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    TTF_Font* ef = ui::Font(ui::Style::Label);
    TTF_Font* tf = portrait ? ui::Font(ui::Style::Headline) : ui::Font(ui::Style::Title);
    TTF_Font* bf = ui::Font(ui::Style::Body);
    TTF_Font* cf = ui::Font(ui::Style::Caption);
    std::string eyebrow, title;
    std::vector<std::string> chips;
    const Downloads::Entry* dl = nullptr;
    std::string body;
    switch (model_.heroKind) {
        case HomeModel::HeroKind::Download:
            dl = &model_.heroDownload;
            eyebrow = "Downloading" + (dl->site.empty() ? "" : kDot + dl->site);
            title = dl->title;
            break;
        case HomeModel::HeroKind::Recent: {
            const ui::RecentGame& g = model_.heroRecent;
            eyebrow = "Last opened" + (g.site.empty() ? "" : kDot + g.site);
            title = g.title;
            if (!g.consoleName.empty()) chips.push_back(StripTrailingCount(g.consoleName));
            break;
        }
        default:
            eyebrow = "Welcome to Plunder";
            title = "Pick a site";
            body = "Browse ROM sites and download games straight to this device.";
            break;
    }
    const int eyebrowH = TextHeight(ef) + 6;
    const int lineH = TextHeight(tf) * 92 / 100;
    const int chipsH = chips.empty() ? 0 : ui::Kit().chipH + 12;
    const int progressH = dl ? 10 + 8 + 8 + TextHeight(cf) : 0;
    std::vector<std::string> bodyLines = body.empty() ? std::vector<std::string>{} : WrapText(bf, body, w);
    // At most two lines, and only as many as leave room for one title line (a short hero on
    // Compact): the last one shown is ellipsized when the text goes on.
    const int bodyRoom = (maxH - eyebrowH - chipsH - progressH - lineH - 8) / std::max(1, TextHeight(bf) + 2);
    const size_t bodyMax = (size_t)std::max(0, std::min(2, bodyRoom));
    if (bodyLines.size() > bodyMax) {
        bodyLines.resize(bodyMax);
        if (!bodyLines.empty()) bodyLines.back() = Ellipsize(bf, bodyLines.back() + "\xE2\x80\xA6", w);
    }
    const int bodyH = bodyLines.empty() ? 0 : 8 + (int)bodyLines.size() * (TextHeight(bf) + 2);
    std::vector<std::string> lines = WrapText(tf, title, w);
    const int fixed = eyebrowH + chipsH + progressH + bodyH;
    const int maxLines = std::max(1, std::min(2, (maxH - fixed) / std::max(1, lineH)));
    if ((int)lines.size() > maxLines) {
        lines.resize(maxLines);
        lines.back() = Ellipsize(tf, lines.back() + "\xE2\x80\xA6", w);
    }
    for (auto& l : lines) l = Ellipsize(tf, l, w);
    const int height = fixed + (int)lines.size() * lineH;
    if (!draw) return height;

    DrawText(r, ef, Ellipsize(ef, eyebrow, w), x, y, soft());
    y += eyebrowH;
    for (const auto& l : lines) { DrawText(r, tf, l, x, y - lineH / 20, T().textPrimary); y += lineH; }
    if (!chips.empty()) {
        y += 12;
        int cx = x;
        for (const auto& c : chips) {
            if (cx + ui::ChipWidth(c) > x + w) break;
            cx += ui::Chip(r, cx, y, c).w + 8;
        }
        y += ui::Kit().chipH;
    }
    if (dl) {
        y += 10;
        const float prog = dl->bytesTotal > 0 ? (float)dl->bytesDone / (float)dl->bytesTotal : -1.0f;
        ui::Progress(r, SDL_Rect{x, y, std::min(w, 420), 8}, prog);
        y += 8 + 8;
        DrawText(r, cf, Ellipsize(cf, StatusOf(*dl), w), x, y, lo());
    }
    for (const auto& l : bodyLines) { DrawText(r, bf, l, x, y + 8, lo()); y += TextHeight(bf) + 2; }
    return height;
}

void HomeScreen::drawHero(SDL_Renderer* r, SDL_Rect box) {
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const ThemeColors& t = T();
    const std::string url = heroCoverUrl();
    SDL_Texture* cover = covers_.get(r, url);
    SDL_Texture* wash = cover && ui::EffectsOn() ? covers_.wash(r, url, !portrait) : nullptr;
    const auto buttons = heroButtons();
    const int bh = ui::Kit().buttonH;
    const bool focusHero = focus_ == Section::Hero;

    // The cover's size: its own proportions, between 0.7 and 1.4 wide per tall.
    auto coverW = [&](int h) {
        int tw = 1, th = 1;
        if (cover) SDL_QueryTexture(cover, nullptr, nullptr, &tw, &th);
        const float a = cover ? std::max(0.7f, std::min(1.4f, (float)tw / std::max(1, th))) : 1.0f;
        return (int)(h * a);
    };

    if (portrait) {
        // Full width at the top: the washed cover, the cover itself, the words and buttons at the bottom.
        if (wash) ui::DrawFill(r, wash, box, 255);
        else FillVerticalGradient(r, box, Mix(t.background, t.accentPrimary, 0.12f), WithAlpha(t.backgroundDark, 0));
        FillVerticalGradient(r, SDL_Rect{box.x, box.y + box.h * 55 / 100, box.w, box.h - box.h * 55 / 100},
                             WithAlpha(t.backgroundDark, 0), WithAlpha(t.backgroundDark, 200));   // about the page's shade there
        const int M = L.marginX, pad = 18;
        const int by = box.y + box.h - pad - bh;
        const int textW = box.w - 2 * M;
        const int textH = heroText(r, M, 0, textW, box.h / 2, false);
        const int textY = by - 14 - textH;
        const int top = box.y + 50, room = textY - 16 - top;
        if (room > bh) {   // room for a cover worth showing
            const int ch = std::min(room, box.w * 55 / 100), cw = std::min(coverW(ch), box.w - 2 * M);
            const SDL_Rect cr{box.x + (box.w - cw) / 2, top + (room - ch) / 2, cw, ch};
            if (cover) {
                ui::Card(r, cr, cover, "", "", false, -1, url);
                Touch::AddItem(cr, kTapHeroCover);
            } else if (model_.heroKind == HomeModel::HeroKind::PickSite) {
                const int d = std::min(cr.w, cr.h) * 3 / 4;
                DrawGlow(r, SDL_Rect{cr.x + (cr.w - d) / 2, cr.y + (cr.h - d) / 2, d, d}, d / 2, d / 3, WithAlpha(t.accentPrimary, 60));
                DrawIcon(r, Icon::Public, cr.x + cr.w / 2, cr.y + cr.h / 2, d * 3 / 4, WithAlpha(t.accentPrimary, 200));
            }
        }
        heroText(r, M, textY, textW, box.h / 2, true);
        int bx = M;
        for (size_t i = 0; i < buttons.size(); ++i) {
            const HeroButton& hb = buttons[i];
            // A secondary button is its icon alone on a phone (HomePhone's info button).
            const bool iconOnly = !hb.primary;
            const SDL_Rect br = ui::Button(r, bx, by, iconOnly ? ui::ButtonKind::Icon : ui::ButtonKind::Primary, hb.icon,
                                           hb.label, focusHero && heroButton_ == (int)i, kTapHeroButton + (int)i);
            bx = br.x + br.w + 10;
        }
        return;
    }

    // Landscape: a rounded panel, the words on the left, the cover on the right.
    if (wash) {
        ui::Card(r, box, wash, "", "", false, -1, "wash:" + url);
    } else {
        const int rad = std::min(18, box.h / 6);
        DrawShadow(r, box, rad, 18, 110, 8);
        FillRoundedRect(r, box, rad, WithAlpha(Mix(t.cardBackground, t.accentPrimary, 0.06f), 235));
        StrokeRoundedRect(r, box, rad, 1, WithAlpha(t.textPrimary, 30));
    }
    const bool compact = L.cls == ui::SizeClass::Compact;
    const int padX = compact ? 22 : L.cls == ui::SizeClass::TV ? 40 : 32;
    const int padY = std::max(18, box.h * 26 / 250);
    const int ch = box.h - 2 * padY;
    const int cw = coverW(ch);
    const SDL_Rect cr{box.x + box.w - padY - cw, box.y + padY, cw, ch};
    if (cover) {
        ui::Card(r, cr, cover, "", "", false, -1, url);
        Touch::AddItem(cr, kTapHeroCover);
    } else if (model_.heroKind == HomeModel::HeroKind::PickSite) {
        const int d = ch * 3 / 4;
        const int cx = cr.x + cr.w / 2, cyy = cr.y + cr.h / 2;
        DrawGlow(r, SDL_Rect{cx - d / 2, cyy - d / 2, d, d}, d / 2, d / 3, WithAlpha(t.accentPrimary, 50));
        DrawIcon(r, Icon::Public, cx, cyy, d, WithAlpha(t.accentPrimary, 190));
    }
    const int x = box.x + padX, textR = cr.x - 28;
    const int by = box.y + box.h - padY - bh;
    heroText(r, x, box.y + padY, textR - x, by - 12 - (box.y + padY), true);
    int bx = x;
    for (size_t i = 0; i < buttons.size(); ++i) {
        const HeroButton& hb = buttons[i];
        const SDL_Rect br = ui::Button(r, bx, by, hb.primary ? ui::ButtonKind::Primary : ui::ButtonKind::Secondary,
                                       hb.primary ? hb.icon : 0, hb.label, focusHero && heroButton_ == (int)i, kTapHeroButton + (int)i);
        bx = br.x + br.w + 12;
    }
}
