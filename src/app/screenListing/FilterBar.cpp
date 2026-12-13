#include "include/FilterBar.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../globalSearch/SearchGroups.h"
#include "../../ui/Components.h"
#include "../../ui/Effects.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"
#include "GridModel.h"

using namespace UiUtils;

namespace {
const ThemeColors& T() { return Theme::getInstance().colors(); }
const char* kClear = "Clear";
int gap() { return ui::space::s2; }
int inset() { return ui::space::s1; }   // room for the focus ring around the chips
int listRowH() { return ui::Kit().chipH + ui::space::s3; }
int listPad() { return ui::space::s1; }
}  // namespace

FilterBar::FilterBar(std::vector<FilterField> fields, ChangeFn onChange)
    : fields_(std::move(fields)), onChange_(std::move(onChange)), choices_(fields_.size(), 0) {}

void FilterBar::setChoices(std::vector<int> choices) {
    choices.resize(fields_.size(), 0);
    choices_ = std::move(choices);
}

int FilterBar::Height() { return ui::Kit().chipH + 2 * inset(); }

int FilterBar::chipCount() const { return (int)fields_.size() + (GridModel::FiltersChosen(choices_) ? 1 : 0); }

std::string FilterBar::chipLabel(int chip) const {
    return isClear(chip) ? kClear : GridModel::FilterChipLabel(fields_[chip], choices_[chip]);
}

void FilterBar::activate(int chip) {
    if (chip < 0 || chip >= chipCount()) return;
    cursor_ = chip;
    reveal_ = true;
    if (isClear(chip)) {   // every field back to its first option
        choices_.assign(fields_.size(), 0);
        cursor_ = std::max(0, chipCount() - 1);
        open_ = -1;
        if (onChange_) onChange_(choices_);
        return;
    }
    if (fields_[chip].options.empty()) return;
    open_ = chip;
    listCursor_ = std::max(0, std::min(choices_[chip], (int)fields_[chip].options.size() - 1));
    listScroll_.reset();
}

void FilterBar::choose(int option) {
    if (open_ < 0 || option < 0 || option >= (int)fields_[open_].options.size()) return;
    const bool changed = choices_[open_] != option;
    choices_[open_] = option;
    open_ = -1;
    if (changed && onChange_) onChange_(choices_);
}

bool FilterBar::handleInput(const SDL_Event& e, bool focused) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return listOpen();
    const Uint8 b = e.cbutton.button;
    if (listOpen()) {
        const int n = (int)fields_[open_].options.size();
        if (b == BUTTON_DPAD_DOWN) listCursor_ = (listCursor_ + 1) % n;
        else if (b == BUTTON_DPAD_UP) listCursor_ = (listCursor_ + n - 1) % n;
        else if (b == BUTTON_A) choose(listCursor_);
        else if (b == BUTTON_B) open_ = -1;
        else if (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) {   // the neighbour's list
            const int next = open_ + (b == BUTTON_DPAD_RIGHT ? 1 : -1);
            if (next >= 0 && next < (int)fields_.size()) activate(next);
        }
        listScroll_.reveal = true;
        return true;
    }
    if (!focused) return false;
    if (b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) {
        const int next = cursor_ + (b == BUTTON_DPAD_RIGHT ? 1 : -1);
        if (next < 0 || next >= chipCount()) return false;   // past an end: the screen's neighbour
        cursor_ = next;
        reveal_ = true;
        return true;
    }
    if (b == BUTTON_A) { activate(cursor_); return true; }
    return false;
}

void FilterBar::render(SDL_Renderer* r, SDL_Rect band, bool focused) {
    const int n = chipCount();
    if (n == 0) return;
    cursor_ = std::max(0, std::min(cursor_, n - 1));
    std::vector<int> widths;
    for (int i = 0; i < n; ++i) widths.push_back(ui::ChipWidth(chipLabel(i), isClear(i) ? Icon::Close : Icon::ExpandMore));
    viewW_ = band.w - 2 * inset();
    maxScroll_ = (float)std::max(0, SearchGroups::ChipsWidth(widths, gap()) - viewW_);
    if (reveal_) {
        scroll_ = SearchGroups::ChipScroll(widths, gap(), listOpen() ? open_ : cursor_, viewW_, ui::Kit().chipH, scroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));

    chipRects_.assign(n, SDL_Rect{0, 0, 0, 0});
    SDL_RenderSetClipRect(r, &band);
    int x = band.x + inset() - (int)scroll_;
    const int y = band.y + inset();
    for (int i = 0; i < n; ++i) {
        const SDL_Rect c{x, y, widths[i], ui::Kit().chipH};
        chipRects_[i] = c;
        if (c.x + c.w > band.x && c.x < band.x + band.w) {
            const bool chosen = !isClear(i) && choices_[i] != 0;
            const bool lit = (focused && !listOpen() && i == cursor_) || i == open_;
            ui::Chip(r, x, y, chipLabel(i), chosen, lit, -1, isClear(i) ? Icon::Close : Icon::ExpandMore);
            ui::TouchIn(c, band, kTapBase + GridModel::FilterTapChip(i));
        }
        x += widths[i] + gap();
    }
    SDL_RenderSetClipRect(r, nullptr);
}

