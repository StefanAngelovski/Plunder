#include "include/HomeScreen.h"
#include <algorithm>
#include <cmath>
#include "HomeShared.h"
#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../downloads/Downloads.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;
using namespace HomeIds;

namespace {
const ThemeColors& T() { return Theme::getInstance().colors(); }
constexpr Uint32 kRebuildMs = 500, kSweepMs = 5000, kRetryAddedMs = 60000, kShownAgainMs = 1000;
constexpr Uint32 kSettleMs = 250;   // a drag this long ago is over

// A clip that is the intersection of `want` and the band the content may use.
}  // namespace

// "62% · 5 MB of 8 MB · 2.1 MB/s · 2 s", "Paused · 19%".
std::string HomeIds::StatusOf(const Downloads::Entry& e) {
    using Downloads::State;
    const std::string pct = e.bytesTotal > 0 ? std::to_string((int)(100 * e.bytesDone / e.bytesTotal)) + "%" : "";
    switch (e.state) {
        case State::Downloading: return (pct.empty() ? "" : pct + kDot) + Downloads::ProgressLine(e);
        case State::Paused: return "Paused" + (pct.empty() ? "" : kDot + pct);
        case State::Queued: return "Waiting";
        case State::Finishing: return e.status.empty() ? "Installing\xE2\x80\xA6" : e.status;
        default: return e.status;
    }
}

HomeScreen::HomeScreen(const ui::RecentGames* recent, Actions actions) : recent_(recent), actions_(std::move(actions)) {
    for (int i = 0; i < 3; ++i) {
        rows_[i].onLeaveUp = [this]() { moveSection(-1); };
        rows_[i].onLeaveDown = [this]() { moveSection(1); };
    }
    rebuild(true);
}

// ===================== Data ===================== //
void HomeScreen::rebuild(bool force) {
    const Uint32 now = SDL_GetTicks();
    static const std::vector<ui::RecentGame> kNone;
    const auto& rec = recent_ ? recent_->all() : kNone;
    const long long top = rec.empty() ? -1 : rec.front().openedAt;
    const unsigned rev = recent_ ? recent_->revision() : 0;
    if (!force && now - builtAt_ < kRebuildMs && rec.size() == recentSeen_ && top == recentTop_ && rev == recentRev_) return;
    builtAt_ = now;
    recentRev_ = rev;
    recentSeen_ = rec.size();
    recentTop_ = top;
    Downloads::Queue* q = Downloads::App();
    model_ = BuildHome(q ? q->snapshot() : std::vector<Downloads::Entry>{}, rec, added_);
    // The focused section went away (a download finished): the hero.
    const auto shown = sections();
    if (std::find(shown.begin(), shown.end(), focus_) == shown.end()) focus_ = Section::Hero;
    heroButton_ = std::max(0, std::min(heroButton_, (int)heroButtons().size() - 1));
}

void HomeScreen::maybeLoadAdded() {
    if (!recent_ || recent_->all().empty() || loading_ || !actions_.loadRecentlyAdded) return;
    // Nothing came back (offline, a site hiccup): ask again after a minute, or when Home shows again.
    const Uint32 now = SDL_GetTicks();
    if (added_.empty() && !loadSite_.empty() && (now - answeredAt_ > kRetryAddedMs || now - renderedAt_ > kShownAgainMs))
        loadSite_.clear();
    const ui::RecentGame& last = recent_->all().front();
    if (last.site.empty() || last.site == loadSite_) return;
    loadSite_ = last.site;
    loading_ = true;   // before the call: a synchronous answer (fixtures) clears it
    actions_.loadRecentlyAdded(last.site, last.consoleName);
}

void HomeScreen::setRecentlyAdded(const std::string& site, std::vector<ListItem> games) {
    loading_ = false;
    answeredAt_ = SDL_GetTicks();
    if (site != loadSite_) return;   // asked for another site since
    addedSite_ = site;
    added_ = std::move(games);
    rebuild(true);
}

void HomeScreen::recentlyAddedDropped() {
    loading_ = false;
    loadSite_.clear();   // asked again the next time Home is on screen
}

// ===================== Sections and focus ===================== //
std::vector<HomeScreen::Section> HomeScreen::sections() const {
    std::vector<Section> s{Section::Hero};
    for (Section r : {Section::Downloading, Section::Added, Section::Continue})
        if (rowCount(r) > 0) s.push_back(r);
    return s;
}

