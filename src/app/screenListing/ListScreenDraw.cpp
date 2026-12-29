// ListScreenDraw.cpp: drawing the game list (ListScreen) on the UI kit. The header with the
// page pill, the controls row (search, card size, cover shape), the grid of cards, the footer.
// Everything is laid out above ui::Layout().footerH (the hints, and the portrait tab bar).
#include <algorithm>
#include "include/ListScreen.h"
#include "GridModel.h"
#include "../../art/CoverShape.h"
#include "../../ui/Components.h"
#include "../../ui/InlineTrailerMath.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"

using namespace UiUtils;

namespace {
const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }

// A PC with the mouse in use: is the pointer over this box (the screen's own units)?
bool pointerOver(SDL_Renderer* r, const SDL_Rect& box) {
    if (!SDL_GetMouseFocus()) return false;
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    float sx = 1, sy = 1;
    SDL_RenderGetScale(r, &sx, &sy);
    SDL_Rect viewport{0, 0, 0, 0};
    SDL_RenderGetViewport(r, &viewport);
    const SDL_Point at{(int)(mx / std::max(0.01f, sx)) - viewport.x, (int)(my / std::max(0.01f, sy)) - viewport.y};
    return SDL_PointInRect(&at, &box);
}
}  // namespace

// Results from many sites (global search, All Sites): their cards say which console and site.
bool ListScreen::manySites() const {
    return !items.empty() && !items[0].site.empty() && items[0].site != romSite;
}

// Covers while browsing; compact rows while a keyboard is up (the search field). Global search
// always shows rows (cover, title, console, size, sites).
bool ListScreen::imageMode() const {
    if (global) return false;
    return tallGridMode && !(searchBar_ && searchBar_->typing());
}

// The controls row at y: the search field on the left, the site's filter chips after it, the
// card size and cover shape on the right: one line, so the grid keeps its room. On Portrait the
// search field takes a line of its own, with the page pill (pill) at its right end, and the
// chips one under the size and shape (drawTop); with the tab bar (a phone, no controller) the size
// joins the search line (the pill short) and the shape stays in Settings, so the grid gets the
// line. bottom: where the row ends.
void ListScreen::drawControls(SDL_Renderer* r, int y, const std::string& pill, int& bottom) {
    using namespace GridModel;
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const bool narrow = portrait || L.cls == ui::SizeClass::Compact;
    const int W = SCREEN_W, M = L.marginX, segH = ui::Kit().segmentedH;
    const bool search = hasSearchSlot();
    const Slot slot = SlotAt(controlsCursor_, search);
    const bool on = onControls_ && !(searchBar_ && searchBar_->typing());
    const std::vector<std::string>& sizes = SizeLabels();
    const std::vector<std::string>& shapes = ShapeLabels(narrow);
    const int shapeW = ui::SegmentedWidth(shapes), sizeW = ui::SegmentedWidth(sizes);
    const bool ownLine = search && portrait;
    const bool oneLine = ownLine && L.tabBarH > 0;   // field, size and pill share the line; no shape
    const int pillW = pill.empty() ? 0 : ui::PillWidth(pill) + ui::space::s3;
    const int shapeX = W - M - shapeW;
    const int sizeX = oneLine ? W - M - pillW - sizeW : shapeX - ui::space::s3 - sizeW;

    // The search slot: its width, and whether it needs a line of its own (Portrait).
    int searchW = 0;
    const bool chipsHere = filterBar_ && !portrait;
    if (searchBar_) {
        if (oneLine) searchW = sizeX - ui::space::s3 - M;
        else if (portrait) searchW = W - 2 * M - pillW;
        else if (chipsHere) searchW = std::min(ui::Kit().buttonH * 6, std::max(ui::Kit().buttonH * 4, (W - 2 * M) * 22 / 100));
        else searchW = std::min(sizeX - ui::space::s4 - M, std::max(ui::Kit().buttonH * 6, (W - 2 * M) * 35 / 100));
    }
    const int segY = ownLine && !oneLine ? y + segH + L.gap / 2 : y;
    if (ownLine && pillW) ui::Pill(r, W - M - pillW + ui::space::s3, y + (segH - ui::Kit().pillH) / 2, pill);
    if (searchBar_) searchBar_->renderField(r, SDL_Rect{M, y, searchW, segH}, on && slot.part == Part::Search);
    if (chipsHere) {   // between the field and the size, scrolling sideways when they don't fit
        const int inset = ui::space::s1, x0 = M + searchW + ui::space::s3 - inset;
        filterBar_->render(r, SDL_Rect{x0, y + (segH - FilterBar::Height()) / 2, sizeX - ui::space::s3 + inset - x0, FilterBar::Height()},
                           onChips_ && !(searchBar_ && searchBar_->typing()));
    }
    ui::Segmented(r, sizeX, segY, sizes, SizeOption(Art::CurrentCardSize()), on && slot.part == Part::Size, slot.option, kTapSize);
    if (!oneLine)
        ui::Segmented(r, shapeX, segY, shapes, ShapeOption(Art::CurrentCoverShape()), on && slot.part == Part::Shape, slot.option, kTapShape);
    bottom = segY + segH;
}