void FilterBar::renderList(SDL_Renderer* r) {
    if (!listOpen()) return;
    const ui::LayoutInfo& L = ui::Layout();
    const FilterField& f = fields_[open_];
    const int n = (int)f.options.size();
    const SDL_Rect anchor = open_ < (int)chipRects_.size() ? chipRects_[open_] : SDL_Rect{L.marginX, SCREEN_H / 4, 0, 0};

    // As wide as the longest option (within the screen), hanging just under its chip.
    TTF_Font* font = ui::Font(ui::Style::Body);
    const int rowH = listRowH(), pad = listPad();
    const int textInset = ui::ListRowTextInset(rowH), check = rowH * 2 / 5;
    int textW = 0;
    for (const auto& o : f.options) textW = std::max(textW, TextWidth(font, o));
    const int maxW = SCREEN_W - 2 * L.marginX;
    const int w = std::min(maxW, std::max({anchor.w, ui::Kit().buttonH * 4,
                                           textW + 2 * textInset + check + ui::space::s2 + 2 * pad + ui::SheetScrollbarW()}));
    const int x = std::max(L.marginX, std::min(anchor.x, SCREEN_W - L.marginX - w));
    const int top = anchor.y + anchor.h + ui::space::s2;
    const int bottomLimit = SCREEN_H - L.footerH - ui::space::s2;
    // Whole rows only (SheetList puts SheetRowGap() between them).
    const int step = rowH + ui::SheetRowGap();
    const int rows = std::max(1, std::min(n, (bottomLimit - top - 2 * pad + ui::SheetRowGap()) / step));
    const SDL_Rect panel{x, top, w, rows * step - ui::SheetRowGap() + 2 * pad};
    const int rad = ui::Kit().chipH / 2;

    // Taps outside close it; the panel's own padding does nothing.
    Touch::Block();
    Touch::AddItem(SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, kTapBase + GridModel::kFilterTapOutside);
    Touch::AddItem(panel, kTapBase + GridModel::kFilterTapEnd);   // decodes to nothing: taken, no action
    if (ui::EffectsOn()) DrawShadow(r, panel, rad, 28, 150, 8);
    FillRoundedRect(r, panel, rad, WithAlpha(T().cardBackground, 250));
    StrokeRoundedRect(r, panel, rad, 1, WithAlpha(T().textPrimary, 30));

    const SDL_Rect area{panel.x + pad, panel.y + pad, panel.w - 2 * pad, panel.h - 2 * pad};
    const bool cursorShown = !TouchMode();
    ui::SheetList(r, area, n, rowH, listCursor_, listScroll_, [&](int i, SDL_Rect row, bool whole) {
        const bool chosen = i == choices_[open_];
        const bool lit = cursorShown && i == listCursor_;
        if (lit) {
            FillRoundedRect(r, row, rad - pad, WithAlpha(T().accentPrimary, 41));
            StrokeRoundedRect(r, row, rad - pad, 1, WithAlpha(T().accentPrimary, 178));
        }
        const int tw = row.w - 2 * textInset - check - ui::space::s2;
        DrawText(r, font, Ellipsize(font, f.options[i], tw), row.x + textInset, row.y + (rowH - TextHeight(font)) / 2,
                 chosen || lit ? T().textPrimary : Mix(T().textSecondary, T().textPrimary, 0.45f));
        if (chosen) DrawIcon(r, Icon::Check, row.x + row.w - textInset - check / 2, row.y + rowH / 2, check, T().accentPrimary);
        const int id = kTapBase + GridModel::FilterTapOption(i);
        if (whole) Touch::AddItem(row, id);
        else ui::TouchIn(row, area, id);
    });
    ui::HintBar(r, {{"DPAD", "Choose"}, {"A", "Select"}, {"B", "Close"}});
}

bool FilterBar::tap(int id) {
    if (id < kTapBase || id > kTapBase + GridModel::kFilterTapEnd) return false;
    const GridModel::FilterTap t = GridModel::FilterTapOf(id - kTapBase);
    switch (t.kind) {
        case GridModel::FilterTap::Chip:
            if (t.index == open_) open_ = -1;   // its list again: closes it
            else activate(t.index);
            break;
        case GridModel::FilterTap::Option: choose(t.index); break;
        case GridModel::FilterTap::Outside: open_ = -1; break;
        case GridModel::FilterTap::None: break;   // the open list's padding
    }
    return true;
}

bool FilterBar::scrollBy(int dyPixels) {
    if (!listOpen()) return false;
    listScroll_.scrollBy(dyPixels);
    return true;
}

bool FilterBar::scrollToFraction(float fraction) { return listOpen() && listScroll_.scrollToFraction(fraction); }

bool FilterBar::dragX(int dxPixels) {
    if (listOpen() || maxScroll_ <= 0.0f) return false;
    scroll_ = std::max(0.0f, std::min(scroll_ - dxPixels, maxScroll_));
    return true;
}

void FilterBar::openForScreenshot(int chip) {
    if (chip >= 0 && chip < (int)fields_.size()) activate(chip);
}