int HomeScreen::rowCount(Section s) const {
    switch (s) {
        case Section::Downloading: return (int)model_.downloading.size();
        case Section::Added: return (int)model_.recentlyAdded.size();
        case Section::Continue: return (int)model_.continueBrowsing.size();
        default: return 0;
    }
}

void HomeScreen::focusSection(Section s) {
    focus_ = s;
    revealFocus();
}

bool HomeScreen::atTopEdge() const {
    const auto shown = sections();
    return shown.empty() || focus_ == shown.front();
}

void HomeScreen::moveSection(int delta) {
    const auto shown = sections();
    const int at = (int)(std::find(shown.begin(), shown.end(), focus_) - shown.begin());
    const int next = at + delta;
    if (next < 0 || next >= (int)shown.size()) return;
    focusSection(shown[next]);
}

std::string HomeScreen::sectionTitle(Section s) const {
    switch (s) {
        case Section::Downloading: return "Downloading";
        case Section::Added: return "Recently added on your sites";
        case Section::Continue: return "Continue browsing";
        default: return "";
    }
}

// ===================== Scrolling ===================== //
int HomeScreen::viewTop() const { return ui::Layout().cls == ui::SizeClass::Portrait ? 0 : metrics().contentTop; }
int HomeScreen::viewBottom() const { return SCREEN_H - ui::Layout().footerH; }

// Scrolls so the focused section is wholly in view (the hero: back to the top).
void HomeScreen::revealFocus() {
    if (focus_ == Section::Hero) { scrollTarget_ = 0; return; }
    for (const Placed& p : placed_) {
        if (p.s != focus_) continue;
        float t = scrollTarget_;
        if (p.bottom - t > viewBottom()) t = (float)(p.bottom - viewBottom());
        if (p.top - t < viewTop()) t = (float)(p.top - viewTop());
        scrollTarget_ = std::max(0.0f, std::min(t, maxScroll_));
    }
}

bool HomeScreen::scrollBy(int dy) {
    if (maxScroll_ <= 0) return false;
    scroll_ = std::max(0.0f, std::min(scroll_ - dy, maxScroll_));
    scrollTarget_ = scroll_;
    draggedAt_ = SDL_GetTicks();
    settle_ = true;
    return true;
}

bool HomeScreen::dragX(int dx) {
    if (dragRow_ < 0) {
        // The row under the finger, from where it is now (window pixels -> canvas units).
        int mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        SDL_Renderer* r = SDL_GetRenderer(SDL_GetMouseFocus());
        float sx = 1, sy = 1;
        SDL_Rect vp{0, 0, 0, 0};
        if (r) { SDL_RenderGetScale(r, &sx, &sy); SDL_RenderGetViewport(r, &vp); }
        const int y = (int)(my / std::max(0.01f, sy)) - vp.y - ui::Layout().topBarH + (int)std::lround(scroll_);   // below the top bar
        for (const Placed& p : placed_)
            if (p.s != Section::Hero && y >= p.top && y < p.bottom) dragRow_ = (int)p.s - 1;
        if (dragRow_ < 0) return false;
    }
    return rows_[dragRow_].scrollBy(dx);
}

void HomeScreen::dragXEnd(float vx) {
    if (dragRow_ >= 0) rows_[dragRow_].fling(vx);   // let go while moving: the row keeps sliding
    dragRow_ = -1;
}

// ===================== Input ===================== //
void HomeScreen::handleInput(const SDL_Event& e, MenuSystem& ms) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const int b = e.cbutton.button;
    // B can't go back from Home: it opens the menu (as Esc does), which also helps pads without a Guide button.
    if (b == BUTTON_B) { ms.toggleMenu(); return; }
    if (focus_ == Section::Hero) {
        const auto buttons = heroButtons();
        if (b == BUTTON_DPAD_LEFT) heroButton_ = std::max(0, heroButton_ - 1);
        else if (b == BUTTON_DPAD_RIGHT) heroButton_ = std::min((int)buttons.size() - 1, heroButton_ + 1);
        else if (b == BUTTON_DPAD_DOWN) moveSection(1);
        else if (b == BUTTON_A && heroButton_ < (int)buttons.size() && buttons[heroButton_].run) buttons[heroButton_].run(ms);
        return;
    }
    ui::Row& row = rowOf(focus_);
    if (b == BUTTON_A) { if (row.count() > 0) activate(focus_, row.focused(), ms); return; }
    row.handle(e);
}

