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

    // The rows: badge, title, how to get it, points; earned ones say so.
    const int rowH = kit.rowH, gap = ui::space::s3;
    achFirstY_ = py;
    achRowStep_ = rowH + gap;
    achRowH_ = rowH;
    achCount_ = (int)list.size();
    achIdx_ = std::max(0, std::min(achIdx_, achCount_ - 1));
    for (int i = 0; i < achCount_; ++i) {
        const auto& a = list[(size_t)i];
        const int y = py + i * achRowStep_;
        if (!visible(y, rowH)) continue;
        const bool hard = R.hardcore.count(a.id) > 0, got = hard || R.softcore.count(a.id) > 0;
        const std::string pts = std::to_string(a.points) + (a.points == 1 ? " point" : " points");
        const int pillW = ui::PillWidth(pts);
        const SDL_Rect row{M, y + off, colW, rowH};
        const std::string sub = got ? (hard ? "Earned in hardcore" + kDot : "Earned" + kDot) + a.description : a.description;
        ui::ListRow(r, row, badgeTexture(r, a, got), a.title, sub, {}, -1, focusRow_ == 3 && achIdx_ == i, -1, "",
                    pillW + ui::space::s4, got ? successColor() : SDL_Color{0, 0, 0, 0}, got ? Icon::CheckCircle : 0);
        ui::Pill(r, M + colW - ui::ListRowTextInset(rowH) - pillW, y + off + (rowH - kit.pillH) / 2, pts);
        touchInBand(row, band, kTapAch + i);
    }
    py += achCount_ * achRowStep_;
    if (achCount_ > 0) py += ui::space::s4 - gap;
    py += ui::space::s5;

    // The controller's row in view.
    if (focusRow_ == 3 && achCount_ > 0) {
        const int top = achFirstY_ + achIdx_ * achRowStep_;
        const float minScroll = (float)(top + rowH - (H - L.footerH) + ui::space::s5);
        const float maxScroll = (float)(top - L.headerH - ui::space::s5);
        if (pageScrollTarget_ < minScroll) pageScrollTarget_ = minScroll;
        if (pageScrollTarget_ > maxScroll) pageScrollTarget_ = std::max(0.0f, maxScroll);
    } else if (focusRow_ == 3) {
        focusRow_ = 2;
    }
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

// The sheet (A opens the page, B closes) and focus row 3 (the rows: Up / Down, A opens one).
bool GameDetailsScreen::achievementInput(const SDL_Event& e) {
    if (achSheet_ >= 0) {
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (e.cbutton.button == BUTTON_B) achSheet_ = -1;
            else if (e.cbutton.button == BUTTON_A) openAchievementPage();
        }
        return true;
    }
    if (focusRow_ != 3 || e.type != SDL_CONTROLLERBUTTONDOWN) return false;
    const auto b = e.cbutton.button;
    if (b == BUTTON_DPAD_UP) {
        if (achIdx_ > 0) --achIdx_;
        else focusRow(stripTiles_.empty() ? 0 : 1);
        return true;
    }
    if (b == BUTTON_DPAD_DOWN) {
        if (achIdx_ < achCount_ - 1) ++achIdx_;
        else focusRow(2);
        return true;
    }
    if (b == BUTTON_A && achCount_ > 0) { achSheet_ = achIdx_; return true; }
    return false;
}
