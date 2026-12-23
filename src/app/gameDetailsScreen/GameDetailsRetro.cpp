// The game page's RetroAchievements: the Achievements section under Media and an achievement's
// sheet (see GameDetailsScreen.h; the lookup is Retro::PageLookup, src/retro).
#include "include/GameDetailsScreen.h"

#include "GamePageLayout.h"
#include "../../platform/Platform.h"
#include "../../retro/RetroAccount.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Sheet.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/ImageLoader.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;

namespace {
const std::string kDot = " \xC2\xB7 ", kEllipsis = "\xE2\x80\xA6";

void touchInBand(const SDL_Rect& rect, const SDL_Rect& band, int id) {
    SDL_Rect both;
    if (SDL_IntersectRect(&rect, &band, &both)) Touch::AddItem(both, id);
}

std::string percent(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, v >= 10.0f ? "%.0f%%" : "%.1f%%", v);
    return buf;
}

SDL_Color successColor() { return SDL_Color{88, 204, 140, 255}; }
SDL_Color warningColor() { return SDL_Color{240, 184, 76, 255}; }
}  // namespace

// Every frame: what the page knows now (a download finishing starts the check over).
void GameDetailsScreen::updateRetro() {
    if (details.isStore) return;
    std::vector<std::string> files;
    if (auto q = queueEntry(); q && q->state == Downloads::State::Done && !removing()) files = q->installedFiles;
    retro_.Start(details.title, details.mappedFolder, files);
    if (retro_.Version() != retroRes_.version) {
        retroRes_ = retro_.Result();
        SDL_Log("[retro] %s (%s, %d files): state %d, game %d \"%s\"%s%s, %d achievements", details.title.c_str(),
                details.mappedFolder.c_str(), (int)files.size(), (int)retroRes_.state, retroRes_.game.id, retroRes_.game.title.c_str(),
                retroRes_.confirmed ? ", by hash" : "", retroRes_.otherVersion ? ", unknown version" : "",
                (int)retroRes_.set.achievements.size());
        if (achSheet_ >= (int)retroRes_.set.achievements.size()) achSheet_ = -1;
    }
}

SDL_Texture* GameDetailsScreen::badgeTexture(SDL_Renderer* r, const Retro::Achievement& a, bool earned) {
    const std::string path = Retro::PageLookup::BadgePath(a.badge, !earned);
    auto it = badgeTex_.find(path);
    if (it != badgeTex_.end()) return it->second;
    // Not loaded yet: look for the file now and then (the lookup downloads the badges one by one).
    const Uint32 now = SDL_GetTicks();
    Uint32& last = badgeChecked_[path];
    if (last && now - last < 700) return nullptr;
    last = now;
    struct stat st{};
    if (stat(path.c_str(), &st) != 0) return nullptr;
    SDL_Surface* s = ImageLoader::Load(path);
    if (!s) return nullptr;
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, s);
    SDL_FreeSurface(s);
    if (t) badgeTex_[path] = t;
    return t;
}