void HomeScreen::handleTap(int id, MenuSystem& ms) {
    if (id == kTapMenu) { ms.toggleMenu(); return; }
    if (id == kTapAllDownloads) { ms.openDownloads(); return; }
    if (id >= kTapHeroButton && id < kTapHeroButton + 10) {
        const auto buttons = heroButtons();
        const int i = id - kTapHeroButton;
        if (i < (int)buttons.size() && buttons[i].run) { focus_ = Section::Hero; heroButton_ = i; buttons[i].run(ms); }
        return;
    }
    if (id == kTapHeroCover) {   // the hero's picture: its game page (or Rom Sites on first run)
        for (const auto& hb : heroButtons())
            if (hb.opensPage && hb.run) { hb.run(ms); return; }
        return;
    }
    if (id >= kTapRow) {
        const int row = (id - kTapRow) / kTapRowStride, index = (id - kTapRow) % kTapRowStride;
        if (row < 0 || row > 2) return;
        const Section s = (Section)(row + 1);
        if (index >= rowCount(s)) return;
        focus_ = s;
        rows_[row].setFocused(index);
        activate(s, index, ms);
    }
}

void HomeScreen::activate(Section s, int index, MenuSystem&) {
    switch (s) {
        case Section::Downloading:
            if (index < (int)model_.downloading.size()) openDownloadGame(model_.downloading[index]);
            break;
        case Section::Added:
            if (index < (int)model_.recentlyAdded.size() && actions_.openGame) {
                const ListItem& g = model_.recentlyAdded[index];
                actions_.openGame(g, covers_.get(nullptr, g.imagePath));
            }
            break;
        case Section::Continue:
            if (index < (int)model_.continueBrowsing.size()) openRecent(model_.continueBrowsing[index]);
            break;
        default: break;
    }
}

// ===================== Drawing ===================== //
HomeScreen::Metrics HomeScreen::metrics() {
    Metrics m{};
    switch (ui::Layout().cls) {
        //                headerCy top hero gap hgap cover cgap dlW  dlH
        case ui::SizeClass::Compact: m = {22, 44, 206, 14, 8, 138, 14, 340, 80}; break;
        case ui::SizeClass::TV: m = {24, 54, 268, 18, 10, 136, 18, 400, 92}; break;
        case ui::SizeClass::Portrait: m = {20, 0, 0, 16, 10, 0, 10, 0, 76}; break;
        default: m = {22, 50, 250, 16, 8, 124, 16, 360, 84}; break;
    }
    if (ui::Layout().topBarH > 0) m.contentTop = m.sectionGap + 4;   // no header row: the top bar has the clock
    return m;
}