SDL_Rect ListScreen::drawTop(SDL_Renderer* r) {
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    std::string eyebrow, head, pill;
    if (global) {
        eyebrow = "All sites";
        head = global->title();   // the result count is in the search field
    } else {
        eyebrow = romSite;
        head = title;
        const bool phoneLine = L.cls == ui::SizeClass::Portrait && L.tabBarH > 0 && hasSearchSlot();   // beside the card size
        pill = GridModel::PagePill(grid_.focused(), perPage_, firstPage_, pagination.totalPages, items.size(),
                                   showingSearch_, phoneLine);   // catalog search results; a site's own are paged
    }
    // The pill sits at the right of the title line, below the global downloads pill; on Portrait,
    // where the title needs the width, at the right of the search line.
    const bool pillInControls = !global && ui::Layout().cls == ui::SizeClass::Portrait && hasSearchSlot();
    const int pillW = pill.empty() || pillInControls ? 0 : ui::PillWidth(pill);
    const SDL_Rect hr = ui::Header(r, eyebrow, head, pillW ? pillW + ui::space::s4 : 0, kTapBack);
    int bottom = hr.y + hr.h;
    if (pillW) {
        const int py = std::max(hr.y + hr.h - ui::Kit().pillH, ui::kOverlayPillBottom + ui::space::s1);
        ui::Pill(r, W - M - pillW, py, pill);
        bottom = std::max(bottom, py + ui::Kit().pillH);
    }
    int top;
    if (global) {
        // The field, then the console chips (their focus ring fits in the band's inset).
        const int y = bottom + L.gap / 2;
        global->renderBar(r, y);
        top = y + global->barHeight() + L.gap / 2;
        if (global->showChips()) {
            const int inset = ui::space::s1;
            global->renderChips(r, SDL_Rect{M - inset, top, W - 2 * M + 2 * inset, global->chipsHeight()});
            top += global->chipsHeight();
        }
        top += L.gap / 2;
    } else {
        drawControls(r, bottom + L.gap * 3 / 4, pillInControls ? pill : std::string(), top);
        if (filterBar_ && ui::Layout().cls == ui::SizeClass::Portrait) {   // the chips, a line of their own (their focus ring fits in the band's inset)
            const int y = top + L.gap / 2, inset = ui::space::s1;
            filterBar_->render(r, SDL_Rect{M - inset, y, W - 2 * M + 2 * inset, FilterBar::Height()},
                               onChips_ && !(searchBar_ && searchBar_->typing()));
            top = y + FilterBar::Height();
        }
        top += L.gap;
    }
    const int end = (global && global->compact()) ? global->keyboardTop() - L.gap
                  : (searchBar_ && searchBar_->typing()) ? searchBar_->keyboardTop() - L.gap
                  : H - L.footerH;
    return SDL_Rect{M - ui::kGridLift, top, W - 2 * M + 2 * ui::kGridLift, std::max(1, end - top)};
}

void ListScreen::drawItem(SDL_Renderer* r, int index, SDL_Rect box, bool focused, bool covers, const SDL_Rect& area) {
    const ListItem& it = items[index];
    const bool elsewhere = (global && (global->barFocused() || global->compact())) || onControls_ || onChips_ ||
                           (searchBar_ && searchBar_->typing());
    focused = focused && !elsewhere;
    // Only cards mostly in view take taps (not the ones half under the header or the footer).
    const int cy = box.y + box.h / 2;
    const int touchId = !modalOpen() && cy > area.y && cy < area.y + area.h ? index : -1;
    const std::string label = it.label.empty() ? "(No title)" : it.label;
    // Results from many sites: "Console · Site" under the title (on every card, so they line up).
    const bool withSub = manySites();
    const std::string sub = !withSub ? "" : it.site.empty() ? " " : it.consoleName + "  \xC2\xB7  " + it.siteBadge();
    SDL_Texture* tex = index < (int)textures.size() ? textures[index] : nullptr;
    SDL_Texture* logo = nullptr;
    if (!tex) {   // no cover at all, or none to be had: the site's logo says so
        bool noCover = it.imagePath.empty();
        if (!noCover) {
            std::lock_guard<std::mutex> lock(downloadMutex);
            noCover = failedImages.count(it.imagePath) > 0;
        }
        if (noCover) logo = logoFor(r, it.site.empty() ? romSite : it.site);
    }
    if (global) {
        drawResult(r, it, box, tex ? tex : logo, tex ? it.imagePath : it.site, focused, touchId);
        return;
    }
    if (!covers) {
        ui::ListRow(r, box, tex, label, withSub ? sub : it.consoleName, {}, -1, focused, touchId, it.imagePath);
        return;
    }
    ui::Card(r, box, tex, label, sub, focused, touchId, it.imagePath, logo);
    // The trailer: on the focused card, or with the mouse in use on the card under the pointer.
    const bool pointerInUse = ui::Layout().desktop && TouchMode();
    const int hovered = pointerInUse && touchId >= 0 && pointerOver(r, box) ? index : -1;
    if (ui::TrailerCard(pointerInUse, focused ? index : -1, hovered) == index) trailerFrame(r, index, box, !sub.empty(), area);
}

