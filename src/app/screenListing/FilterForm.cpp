#include "include/FilterForm.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Sheet.h"
#include "../../ui/Tokens.h"
#include "../../utils/include/UiUtils.h"
#include "FilterFormIds.h"

using namespace UiUtils;
namespace Ids = FilterFormIds;

FilterForm::FilterForm(std::vector<FilterField> fields, ApplyFn onApply)
    : fields_(std::move(fields)), onApply_(std::move(onApply)), choices_(fields_.size(), 0) {}

void FilterForm::show(bool show) {
    visible_ = show;
    if (!show) { pulldown_ = false; keyboardOpen_ = false; }
    else { rowScroll_.reset(); pullScroll_.reset(); }
}

void FilterForm::step(int row, int delta) {
    const int n = (int)fields_[row - 1].options.size();
    choices_[row - 1] = std::max(0, std::min(n - 1, choices_[row - 1] + delta));
}

void FilterForm::handleInput(const SDL_Event& e) {
    if (keyboardOpen_) {
        keyboard_.handleInput(e, search_, keyboardOpen_);
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const Uint8 b = e.cbutton.button;

    if (pulldown_) {
        const auto& options = fields_[focus_ - 1].options;
        int n = (int)options.size();
        if (b == BUTTON_DPAD_DOWN) pullIndex_ = (pullIndex_ + 1) % n;
        else if (b == BUTTON_DPAD_UP) pullIndex_ = (pullIndex_ + n - 1) % n;
        else if (b == BUTTON_A) { choices_[focus_ - 1] = pullIndex_; pulldown_ = false; }
        else if (b == BUTTON_B) pulldown_ = false;
        pullScroll_.reveal = true;   // the cursor moved: into view
        return;
    }
    rowScroll_.reveal = true;
    const int rows = applyIndex() + 1;
    if (b == BUTTON_DPAD_DOWN) focus_ = (focus_ + 1) % rows;
    else if (b == BUTTON_DPAD_UP) focus_ = (focus_ + rows - 1) % rows;
    else if ((b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) && segmented(focus_)) step(focus_, b == BUTTON_DPAD_RIGHT ? 1 : -1);
    else if (b == BUTTON_B) show(false);
    else if (b == BUTTON_A) {
        if (focus_ == 0) keyboardOpen_ = true;
        else if (focus_ == applyIndex()) { show(false); if (onApply_) onApply_(search_, choices_); }
        else if (segmented(focus_)) choices_[focus_ - 1] = (choices_[focus_ - 1] + 1) % (int)fields_[focus_ - 1].options.size();
        else { pulldown_ = true; pullIndex_ = choices_[focus_ - 1]; pullScroll_.reset(); }
    }
}

bool FilterForm::tap(int id) {
    if (!visible_ || id < kTapBase) return false;
    const Ids::Tap t = Ids::Decode(id - kTapBase);
    SDL_Event press;
    SDL_zero(press);
    press.type = press.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    press.cbutton.state = SDL_PRESSED;
    press.cbutton.which = -1;
    switch (t.kind) {
        case Ids::Kind::None: return false;
        case Ids::Kind::Option:   // an option of the open list
            if (pulldown_ && focus_ >= 1 && t.a < (int)fields_[focus_ - 1].options.size()) {
                choices_[focus_ - 1] = t.a;
                pulldown_ = false;
            }
            return true;
        case Ids::Kind::ClosePull: pulldown_ = false; return true;
        case Ids::Kind::Panel: return true;
        case Ids::Kind::Outside: show(false); return true;
        case Ids::Kind::Segment:   // a side-by-side option
            if (t.a < (int)fields_.size() && t.b < (int)fields_[t.a].options.size()) {
                focus_ = t.a + 1;
                choices_[t.a] = t.b;
            }
            return true;
        case Ids::Kind::Row: break;
    }
    if (t.a > applyIndex()) return true;
    if (keyboardOpen_) {
        if (t.a == 0) {   // the search field again: bring the keyboard back
            press.cbutton.button = BUTTON_A;
            keyboard_.handleInput(press, search_, keyboardOpen_);
            return true;
        }
        press.cbutton.button = BUTTON_B;   // anything else: done typing first
        keyboard_.handleInput(press, search_, keyboardOpen_);
    }
    pulldown_ = false;
    focus_ = t.a;
    press.cbutton.button = BUTTON_A;   // then act on it like the A button
    handleInput(press);
    return true;
}

bool FilterForm::scrollBy(int dyPixels) {
    if (!visible_) return false;
    if (keyboardOpen_) return true;
    return pulldown_ ? pullScroll_.scrollBy(dyPixels) : rowScroll_.scrollBy(dyPixels);
}

bool FilterForm::scrollToFraction(float fraction) {
    if (!visible_ || keyboardOpen_) return false;
    return pulldown_ ? pullScroll_.scrollToFraction(fraction) : rowScroll_.scrollToFraction(fraction);
}

void FilterForm::showForScreenshot(const std::string& what) {
    show(true);
    if (what == "typing") { search_ = "zel"; keyboardOpen_ = true; }
    if (what == "list" && !fields_.empty()) { focus_ = 1; pulldown_ = true; pullIndex_ = choices_[0]; }
    if (what == "scrolled" && !fields_.empty()) {   // the last field's list, dragged down a way
        focus_ = (int)fields_.size();
        pulldown_ = true;
        pullIndex_ = 0;
        pullScroll_.scrollBy(-4 * (ui::SheetRowHeight() + ui::SheetRowGap()));
    }
    if (what == "many") rowScroll_.scrollBy(-3 * (ui::SheetRowHeight() + ui::SheetRowGap()));   // the fields, dragged
}

void FilterForm::render(SDL_Renderer* r) {
    if (!visible_) return;
    const ui::LayoutInfo& L = ui::Layout();
    const std::string title = fields_.empty() ? "Search" : "Search & filter";
    const int rowH = ui::SheetRowHeight();

    if (pulldown_) {
        // The field's options fill the sheet; a tap outside goes back to the fields.
        const FilterField& f = fields_[focus_ - 1];
        const SDL_Rect area = ui::Sheet(r, f.label, "", ui::SheetOptionsHeight((int)f.options.size()), kTapBase + Ids::kClosePull,
                                        kTapBase + Ids::kPanel);
        ui::SheetOptions(r, area, f.options, pullIndex_, choices_[focus_ - 1], kTapBase + Ids::Option(0), pullScroll_);
        ui::HintBar(r, {{"DPAD", "Choose"}, {"A", "Select"}, {"B", "Cancel"}});
        return;
    }

    const bool empty = search_.empty();
    const std::string shown = empty ? std::string("Type to search\xE2\x80\xA6") : search_;
    if (keyboardOpen_) {
        // The search field with the keyboard under it (on Portrait the keyboard takes the
        // sheet's whole width: its keys need it).
        const bool portrait = L.cls == ui::SizeClass::Portrait;
        const int kbW = portrait ? SCREEN_W - 2 * ui::space::s2 : ui::SheetPanel("", 0).w - 2 * ui::SheetPad();
        const int kbH = OnscreenKeyboard::Height(kbW);
        const SDL_Rect area = ui::Sheet(r, title, "", rowH + ui::space::s4 + kbH, -1, kTapBase + Ids::kPanel);
        ui::SheetField(r, SDL_Rect{area.x, area.y, area.w, rowH}, "Search", shown, true, kTapBase + Ids::Row(0), ui::FieldEnd::Caret, empty);
        keyboard_.render(r, portrait ? (SCREEN_W - kbW) / 2 : area.x, area.y + rowH + ui::space::s4, kbW);
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Done"}});
        return;
    }

    const int contentH = ui::SheetRowsHeight(rowCount()) + ui::space::s5 + ui::Kit().buttonH;
    const SDL_Rect area = ui::Sheet(r, title, "", contentH, kTapBase + Ids::kOutside, kTapBase + Ids::kPanel);
    segmented_.assign(fields_.size(), false);
    for (size_t i = 0; i < fields_.size(); ++i)
        segmented_[i] = ui::SheetSegmentedFits(fields_[i].label, fields_[i].options, area.w - ui::SheetScrollbarW());
    // The rows above the button; when they don't all fit they scroll (drags, or with the focus).
    const SDL_Rect rows{area.x, area.y, area.w, std::max(rowH, area.h - ui::space::s5 - ui::Kit().buttonH)};
    int cursor = focus_ < rowCount() ? focus_ : -1;
    ui::SheetList(r, rows, rowCount(), rowH, cursor, rowScroll_, [&](int i, SDL_Rect row, bool whole) {
        const bool focused = i == focus_;
        const int id = kTapBase + Ids::Row(i);
        if (i == 0) {
            ui::SheetField(r, row, "Search", shown, focused, whole ? id : -1, ui::FieldEnd::None, empty);
        } else if (segmented(i)) {
            const FilterField& f = fields_[i - 1];
            ui::SheetSegmented(r, row, f.label, f.options, choices_[i - 1], focused, whole ? kTapBase + Ids::Segment(i - 1, 0) : -1);
        } else {
            const FilterField& f = fields_[i - 1];
            ui::SheetField(r, row, f.label, f.options[choices_[i - 1]], focused, whole ? id : -1);
        }
        if (!whole) ui::TouchIn(row, rows, id);   // half in view: its visible part focuses it
    });
    if (cursor >= 0) focus_ = cursor;
    const std::string apply = fields_.empty() ? "Search" : "Apply filters";
    const int aw = std::max(ui::Kit().buttonH * 2, ui::ButtonWidth(ui::ButtonKind::Primary, Icon::Search, apply));
    ui::Button(r, area.x + area.w - aw, area.y + area.h - ui::Kit().buttonH, ui::ButtonKind::Primary, Icon::Search, apply,
               focus_ == applyIndex(), kTapBase + Ids::Row(applyIndex()), -1, aw);
    if (segmented(focus_)) ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Next"}, {"B", "Close"}});
    else ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Edit"}, {"B", "Close"}});
}