void HomeScreen::render(SDL_Renderer* r, TTF_Font*) {
    covers_.pump(r);
    rebuild(false);
    maybeLoadAdded();
    const Uint32 now = SDL_GetTicks();
    renderedAt_ = now;
    if (now - sweptAt_ > kSweepMs) { covers_.sweep(); sweptAt_ = now; }

    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, M = L.marginX;
    Metrics m = metrics();
    if (portrait) {
        m.heroH = std::min(SCREEN_H * 47 / 100, W * 9 / 8);   // HomePhone: 430 tall on 390 wide
        m.cover = (W - 2 * M - 2 * m.coverGap) / 3;
        m.dlW = W - 2 * M;
    }
    const std::string heroUrl = heroCoverUrl();
    SDL_Texture* heroCover = covers_.get(r, heroUrl);
    ui::Backdrop(r, heroCover, heroUrl);

    // Where everything goes, in content units (scroll 0).
    TTF_Font* hf = ui::Font(ui::Style::Subheading);
    const int headingH = TextHeight(hf);
    auto rowH = [&](Section s) { return headingH + m.headingGap + (s == Section::Downloading ? m.dlH : m.cover) + 2 * ui::kGridLift; };
    const auto shown = sections();
    if (L.cls == ui::SizeClass::Compact && shown.size() > 1) {
        // Compact: the hero and exactly one row fill the view at rest.
        const int fill = viewBottom() - m.contentTop - m.sectionGap - rowH(shown[1]);
        m.heroH = std::max(m.heroH * 7 / 8, std::min(fill, m.heroH * 3 / 2));
    } else if (!portrait && shown.size() > 1) {
        // The rows nearly fit: the hero gives up to an eighth of its height so the last one
        // shows whole at rest, rather than starting below the footer.
        int total = m.contentTop + m.heroH;
        for (Section s : shown) if (s != Section::Hero) total += m.sectionGap + rowH(s);
        const int over = total - viewBottom();
        if (over > 0 && over <= m.heroH / 8) m.heroH -= over;
    }
    placed_.clear();
    int y = m.contentTop;
    placed_.push_back({Section::Hero, y, y + m.heroH});
    y += m.heroH + m.sectionGap;
    for (Section s : shown) {
        if (s == Section::Hero) continue;
        const int bottom = y + rowH(s);
        placed_.push_back({s, y, bottom});
        y = bottom + m.sectionGap;
    }
    const int contentBottom = y - m.sectionGap;
    maxScroll_ = (float)std::max(0, contentBottom - viewBottom());
    scrollTarget_ = std::min(scrollTarget_, maxScroll_);
    {   // ease toward the target
        const float dt = scrollTick_ ? std::min(0.05f, (now - scrollTick_) / 1000.0f) : 1.0f;
        scrollTick_ = now;
        scroll_ += (scrollTarget_ - scroll_) * std::min(1.0f, dt * 14.0f);
        if (std::fabs(scrollTarget_ - scroll_) < 0.5f) scroll_ = scrollTarget_;
        scroll_ = std::min(scroll_, maxScroll_);
    }
    // A row the footer cuts shows in part, fading out above it: there is more below. After a
    // drag the page settles on whole rows: the cut row comes fully in if most of it showed,
    // else goes out.
    const bool moving = std::fabs(scrollTarget_ - scroll_) > 0.5f || now - draggedAt_ < kSettleMs;
    auto cutAtFooter = [&](const Placed& p, int o) { return p.s != Section::Hero && p.top - o < viewBottom() && p.bottom - o > viewBottom(); };
    if (!moving && settle_) {
        settle_ = false;
        const int o = (int)std::lround(scroll_);
        for (const Placed& p : placed_) {
            if (!cutAtFooter(p, o)) continue;
            const bool mostlyIn = 2 * (viewBottom() - (p.top - o)) > p.bottom - p.top;
            scrollTarget_ = std::max(0.0f, std::min((float)(mostlyIn ? p.bottom - viewBottom() : p.top - viewBottom()), maxScroll_));
        }
    }
    const int off = (int)std::lround(scroll_);
    const SDL_Rect band{0, 0, W, viewBottom()};

    ui::ClipTo(r, band, band);
    for (const Placed& p : placed_) {
        if (p.bottom - off < 0 || p.top - off > band.h) continue;
        if (p.s == Section::Hero) {
            drawHero(r, portrait ? SDL_Rect{0, p.top - off, W, m.heroH} : SDL_Rect{M, p.top - off, W - 2 * M, m.heroH});
            ui::ClipTo(r, band, band);
        } else {
            drawSection(r, p.s, p.top - off, band.h);
        }
    }
    SDL_RenderSetClipRect(r, nullptr);
    // More below: the content fades out above the footer instead of stopping at a hard edge.
    const bool cut = std::any_of(placed_.begin(), placed_.end(), [&](const Placed& p) { return cutAtFooter(p, off); });
    if ((moving || cut) && scroll_ < maxScroll_ - 1) {
        const int fh = std::min(56, band.h / 8);
        FillVerticalGradient(r, SDL_Rect{0, band.h - fh, W, fh}, WithAlpha(T().backgroundDark, 0), WithAlpha(T().backgroundDark, 235));
    }
    drawHeader(r, off);
    ui::HintBar(r, {{"A", "Open"}, {"B", "Menu"}});
}