// A global search result: cover, title, console; at the right its size (a chip) and the sites
// that have it (a pill). Compact rows while typing, and Portrait, say it all on the second line.
void ListScreen::drawResult(SDL_Renderer* r, const ListItem& it, SDL_Rect box, SDL_Texture* icon, const std::string& key,
                            bool focused, int touchId) {
    const std::string label = it.label.empty() ? "(No title)" : it.label;
    const std::string sites = SearchGroups::SitesText(it);
    const int gap = ui::space::s2;
    const int sizeW = it.size.empty() ? 0 : ui::ChipWidth(it.size);
    const int sitesW = sites.empty() ? 0 : ui::PillWidth(sites);
    const int trailing = sizeW + sitesW + (sizeW && sitesW ? gap : 0);
    const ui::SizeClass cls = ui::Layout().cls;
    const bool inLine = global->compact() || cls == ui::SizeClass::Portrait || trailing > box.w / 3;
    if (inLine) {
        // Typing on Compact: the rows are half the width, the console alone fits.
        const bool details = !(global->compact() && cls == ui::SizeClass::Compact);
        ui::ListRow(r, box, icon, label, SearchGroups::RowSub(it, details), {}, -1, focused, touchId, key);
        return;
    }
    const SDL_Rect row = ui::ListRow(r, box, icon, label, SearchGroups::RowSub(it, false), {}, -1, focused, touchId, key, trailing);
    int x = row.x + row.w - ui::ListRowTextInset(row.h) - trailing;
    if (sizeW) {
        ui::Chip(r, x, row.y + (row.h - ui::Kit().chipH) / 2, it.size);
        x += sizeW + gap;
    }
    if (sitesW) ui::Pill(r, x, row.y + (row.h - ui::Kit().pillH) / 2, sites);
}

void ListScreen::drawEmpty(SDL_Renderer* r, const SDL_Rect& area) {
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, M = L.marginX, cy = area.y + area.h / 2;
    const std::string head = global ? global->emptyTitle() : searchGames_ ? "No games match" : "Nothing here";
    const std::string sub = global ? global->emptyHint()
                          : searchGames_ ? "Try other words, or Search on the home screen for live results."
                          : "Try another search or filter.";
    TTF_Font* hf = ui::Font(ui::Style::Heading);
    TTF_Font* bf = ui::Font(ui::Style::Body);
    if (global && global->liveRunning()) DrawSpinner(r, W / 2, cy - TextHeight(hf) * 2, TextHeight(bf) / 2, T().accentPrimary);
    RenderTextCentered(r, hf, Ellipsize(hf, head, W - 2 * M), W / 2, cy - TextHeight(hf) / 2, Color(T().textPrimary));
    RenderTextCentered(r, bf, Ellipsize(bf, sub, W - 2 * M), W / 2, cy + TextHeight(bf), Color(lo()));
}