// The section: a heading, what is known about the game, then a row per achievement.
void GameDetailsScreen::renderAchievements(SDL_Renderer* r, int& py, int off, const SDL_Rect& band) {
    const Retro::PageResult& R = retroRes_;
    achCount_ = 0;
    if (R.state != Retro::State::Found) return;
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = GamePage::LayoutFor(L, ui::kOverlayPillBottom).margin;
    const int colW = W - 2 * M;
    const SDL_Color hi = t.textPrimary, lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    TTF_Font* headingFont = ui::Font(ui::Style::Heading);
    TTF_Font* body = ui::Font(ui::Style::Body);
    TTF_Font* caption = ui::Font(ui::Style::Caption);
    auto visible = [&](int y, int h) { return y + off + h > 0 && y + off < H; };

    DrawText(r, headingFont, "Achievements", M, py + off, hi);
    {
        const std::string by = "RetroAchievements";
        DrawText(r, caption, by, W - M - TextWidth(caption, by), py + off + (TextHeight(headingFont) - TextHeight(caption)) / 2,
                 WithAlpha(lo, 170));
    }
    py += TextHeight(headingFont) + ui::space::s3;

    // The summary: progress when signed in, else what the game has.
    const auto& list = R.set.achievements;
    int earned = 0, earnedPoints = 0;
    for (const auto& a : list)
        if (R.softcore.count(a.id) || R.hardcore.count(a.id)) { ++earned; earnedPoints += a.points; }
    std::string summary;
    if (R.haveSet)
        summary = std::to_string(earned) + " of " + std::to_string(list.size()) + " earned" + kDot + std::to_string(earnedPoints) +
                  " of " + std::to_string(R.game.points) + " points";
    else
        summary = std::to_string(R.game.achievements) + " achievements" + kDot + std::to_string(R.game.points) + " points";
    if (visible(py, TextHeight(body))) DrawText(r, body, summary, M, py + off, hi);
    py += TextHeight(body) + ui::space::s2;
    if (R.haveSet && !list.empty()) {
        const int barH = 8, barW = std::min(colW, 520);
        if (visible(py, barH)) {
            FillRoundedRect(r, SDL_Rect{M, py + off, barW, barH}, barH / 2, WithAlpha(hi, 40));
            const int fill = (int)((long long)barW * earned / (long long)list.size());
            if (fill > 0) FillRoundedRect(r, SDL_Rect{M, py + off, std::max(fill, barH), barH}, barH / 2, t.accentPrimary);
        }
        py += barH + ui::space::s3;
    }

    // How sure the match is.
    {
        std::string note;
        SDL_Color color = lo;
        Uint32 icon = 0;
        if (R.confirmed) { note = "Your download is supported"; color = successColor(); icon = Icon::CheckCircle; }
        else if (R.otherVersion) {
            note = "Your download is a version RetroAchievements doesn't support; these are for " + R.game.title;
            color = warningColor();
            icon = Icon::Info;
        } else {
            note = "Probably supported (matched by name to " + R.game.title + "): download the game to be sure";
            icon = Icon::Info;
        }
        const int ih = TextHeight(caption), textX = M + ih + ui::space::s2;
        const auto lines = WrapText(caption, note, colW - (textX - M));
        if (visible(py, ih * (int)lines.size())) DrawIcon(r, icon, M + ih / 2, py + off + ih / 2, ih, color);
        for (const auto& line : lines) {
            if (visible(py, ih)) DrawText(r, caption, line, textX, py + off, color);
            py += ih;
        }
        py += ui::space::s3;
    }

    // Signed out, loading, or a problem.
    std::string message;
    SDL_Color messageColor = lo;
    if (!R.error.empty()) { message = R.error; messageColor = ui::Danger(); }
    else if (!R.signedIn && Retro::SignInHasExpired()) {
        message = "Your RetroAchievements sign-in ran out. Sign in again in Settings to see them.";
        messageColor = warningColor();
    } else if (!R.signedIn) message = "Sign in to RetroAchievements in Settings to see them and which ones you have.";
    if (!message.empty()) {
        for (const auto& line : WrapText(body, message, colW)) {
            if (visible(py, TextHeight(body))) DrawText(r, body, line, M, py + off, messageColor);
            py += TextHeight(body);
        }
        py += ui::space::s3;
    }
    if (R.loadingSet) {
        const int sh = TextHeight(body);
        if (visible(py, sh)) {
            DrawSpinner(r, M + 10, py + off + sh / 2, 9, t.accentPrimary);
            DrawText(r, body, "Loading achievements" + kEllipsis, M + 30, py + off, lo);
        }
        py += sh + ui::space::s3;
    }

    // Two rows of badges (earned ones in colour), then View all.
    const int badge = kit.rowH, gap = ui::space::s3;
    achGrid_ = GamePage::BadgeGridFor(colW, badge, gap, (int)list.size(), 2);
    achCount_ = achGrid_.shown;
    achTop_ = py;
    achStep_ = badge + gap;
    achBadge_ = badge;
    achIdx_ = std::max(0, std::min(achIdx_, achCount_));
    const bool focused = focusRow_ == 3 && achListOpen_ == false;
    for (int i = 0; i < achCount_; ++i) {
        const auto& a = list[(size_t)i];
        const int y = py + (i / achGrid_.cols) * achStep_, x = M + (i % achGrid_.cols) * achStep_;
        if (!visible(y, badge)) continue;
        const bool got = R.hardcore.count(a.id) > 0 || R.softcore.count(a.id) > 0;
        const SDL_Rect br{x, y + off, badge, badge};
        if (SDL_Texture* tex = badgeTexture(r, a, got)) SDL_RenderCopy(r, tex, nullptr, &br);
        else FillRoundedRect(r, br, 8, WithAlpha(hi, 30));
        if (got) {
            const int d = std::max(14, badge / 4);
            FillRoundedRect(r, SDL_Rect{x + badge - d + 3, y + off + badge - d + 3, d, d}, d / 2, t.backgroundDark);
            DrawIcon(r, Icon::CheckCircle, x + badge - d / 2 + 3, y + off + badge - d / 2 + 3, d, successColor());
        }
        if (focused && achIdx_ == i) DrawFocusRing(r, br, 8, t.accentPrimary);
        touchInBand(br, band, kTapAch + i);
    }
    if (achCount_ > 0) {
        py += ((achCount_ + achGrid_.cols - 1) / achGrid_.cols) * achStep_ - gap + ui::space::s4;
        achButtonY_ = py;
        const std::string label = "View all " + std::to_string(list.size()) + " achievements";
        const SDL_Rect btn = ui::Button(r, M, py + off, ui::ButtonKind::Secondary, Icon::ViewList, label,
                                        focused && achIdx_ == achCount_, -1);
        touchInBand(btn, band, kTapAchAll);
        py += kit.buttonH + ui::space::s4;
    }
    py += ui::space::s5;

    // The controller's badge (or the button) in view.
    if (focusRow_ == 3 && achCount_ > 0 && !achListOpen_) {
        const bool onButton = achIdx_ >= achCount_;
        const int top = onButton ? achButtonY_ : achTop_ + (achIdx_ / achGrid_.cols) * achStep_;
        const int h = onButton ? kit.buttonH : badge;
        const float minScroll = (float)(top + h - (H - L.footerH) + ui::space::s5);
        const float maxScroll = (float)(top - L.headerH - ui::space::s5);
        if (pageScrollTarget_ < minScroll) pageScrollTarget_ = minScroll;
        if (pageScrollTarget_ > maxScroll) pageScrollTarget_ = std::max(0.0f, maxScroll);
    } else if (focusRow_ == 3 && achCount_ == 0) {
        focusRow_ = 2;
    }
}