void HomeScreen::drawSection(SDL_Renderer* r, Section s, int top, int clipBottom) {
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, M = L.marginX;
    Metrics m = metrics();
    if (L.cls == ui::SizeClass::Portrait) { m.cover = (W - 2 * M - 2 * m.coverGap) / 3; m.dlW = W - 2 * M; }
    const SDL_Rect band{0, 0, W, clipBottom};
    const bool rowFocused = focus_ == s;
    ui::Row& row = rowOf(s);
    const int rowIdx = (int)s - 1;

    // Heading, and on the right: "All downloads", or the focused game's title.
    TTF_Font* hf = ui::Font(ui::Style::Subheading);
    const int headingH = TextHeight(hf);
    int rightW = 0;
    if (s == Section::Downloading) {
        const std::string all = "All downloads";
        const int pw = ui::PillWidth(all, SDL_Color{0, 0, 0, 0}, Icon::ChevronRight);
        const SDL_Rect pill = ui::Pill(r, W - M - pw, top + (headingH - ui::Kit().pillH) / 2, all, SDL_Color{0, 0, 0, 0},
                                       Icon::ChevronRight, false, -1);
        ui::TouchIn(pill, band, kTapAllDownloads);
        rightW = pw + 16;
    } else if (rowFocused && !TouchMode() && row.focused() < rowCount(s)) {
        const std::string t = s == Section::Added ? model_.recentlyAdded[row.focused()].label
                                                  : model_.continueBrowsing[row.focused()].title;
        TTF_Font* lf = ui::Font(ui::Style::Label);
        const int maxW = std::max(0, (W - 2 * M) - TextWidth(hf, sectionTitle(s)) - 32);
        const std::string fitted = Ellipsize(lf, t, maxW);
        const int tw = TextWidth(lf, fitted);
        DrawText(r, lf, fitted, W - M - tw, top + (headingH - TextHeight(lf)) / 2 + 1, WithAlpha(T().textPrimary, 173));
        rightW = tw + 16;
    }
    DrawText(r, hf, Ellipsize(hf, sectionTitle(s), W - 2 * M - rightW), M, top, T().textPrimary);

    const int itemW = s == Section::Downloading ? m.dlW : m.cover;
    const int itemH = s == Section::Downloading ? m.dlH : m.cover;
    const SDL_Rect area{M - ui::kGridLift, top + headingH + m.headingGap, W - 2 * M + 2 * ui::kGridLift, itemH + 2 * ui::kGridLift};
    row.layout(area, itemW, itemH, m.coverGap, rowCount(s));
    row.render(r, [&](int i, SDL_Rect box, bool focused) {
        ui::ClipTo(r, area, band);
        const bool f = focused && rowFocused;
        const int id = kTapRow + rowIdx * kTapRowStride + i;
        if (s == Section::Downloading) {
            const Downloads::Entry& e = model_.downloading[i];
            const ThemeColors& t = T();
            const bool ring = f && !TouchMode();
            SDL_Rect c = box;
            if (ring) c.y -= 4;
            const int rad = L.cls == ui::SizeClass::Compact ? 14 : 16;
            if (ring) DrawGlow(r, c, rad, 22, WithAlpha(t.accentPrimary, 110));
            FillRoundedRect(r, c, rad, WithAlpha(t.textPrimary, ring ? 30 : 18));
            StrokeRoundedRect(r, c, rad, 1, WithAlpha(t.textPrimary, 28));
            if (ring) DrawFocusRing(r, c, rad, t.accentPrimary, 3, 3);
            const int pad = c.h * 10 / 84, s2 = c.h - 2 * pad;
            const SDL_Rect cv{c.x + pad, c.y + pad, s2, s2};
            ui::Card(r, cv, covers_.get(r, e.coverUrl), "", "", false, -1, e.coverUrl);
            const int tx = cv.x + cv.w + pad + 4, tw = c.x + c.w - pad - 6 - tx;
            TTF_Font* tf = ui::Font(ui::Style::Body, Weight::SemiBold);
            TTF_Font* sf = ui::Font(ui::Style::Caption);
            const int th = TextHeight(tf), sh = TextHeight(sf), barH = 6, g = 6;
            int ty = c.y + (c.h - th - g - barH - g - sh) / 2;
            DrawText(r, tf, Ellipsize(tf, e.title, tw), tx, ty, t.textPrimary);
            ty += th + g;
            const float prog = e.bytesTotal > 0 ? (float)e.bytesDone / (float)e.bytesTotal
                                                : e.state == Downloads::State::Downloading ? -1.0f : 0.0f;
            ui::Progress(r, SDL_Rect{tx, ty, tw, barH}, prog);
            ty += barH + g;
            DrawText(r, sf, Ellipsize(sf, StatusOf(e), tw), tx, ty, Mix(t.textSecondary, t.textPrimary, 0.45f));
        } else {
            const std::string url = s == Section::Added ? model_.recentlyAdded[i].imagePath : model_.continueBrowsing[i].coverUrl;
            ui::Card(r, box, covers_.get(r, url), "", "", f, -1, url);
        }
        SDL_Rect visible;
        if (SDL_IntersectRect(&area, &band, &visible)) ui::TouchIn(box, visible, id);
    });
    SDL_RenderSetClipRect(r, &band);
}