// The footer: what is focused and where the list comes from (left), the hints (right). On
// Portrait the hints take the line; a spinner shows a page loading.
void ListScreen::drawFooter(SDL_Renderer* r) {
    if (modalOpen() || (searchBar_ && searchBar_->typing())) return;   // the keyboard / dialog draws its own
    if (global && global->mode() == GlobalSearchController::Mode::Filters) return;   // the sheet draws its own
    if (global && global->compact()) { ui::HintBar(r, global->hints()); return; }   // under the keyboard
    const ui::LayoutInfo& L = ui::Layout();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const std::string position = items.empty() ? "" : std::to_string(grid_.focused() + 1) + " / " + std::to_string(items.size());
    std::string status;
    bool spinner = false;
    if (global) {
        const std::string where = global->footerStatus();
        status = position.empty() ? where : where.empty() ? position : position + "  \xC2\xB7  " + where;
        spinner = global->liveRunning();
    } else if (loadingMore) {
        status = "Loading more\xE2\x80\xA6";
        spinner = true;
    } else {
        status = position;
        if (!position.empty() && !sourceNote.empty() && !filterActive) status += "  \xC2\xB7  " + sourceNote;   // filter results come from the site
    }
    TTF_Font* lf = ui::Font(ui::Style::Label);
    const int cy = H - L.tabBarH - (L.footerH - L.tabBarH) / 2;
    int x = M;
    if (spinner) {
        const int rad = TextHeight(lf) / 3;
        DrawSpinner(r, x + rad, cy, rad, T().accentPrimary);
        x += 2 * rad + ui::space::s2;
    }
    if (!portrait && !status.empty())
        DrawText(r, lf, Ellipsize(lf, status, (W - 2 * M) / 2 - (x - M)), x, cy - TextHeight(lf) / 2, WithAlpha(T().textPrimary, 173));

    std::vector<Hint> hints;
    if (global) hints = global->hints();
    else if (onControls_ || onChips_) hints = {{"A", "Choose"}, {"B", "Games"}};   // B: back down to the grid
    else {
        if (pagination.totalPages > 1) hints.push_back({"LR", "Page"});
        if (hasSearchSlot() && !TouchMode()) hints.push_back({"Y", "Search"});   // touch: tap the field
        hints.push_back({"A", "Open"});
        hints.push_back({"B", "Back"});
    }
    ui::HintBar(r, hints);
}

void ListScreen::render(SDL_Renderer* r, TTF_Font* font) {
    (void)font;
    updateTextures(r);
    if (global) global->update();
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, M = L.marginX;

    // The focused game's cover, blurred, behind everything (the mockups).
    const int focus = items.empty() ? -1 : std::min(grid_.focused(), (int)items.size() - 1);
    SDL_Texture* backdrop = focus >= 0 && focus < (int)textures.size() ? textures[focus] : nullptr;
    ui::Backdrop(r, backdrop, backdrop ? items[focus].imagePath : "");

    const SDL_Rect area = drawTop(r);
    const bool covers = imageMode();
    ui::GridMetrics gm;
    if (covers) {
        const Art::CoverShape shape = Art::CurrentCoverShape();
        const bool withSub = manySites();
        gm = GridModel::CardMetrics(ui::GridFor(W - 2 * M, shape, Art::CurrentCardSize(), L.cls), shape, ui::CardTextHeight(withSub));
    } else if (global && !global->compact()) {   // global search: one result a row
        gm = {1, W - 2 * M, ui::Kit().rowH, 0, ui::space::s3};
    } else {   // rows of results above the keyboard
        const int columns = L.cls == ui::SizeClass::Portrait ? 1
                          : std::max(2, ui::GridFor(W - 2 * M, Art::CoverShape::Wide, Art::CardSize::Big, L.cls).columns - 1);
        gm = {columns, (W - 2 * M - (columns - 1) * L.gap) / columns, ui::Kit().rowH, 0, L.gap};
    }
    // Within the footer line (a card taller than the area scrolls inside it).
    const SDL_Rect gridArea = area;
    grid_.layout(gridArea, gm, (int)items.size());

    // Covers for the rows in view and the next two (loaded by the threads, never here); the
    // next page while two screens of rows are still left below. firstVisible() is the first
    // row whole in view: the one above it may show in part (a short area, e.g. over a keyboard).
    const int first = grid_.firstVisible(), perScreen = grid_.itemsPerScreen();
    for (int i = std::max(0, first - gm.columns); i < first + perScreen + 3 * gm.columns && i < (int)items.size(); ++i)
        if (!textures[i]) queueCover(i);
    if (!loadingMore && onPageChange && pagination.totalPages > 1 && pagination.currentPage < pagination.totalPages &&
        (int)items.size() - (first + perScreen) < 2 * perScreen)
        requestPage(pagination.currentPage + 1);

    focusedSeen_ = false;
    grid_.render(r, [&](int i, SDL_Rect box, bool f) { drawItem(r, i, box, f, covers, gridArea); });
    if (!focusedSeen_) rest_.Reset();   // focus is on the controls, a keyboard, or nothing

    // Scrollbar (draggable) when the list is longer than the view.
    const float maxScroll = grid_.maxScroll();
    if (maxScroll > 0) {
        const int x = W - M / 2;
        DrawScrollbar(r, x, gridArea.y, gridArea.h, (float)gridArea.h / grid_.contentHeight(), grid_.scroll() / maxScroll);
        if (!modalOpen() && !(global && global->mode() == GlobalSearchController::Mode::Filters))
            Touch::AddScrollbar(SDL_Rect{x - 1, gridArea.y, M / 2, gridArea.h});
    }

    if (items.empty()) drawEmpty(r, area);
    drawFooter(r);
    if (global) global->renderOverlay(r);
    if (searchBar_) searchBar_->renderKeyboard(r);
    if (filterBar_) filterBar_->renderList(r);
}