// View all: every achievement over the whole screen, a row each (badge, title, how to get it,
// points; earned ones say so). It scrolls; choosing one opens its sheet.
void GameDetailsScreen::renderAchievementList(SDL_Renderer* r) {
    const Retro::PageResult& R = retroRes_;
    const auto& list = R.set.achievements;
    if (list.empty()) { achListOpen_ = false; return; }
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = GamePage::LayoutFor(L, ui::kOverlayPillBottom).margin;
    const SDL_Color hi = t.textPrimary, lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    TTF_Font* headingFont = ui::Font(ui::Style::Heading);
    TTF_Font* caption = ui::Font(ui::Style::Caption);
    FillRoundedRect(r, SDL_Rect{0, 0, W, H}, 0, t.backgroundDark);
    Touch::Block();

    // The header: back, the title, the game and the progress.
    const int top = std::max(ui::space::s5, ui::kOverlayPillBottom + ui::space::s2);
    const SDL_Rect back = ui::Button(r, M, top, ui::ButtonKind::Icon, Icon::ChevronLeft, "", false, kTapAchListClose);
    const int tx = back.x + back.w + ui::space::s4, tw = W - M - tx;
    int earned = 0, earnedPoints = 0;
    for (const auto& a : list)
        if (R.softcore.count(a.id) || R.hardcore.count(a.id)) { ++earned; earnedPoints += a.points; }
    const std::string sub = R.game.title + kDot + std::to_string(earned) + " of " + std::to_string(list.size()) + " earned" + kDot +
                            std::to_string(earnedPoints) + " of " + std::to_string(R.game.points) + " points";
    const int headTextH = TextHeight(headingFont) + TextHeight(caption);
    const int ty = top + (back.h - headTextH) / 2;
    DrawText(r, headingFont, "Achievements", tx, ty, hi);
    DrawText(r, caption, Ellipsize(caption, sub, tw), tx, ty + TextHeight(headingFont), lo);

    // The list scrolls by pixels: a finger drags it (scrollBy), the D-pad keeps its row in view.
    const int n = (int)list.size(), rowH = kit.rowH, step = rowH + ui::space::s2;
    const int listY = top + std::max(back.h, headTextH) + ui::space::s5;
    const int listH = std::max(rowH, H - L.footerH - listY);
    const int maxScroll = std::max(0, n * step - ui::space::s2 - listH);
    achListIdx_ = std::max(0, std::min(achListIdx_, n - 1));
    if (achListFollow_) {
        achListFollow_ = false;
        const float rt = (float)achListIdx_ * step, rb = rt + rowH;
        if (rt < achListScroll_) achListScroll_ = rt;
        if (rb > achListScroll_ + listH) achListScroll_ = rb - listH;
    }
    achListScroll_ = std::max(0.0f, std::min(achListScroll_, (float)maxScroll));
    const int colW = W - 2 * M;
    const SDL_Rect area{M, listY, colW, listH};
    const SDL_Rect clip{area.x - 6, area.y - 6, area.w + 12, area.h + 12};   // room for the focus ring
    SDL_RenderSetClipRect(r, &clip);
    const int first = (int)achListScroll_ / step;
    for (int i = first; i < n && i <= first + listH / step + 1; ++i) {
        const auto& a = list[(size_t)i];
        const bool hard = R.hardcore.count(a.id) > 0, got = hard || R.softcore.count(a.id) > 0;
        const std::string pts = std::to_string(a.points) + (a.points == 1 ? " point" : " points");
        const int pillW = ui::PillWidth(pts);
        const SDL_Rect row{M, listY + i * step - (int)achListScroll_, colW, rowH};
        const std::string text = got ? (hard ? "Earned in hardcore" + kDot : "Earned" + kDot) + a.description : a.description;
        ui::ListRow(r, row, badgeTexture(r, a, got), a.title, text, {}, -1, achSheet_ < 0 && achListIdx_ == i, -1, "",
                    pillW + ui::space::s4, got ? successColor() : SDL_Color{0, 0, 0, 0}, got ? Icon::CheckCircle : 0);
        ui::Pill(r, M + colW - ui::ListRowTextInset(rowH) - pillW, row.y + (rowH - kit.pillH) / 2, pts);
        SDL_Rect hit;
        if (SDL_IntersectRect(&row, &area, &hit)) Touch::AddItem(hit, kTapAchList + i);   // only the visible part
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (maxScroll > 0)
        DrawScrollbar(r, W - M / 2, listY, listH, (float)listH / (float)(n * step), achListScroll_ / (float)maxScroll);
    if (achSheet_ < 0) ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Details"}, {"B", "Close"}});
}

// An achievement in full: its badge, how to get it, how rare it is and a link to its page.
void GameDetailsScreen::renderAchievementSheet(SDL_Renderer* r) {
    const auto& list = retroRes_.set.achievements;
    if (achSheet_ < 0 || achSheet_ >= (int)list.size()) { achSheet_ = -1; return; }
    const Retro::Achievement& a = list[(size_t)achSheet_];
    const ThemeColors& t = Theme::getInstance().colors();
    const SDL_Color hi = t.textPrimary, lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    TTF_Font* body = ui::Font(ui::Style::Body);
    TTF_Font* caption = ui::Font(ui::Style::Caption);
    const bool hard = retroRes_.hardcore.count(a.id) > 0, got = hard || retroRes_.softcore.count(a.id) > 0;
    const std::string subtitle = std::to_string(a.points) + (a.points == 1 ? " point" : " points");
    const bool canOpen = Platform::CanOpenUrl();
    const std::string url = Retro::AchievementUrl(a.id);

    // Measure first: the sheet is as tall as its content.
    const SDL_Rect probe = ui::SheetPanel(subtitle, 400);
    const int innerW = probe.w - 2 * ui::SheetPad();
    const int badge = 96, textX = badge + ui::space::s5, textW = innerW - textX;
    const auto lines = WrapText(body, a.description.empty() ? "No description." : a.description, textW);
    std::vector<std::pair<std::string, SDL_Color>> facts;
    facts.push_back({got ? (hard ? "You earned it in hardcore" : "You earned it") :
                     retroRes_.haveSet ? "Not earned yet" : "Sign in to see if you have it",
                     got ? successColor() : lo});
    if (a.rarity > 0 || a.rarityHardcore > 0)
        facts.push_back({"Earned by " + percent(a.rarity) + " of players (" + percent(a.rarityHardcore) + " in hardcore)", lo});
    facts.push_back({canOpen ? "Players' tips are on its RetroAchievements page" : "Players' tips: " + url.substr(8), lo});
    std::vector<std::pair<std::string, SDL_Color>> factLines;   // wrapped: a phone's sheet is narrow
    for (const auto& [text, color] : facts)
        for (const auto& line : WrapText(caption, text, textW)) factLines.push_back({line, color});
    const int textH = (int)lines.size() * TextHeight(body) + ui::space::s3 + (int)factLines.size() * TextHeight(caption);
    const int buttonH = canOpen ? ui::Kit().buttonH + ui::space::s5 : 0;
    const int contentH = std::max(badge, textH) + buttonH;

    const SDL_Rect c = ui::Sheet(r, a.title, subtitle, contentH, kTapAchClose, kTapAchPanel);
    SDL_Texture* tex = badgeTexture(r, a, got);
    const SDL_Rect br{c.x, c.y, badge, badge};
    if (tex) SDL_RenderCopy(r, tex, nullptr, &br);
    else FillRoundedRect(r, br, 12, WithAlpha(hi, 30));
    int y = c.y;
    for (const auto& line : lines) { DrawText(r, body, line, c.x + textX, y, hi); y += TextHeight(body); }
    y += ui::space::s3;
    for (const auto& [text, color] : factLines) {
        DrawText(r, caption, text, c.x + textX, y, color);
        y += TextHeight(caption);
    }
    if (canOpen) {
        const int by = c.y + std::max(badge, textH) + ui::space::s5;
        ui::Button(r, c.x, by, ui::ButtonKind::Primary, Icon::Public, "Open on RetroAchievements", true, kTapAchOpen);
        ui::HintBar(r, {{"A", "Open page"}, {"B", "Close"}});
    } else {
        ui::HintBar(r, {{"B", "Close"}});
    }
}

void GameDetailsScreen::openAchievementPage() {
    const auto& list = retroRes_.set.achievements;
    if (achSheet_ < 0 || achSheet_ >= (int)list.size()) return;
    Platform::OpenUrl(Retro::AchievementUrl(list[(size_t)achSheet_].id));
}

// The sheet (A opens the page, B closes), View all's list (Up / Down, A opens one, B closes) and
// focus row 3 (the badges and View all: the D-pad moves, A opens).
bool GameDetailsScreen::achievementInput(const SDL_Event& e) {
    if (achSheet_ >= 0) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (e.cbutton.button == BUTTON_B) achSheet_ = -1;
            else if (e.cbutton.button == BUTTON_A) openAchievementPage();
        }
        return true;
    }
    if (achListOpen_) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            const int n = (int)retroRes_.set.achievements.size();
            const auto b = e.cbutton.button;
            if (b == BUTTON_B) achListOpen_ = false;
            else if (b == BUTTON_DPAD_DOWN && achListIdx_ < n - 1) { ++achListIdx_; achListFollow_ = true; }
            else if (b == BUTTON_DPAD_UP && achListIdx_ > 0) { --achListIdx_; achListFollow_ = true; }
            else if (b == BUTTON_RIGHTSHOULDER) { achListIdx_ = std::min(n - 1, achListIdx_ + 8); achListFollow_ = true; }
            else if (b == BUTTON_LEFTSHOULDER) { achListIdx_ = std::max(0, achListIdx_ - 8); achListFollow_ = true; }
            else if (b == BUTTON_A && n > 0) achSheet_ = achListIdx_;
        }
        return true;
    }
    if (focusRow_ != 3 || e.type != SDL_CONTROLLERBUTTONDOWN) return false;
    const auto b = e.cbutton.button;
    GamePage::GridDir d;
    if (b == BUTTON_DPAD_UP) d = GamePage::GridDir::Up;
    else if (b == BUTTON_DPAD_DOWN) d = GamePage::GridDir::Down;
    else if (b == BUTTON_DPAD_LEFT) d = GamePage::GridDir::Left;
    else if (b == BUTTON_DPAD_RIGHT) d = GamePage::GridDir::Right;
    else if (b == BUTTON_A && achCount_ > 0) {
        if (achIdx_ >= achCount_) openAchievementList(0);
        else achSheet_ = achIdx_;
        return true;
    } else return false;
    const int next = GamePage::BadgeGridMove(achGrid_, achIdx_, d);
    if (next == GamePage::kGridLeaveUp) focusRow(stripTiles_.empty() ? 0 : 1);
    else if (next == GamePage::kGridLeaveDown) focusRow(2);
    else achIdx_ = next;
    return true;
}

void GameDetailsScreen::openAchievementList(int focus) {
    achListOpen_ = true;
    achListIdx_ = focus;
    achListScroll_ = 0.0f;
    achListFollow_ = true;
}
