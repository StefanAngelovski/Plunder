#include "include/FilterForm.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Sheet.h"
#include "../../ui/Tokens.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

FilterForm::FilterForm(std::vector<FilterField> fields, ApplyFn onApply)
    : fields_(std::move(fields)), onApply_(std::move(onApply)), choices_(fields_.size(), 0) {}

void FilterForm::show(bool show) {
    visible_ = show;
    if (!show) { pulldown_ = false; keyboardOpen_ = false; }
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
        return;
    }
    const int rows = applyIndex() + 1;
    if (b == BUTTON_DPAD_DOWN) focus_ = (focus_ + 1) % rows;
    else if (b == BUTTON_DPAD_UP) focus_ = (focus_ + rows - 1) % rows;
    else if ((b == BUTTON_DPAD_LEFT || b == BUTTON_DPAD_RIGHT) && segmented(focus_)) step(focus_, b == BUTTON_DPAD_RIGHT ? 1 : -1);
    else if (b == BUTTON_B) show(false);
    else if (b == BUTTON_A) {
        if (focus_ == 0) keyboardOpen_ = true;
        else if (focus_ == applyIndex()) { show(false); if (onApply_) onApply_(search_, choices_); }
        else if (segmented(focus_)) choices_[focus_ - 1] = (choices_[focus_ - 1] + 1) % (int)fields_[focus_ - 1].options.size();
        else { pulldown_ = true; pullIndex_ = choices_[focus_ - 1]; }
    }
}

bool FilterForm::tap(int id) {
    const int t = id - kTapBase;
    if (!visible_ || t < 0) return false;
    SDL_Event press;
    SDL_zero(press);
    press.type = press.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    press.cbutton.state = SDL_PRESSED;
    press.cbutton.which = -1;
    if (t >= kOptionTap) {   // an option of the open list
        if (pulldown_ && focus_ >= 1) { choices_[focus_ - 1] = t - kOptionTap; pulldown_ = false; }
        return true;
    }
    if (t == kClosePull) { pulldown_ = false; return true; }
    if (t == kPanelTap) return true;
    if (t == kOutsideTap) { show(false); return true; }
    if (t >= kSegmentTap) {   // a side-by-side option
        const int field = (t - kSegmentTap) / 16, option = (t - kSegmentTap) % 16;
        if (field < (int)fields_.size() && option < (int)fields_[field].options.size()) {
            focus_ = field + 1;
            choices_[field] = option;
        }
        return true;
    }
    if (keyboardOpen_) {
        if (t == 0) {   // the search field again: bring the keyboard back
            press.cbutton.button = BUTTON_A;
            keyboard_.handleInput(press, search_, keyboardOpen_);
            return true;
        }
        press.cbutton.button = BUTTON_B;   // anything else: done typing first
        keyboard_.handleInput(press, search_, keyboardOpen_);
    }
    pulldown_ = false;
    focus_ = t;
    press.cbutton.button = BUTTON_A;   // then act on it like the A button
    handleInput(press);
    return true;
}

void FilterForm::showForScreenshot(const std::string& what) {
    show(true);
    if (what == "typing") { search_ = "zel"; keyboardOpen_ = true; }
    if (what == "list" && !fields_.empty()) { focus_ = 1; pulldown_ = true; pullIndex_ = choices_[0]; }
}

void FilterForm::render(SDL_Renderer* r) {
    if (!visible_) return;
    const ui::LayoutInfo& L = ui::Layout();
    const std::string title = fields_.empty() ? "Search" : "Search & filter";
    const int rowH = ui::SheetRowHeight(), gap = ui::SheetRowGap();

    if (pulldown_) {
        // The field's options fill the sheet; a tap outside goes back to the fields.
        const FilterField& f = fields_[focus_ - 1];
        const SDL_Rect area = ui::Sheet(r, f.label, "", ui::SheetOptionsHeight((int)f.options.size()), kTapBase + kClosePull,
                                        kTapBase + kPanelTap);
        ui::SheetOptions(r, area, f.options, pullIndex_, choices_[focus_ - 1], kTapBase + kOptionTap);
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
        const SDL_Rect area = ui::Sheet(r, title, "", rowH + ui::space::s4 + kbH, -1, kTapBase + kPanelTap);
        ui::SheetField(r, SDL_Rect{area.x, area.y, area.w, rowH}, "Search", shown, true, kTapBase + 0, ui::FieldEnd::Caret, empty);
        keyboard_.render(r, portrait ? (SCREEN_W - kbW) / 2 : area.x, area.y + rowH + ui::space::s4, kbW);
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Type"}, {"X", "Delete"}, {"B", "Done"}});
        return;
    }

    const int contentH = ui::SheetRowsHeight(rowCount()) + ui::space::s5 + ui::Kit().buttonH;
    const SDL_Rect area = ui::Sheet(r, title, "", contentH, kTapBase + kOutsideTap, kTapBase + kPanelTap);
    // Rows that don't fit (a short screen, many fields) scroll with the focus.
    const int fit = std::max(1, (area.h - ui::space::s5 - ui::Kit().buttonH + gap) / (rowH + gap));
    const int first = std::max(0, std::min(focus_ - fit + 1, rowCount() - fit));
    segmented_.assign(fields_.size(), false);
    for (size_t i = 0; i < fields_.size(); ++i) segmented_[i] = ui::SheetSegmentedFits(fields_[i].label, fields_[i].options, area.w);
    for (int i = first; i < rowCount() && i < first + fit; ++i) {
        const SDL_Rect row{area.x, area.y + (i - first) * (rowH + gap), area.w, rowH};
        const bool focused = i == focus_;
        if (i == 0) {
            ui::SheetField(r, row, "Search", shown, focused, kTapBase + 0, ui::FieldEnd::None, empty);
        } else if (segmented(i)) {
            const FilterField& f = fields_[i - 1];
            ui::SheetSegmented(r, row, f.label, f.options, choices_[i - 1], focused, kTapBase + kSegmentTap + (i - 1) * 16);
        } else {
            const FilterField& f = fields_[i - 1];
            ui::SheetField(r, row, f.label, f.options[choices_[i - 1]], focused, kTapBase + i);
        }
    }
    const std::string apply = fields_.empty() ? "Search" : "Apply filters";
    const int aw = std::max(ui::Kit().buttonH * 2, ui::ButtonWidth(ui::ButtonKind::Primary, Icon::Search, apply));
    ui::Button(r, area.x + area.w - aw, area.y + area.h - ui::Kit().buttonH, ui::ButtonKind::Primary, Icon::Search, apply,
               focus_ == applyIndex(), kTapBase + applyIndex(), -1, aw);
    if (segmented(focus_)) ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Next"}, {"B", "Close"}});
    else ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Edit"}, {"B", "Close"}});
}
