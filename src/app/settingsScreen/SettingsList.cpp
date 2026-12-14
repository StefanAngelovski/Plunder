// The grouped settings list (see SettingsList.h), on the UI kit.
#include "SettingsList.h"

#include <algorithm>

#include "../ControllerButtons.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/LayoutMath.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

namespace {
// Touch ids: row r is kTapFirst + r * kPerRow + part (0 the row, 1 its button, 2 its toggle,
// kPartOption + i its option / swatch i, kPartCut the visible sliver of a row cut by the band's
// edge); the sidebar's group g is kTapGroup + g.
constexpr int kPerRow = 20, kPartButton = 1, kPartToggle = 2, kPartOption = 3, kPartCut = kPerRow - 1;
constexpr int kTapGroup = 9000;

const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
SDL_Color soft() { return WithAlpha(T().textPrimary, 173); }

// An Open row's value before its chevron takes at most this much of the row.
int valueMax(int rowW) { return rowW / 4; }
int swatchSize() { return ui::Kit().segmentedH * 28 / 40; }
int swatchGap() { return ui::space::s3; }
int chevronSize() { return ui::Kit().segmentedH * 24 / 40; }
TTF_Font* titleFont() { return ui::Font(ui::Style::Body, Weight::Bold); }
// A Slider: its track, then its value ("110%") at the right.
int sliderTrackW() { return ui::Kit().segmentedH * 7; }
int sliderValueW(const SettingsList::Item& it) {
    int w = 0;
    for (const auto& o : it.options) w = std::max(w, TextWidth(ui::Font(ui::Style::Label), o));
    return w;
}
}  // namespace

// ===================== Rows and focus ===================== //
void SettingsList::setGroups(std::vector<Group> groups) {
    // What the layout depends on (besides width and size class): re-measured only when it changes.
    std::string sig;
    for (const auto& g : groups) {
        sig += g.name + '\x1e';
        for (const auto& it : g.items) {
            sig += it.title + '\x1f' + it.sub + '\x1f' + std::to_string((int)it.kind) + '\x1f' + it.value + '\x1f' + it.button +
                   '\x1f' + std::to_string(it.swatches.size()) + '\x1f';
            for (const auto& o : it.options) sig += o + '\x1f';
            sig += '\x1e';
        }
    }
    if (sig != layoutSig_) { layoutSig_ = sig; layoutDirty_ = true; }
    groups_ = std::move(groups);
    flat_.clear();
    for (size_t g = 0; g < groups_.size(); ++g)
        for (size_t i = 0; i < groups_[g].items.size(); ++i) flat_.emplace_back((int)g, (int)i);
    if (focusIndex() < 0 && !flat_.empty()) focusKey_ = groups_[flat_[0].first].items[flat_[0].second].key;
}

SettingsList::Item* SettingsList::itemAt(int i) {
    if (i < 0 || i >= (int)flat_.size()) return nullptr;
    return &groups_[flat_[i].first].items[flat_[i].second];
}

int SettingsList::focusIndex() const {
    for (size_t i = 0; i < flat_.size(); ++i)
        if (groups_[flat_[i].first].items[flat_[i].second].key == focusKey_) return (int)i;
    return -1;
}

const SettingsList::Item* SettingsList::focusedItem() const {
    const int i = focusIndex();
    return i < 0 ? nullptr : &groups_[flat_[i].first].items[flat_[i].second];
}

void SettingsList::setFocusedKey(int key) {
    focusKey_ = key;
    reveal_ = true;
}

void SettingsList::moveFocus(int delta) {
    const int i = focusIndex();
    if (i < 0) return;
    const int to = std::max(0, std::min((int)flat_.size() - 1, i + delta));
    setFocusedKey(itemAt(to)->key);
}

// ===================== Input ===================== //
bool SettingsList::handle(const SDL_Event& e, Change& out, bool& changed) {
    changed = false;
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return false;
    const int idx = focusIndex();
    Item* it = itemAt(idx);
    const auto b = e.cbutton.button;
    if (b == BUTTON_DPAD_DOWN) { moveFocus(1); return true; }
    if (b == BUTTON_DPAD_UP) { moveFocus(-1); return true; }
    if (!it) return false;
    out = Change{it->key, it->kind, 0, false};
    const bool steps = it->kind == Kind::Choice || it->kind == Kind::Slider;
    const int count = steps ? (int)it->options.size() : (int)it->swatches.size();
    const bool left = b == BUTTON_DPAD_LEFT || b == BUTTON_LEFTSHOULDER;
    const bool right = b == BUTTON_DPAD_RIGHT || b == BUTTON_RIGHTSHOULDER;
    if (left || right) {
        if (steps || it->kind == Kind::Swatches) {
            const int to = std::max(0, std::min(count - 1, it->selected + (right ? 1 : -1)));
            if (to == it->selected) return true;
            out.value = to;
            changed = true;
        } else if (it->kind == Kind::Toggle) {
            if (it->on == right) return true;
            out.value = right ? 1 : 0;
            changed = true;
        }
        return steps || it->kind == Kind::Swatches || it->kind == Kind::Toggle;
    }
    if (b == BUTTON_A) {
        switch (it->kind) {
            case Kind::Choice:
            case Kind::Swatches: out.value = count > 0 ? (it->selected + 1) % count : 0; break;
            case Kind::Toggle: out.value = it->on ? 0 : 1; break;
            case Kind::Slider: return true;   // Left / Right move it
            case Kind::Button: if (it->button.empty()) return true; out.activate = true; break;
            case Kind::Open: out.activate = true; break;
        }
        changed = true;
        return true;
    }
    return false;
}

bool SettingsList::tap(int id, Change& out, bool& changed) {
    changed = false;
    if (id >= kTapGroup && id < kTapGroup + (int)groups_.size()) {
        const auto& g = groups_[id - kTapGroup];
        if (!g.items.empty()) setFocusedKey(g.items.front().key);
        return true;
    }
    if (id < kTapFirst || id >= kTapGroup) return false;
    const int row = (id - kTapFirst) / kPerRow, part = (id - kTapFirst) % kPerRow;
    Item* it = itemAt(row);
    if (!it) return true;
    setFocusedKey(it->key);   // a row cut by the band's edge scrolls fully into view
    if (part == kPartCut) return true;   // ...and that is all a tap on its sliver does
    out = Change{it->key, it->kind, 0, false};
    switch (it->kind) {
        case Kind::Choice:
        case Kind::Slider:
        case Kind::Swatches: {
            const int count = it->kind == Kind::Swatches ? (int)it->swatches.size() : (int)it->options.size();
            if (part < kPartOption || part - kPartOption >= count) return true;   // the row itself: focus only
            out.value = part - kPartOption;
            changed = out.value != it->selected;
            return true;
        }
        case Kind::Toggle:
            out.value = it->on ? 0 : 1;   // the switch or the row: flips
            changed = true;
            return true;
        case Kind::Button:
            if (it->button.empty()) return true;
            out.activate = true;
            changed = true;
            return true;
        case Kind::Open:
            out.activate = true;
            changed = true;
            return true;
    }
    return true;
}

bool SettingsList::scrollBy(int dyPixels) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, scroll_ - dyPixels));
    return true;
}

bool SettingsList::scrollToFraction(float fraction) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, fraction * maxScroll_));
    return true;
}

// ===================== Layout ===================== //
int SettingsList::controlWidth(const Item& it, int rowW) const {
    switch (it.kind) {
        case Kind::Choice: return ui::SegmentedWidth(it.options);
        case Kind::Toggle: return ui::ToggleWidth();
        case Kind::Swatches: return (int)it.swatches.size() * (swatchSize() + swatchGap()) - swatchGap() + 2 * ui::space::s1;
        case Kind::Open: {
            const int v = it.value.empty() ? 0 : std::min(TextWidth(ui::Font(ui::Style::Label), it.value), valueMax(rowW)) + ui::space::s2;
            return v + chevronSize();
        }
        case Kind::Button: return 0;   // ListRow's own button
        case Kind::Slider: return sliderTrackW() + ui::space::s3 + sliderValueW(it);
    }
    return 0;
}

// A row is "tall" when its control beside the text would leave the text less than 2/5 of the
// row, or cut its second line (Portrait, long choices on narrow screens): the control then sits
// on a line of its own.
void SettingsList::layout(int width) {
    const ui::KitMetrics& kit = ui::Kit();
    TTF_Font* hf = ui::Font(ui::Style::Body, Weight::Bold);
    const int headH = TextHeight(hf) + ui::space::s2, rowGap = ui::space::s3, groupGap = ui::space::s5;
    placed_.clear();
    headTops_.assign(groups_.size(), 0);
    int y = ui::space::s2;
    for (size_t g = 0; g < groups_.size(); ++g) {
        if (g > 0) y += groupGap - rowGap;
        headTops_[g] = y;
        y += headH;
        for (size_t i = 0; i < groups_[g].items.size(); ++i) {
            const Item& it = groups_[g].items[i];
            const int cw = controlWidth(it, width);
            const SDL_Rect probe{0, 0, width, kit.rowH};
            const std::vector<std::string> buttons = it.kind == Kind::Button && !it.button.empty()
                                                         ? std::vector<std::string>{it.button} : std::vector<std::string>{};
            const int textW = ui::ListRowTextArea(probe, false, buttons, cw ? cw + ui::space::s3 : 0).w;
            // Tall too when the second line would be cut beside the control (Portrait).
            const bool cramped = textW * 5 < width * 2 || TextWidth(ui::Font(ui::Style::Caption), it.sub) > textW;
            const bool tall = cw > 0 && it.kind != Kind::Open && cramped;
            const int h = tall ? kit.rowH + std::max(kit.segmentedH, swatchSize() + 2 * ui::space::s1) : kit.rowH;
            placed_.push_back({(int)g, (int)i, y, h, tall});
            y += h + rowGap;
        }
    }
    contentH_ = y - rowGap + ui::space::s2;
}

// ===================== Drawing ===================== //
void SettingsList::render(SDL_Renderer* r, SDL_Rect band, bool interactive) {
    const ui::LayoutInfo& L = ui::Layout();
    // The layout changed under us (interface size, rotation): keep the focused row in view.
    if ((int)L.cls != lastCls_ || band.w != lastBand_.w || band.h != lastBand_.h) reveal_ = true;
    lastCls_ = (int)L.cls;
    lastBand_ = band;

    const int M = L.marginX;
    const int side = ui::SidebarWidth(L.cls, band.w - 2 * M);
    const int sideGap = side ? ui::space::s5 + ui::space::s1 : 0;
    const SDL_Rect list{M + side + sideGap, band.y, band.w - 2 * M - side - sideGap, band.h};
    if (layoutDirty_ || list.w != laidW_ || (int)L.cls != laidCls_) {
        layout(list.w);
        layoutDirty_ = false;
        laidW_ = list.w;
        laidCls_ = (int)L.cls;
    }
    if (side) drawSidebar(r, SDL_Rect{M, band.y, side, band.h}, interactive);

    const int focusIdx = focusIndex();
    maxScroll_ = (float)std::max(0, contentH_ - band.h);
    if (reveal_ && focusIdx >= 0) {
        // The first row of a group brings its heading along.
        const Placed& p = placed_[focusIdx];
        const bool first = p.item == 0;
        const int from = first ? headTops_[p.group] : p.top;
        scroll_ = ui::RevealScroll((float)from, (float)(p.top + p.height - from), (float)band.h, (float)ui::space::s2, scroll_,
                                   maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;

    TTF_Font* hf = ui::Font(ui::Style::Body, Weight::Bold);
    ui::ClipTo(r, band, band);
    for (size_t g = 0; g < groups_.size(); ++g) {
        const int hy = band.y + headTops_[g] - off;
        if (hy + TextHeight(hf) < band.y || hy > band.y + band.h) continue;
        DrawText(r, hf, Ellipsize(hf, groups_[g].name, list.w), list.x, hy, soft());
    }
    for (size_t i = 0; i < placed_.size(); ++i) {
        const Placed& p = placed_[i];
        const SDL_Rect row{list.x, band.y + p.top - off, list.w, p.height};
        if (row.y + row.h < band.y || row.y > band.y + band.h) continue;
        const bool whole = row.y >= band.y && row.y + row.h <= band.y + band.h;
        const int tapBase = kTapFirst + (int)i * kPerRow;
        drawItem(r, groups_[p.group].items[p.item], row, p.tall, interactive && (int)i == focusIdx, tapBase, interactive && whole);
        if (interactive && !whole) ui::TouchIn(row, band, tapBase + kPartCut);   // a cut row's sliver: reveals it only
    }
    SDL_RenderSetClipRect(r, nullptr);

    if (maxScroll_ > 0) {
        const SDL_Rect track{SCREEN_W - M / 2 - 4, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH_, scroll_ / maxScroll_);
        if (interactive) Touch::AddScrollbar(track);
    }
}

void SettingsList::drawItem(SDL_Renderer* r, const Item& it, SDL_Rect row, bool tall, bool focused, int tapBase,
                            bool tappable) {
    const ui::KitMetrics& kit = ui::Kit();
    const int cw = controlWidth(it, row.w);
    const int gap = ui::space::s3;
    const std::vector<std::string> buttons = it.kind == Kind::Button && !it.button.empty()
                                                 ? std::vector<std::string>{it.button} : std::vector<std::string>{};
    const int base = tappable ? tapBase : -1;
    int cx, cy;   // where the control goes
    if (!tall) {
        ui::ListRow(r, row, nullptr, it.title, it.sub, buttons, -1, focused, base, "", cw ? cw + gap : 0, it.subColor);
        const SDL_Rect text = ui::ListRowTextArea(row, false, buttons, cw ? cw + gap : 0);
        cx = text.x + text.w + 6 + gap;
        cy = row.y + row.h / 2;
    } else {
        // The text in the top part, as ListRow lays it out; the control on its own line below.
        ui::ListRow(r, row, nullptr, "", "", buttons, -1, focused, base);
        const SDL_Rect top{row.x, row.y, row.w, kit.rowH};
        const SDL_Rect text = ui::ListRowTextArea(top, false, buttons);
        TTF_Font* tf = titleFont();
        TTF_Font* sf = ui::Font(ui::Style::Caption);
        const int th = TextHeight(tf), sh = it.sub.empty() ? 0 : TextHeight(sf) + 2;
        const int ty = top.y + (kit.rowH - ui::ListRowPad(kit.rowH) - th - sh) / 2 + ui::ListRowPad(kit.rowH) / 2;
        DrawText(r, tf, Ellipsize(tf, it.title, text.w), text.x, ty, T().textPrimary);
        if (!it.sub.empty())
            DrawText(r, sf, Ellipsize(sf, it.sub, text.w), text.x, ty + th + 2, it.subColor.a ? it.subColor : lo());
        cx = text.x;
        cy = row.y + kit.rowH - ui::ListRowPad(kit.rowH) + std::max(kit.segmentedH, swatchSize() + 2 * ui::space::s1) / 2;
    }
    switch (it.kind) {
        case Kind::Choice:
            ui::Segmented(r, cx, cy - kit.segmentedH / 2, it.options, it.selected, focused, it.selected,
                          tappable ? tapBase + kPartOption : -1);
            break;
        case Kind::Toggle:
            ui::Toggle(r, cx, cy - ui::ToggleHeight() / 2, it.on, focused, tappable ? tapBase + kPartToggle : -1);
            break;
        case Kind::Swatches: {
            const int d = swatchSize();
            int x = cx + ui::space::s1;
            for (size_t i = 0; i < it.swatches.size(); ++i) {
                const SDL_Rect s{x, cy - d / 2, d, d};
                const bool on = (int)i == it.selected;
                if (on) {
                    // The chosen one: a white ring with a gap, like the mockup's outline.
                    StrokeRoundedRect(r, SDL_Rect{s.x - 5, s.y - 5, d + 10, d + 10}, d / 2 + 5, 2, T().textPrimary);
                }
                FillCircle(r, s.x + d / 2, s.y + d / 2, d / 2, it.swatches[i]);
                if (tappable) Touch::AddItem(SDL_Rect{s.x - swatchGap() / 2, row.y, d + swatchGap(), row.h}, tapBase + kPartOption + (int)i);
                x += d + swatchGap();
            }
            break;
        }
        case Kind::Open: {
            const int chev = chevronSize();
            const int right = row.x + row.w - ui::ListRowTextInset(row.h);
            DrawIcon(r, Icon::ChevronRight, right - chev / 2, row.y + row.h / 2, chev, lo());
            if (!it.value.empty()) {
                TTF_Font* vf = ui::Font(ui::Style::Label);
                const std::string v = Ellipsize(vf, it.value, valueMax(row.w));
                DrawText(r, vf, v, right - chev - ui::space::s2 - TextWidth(vf, v), row.y + (row.h - TextHeight(vf)) / 2, soft());
            }
            break;
        }
        case Kind::Button: break;
        case Kind::Slider: {
            // A track with the part up to the knob in the accent colour, the knob, the value after it.
            const int n = std::max(1, (int)it.options.size());
            const int tw = sliderTrackW(), th = 6, knob = ui::Kit().segmentedH / 2;
            const int sel = std::max(0, std::min(n - 1, it.selected));
            const int kx = cx + knob / 2 + (n > 1 ? (tw - knob) * sel / (n - 1) : 0);
            const SDL_Color acc = T().accentPrimary;
            FillRoundedRect(r, SDL_Rect{cx, cy - th / 2, tw, th}, th / 2, WithAlpha(T().textPrimary, 40));
            FillRoundedRect(r, SDL_Rect{cx, cy - th / 2, std::max(th, kx - cx), th}, th / 2, acc);
            if (focused) FillCircle(r, kx, cy, knob / 2 + 5, WithAlpha(acc, 70));
            FillCircle(r, kx, cy, knob / 2, T().textPrimary);
            TTF_Font* vf = ui::Font(ui::Style::Label);
            const std::string v = sel < (int)it.options.size() ? it.options[sel] : std::string();
            DrawText(r, vf, v, cx + tw + ui::space::s3, cy - TextHeight(vf) / 2, T().textPrimary);
            if (tappable)   // each step owns its slice of the track
                for (int i = 0; i < n; ++i) {
                    const int x0 = cx + tw * i / n, x1 = cx + tw * (i + 1) / n;
                    Touch::AddItem(SDL_Rect{x0, row.y, x1 - x0, row.h}, tapBase + kPartOption + i);
                }
            break;
        }
    }
}

void SettingsList::drawSidebar(SDL_Renderer* r, SDL_Rect area, bool interactive) {
    const int focusIdx = focusIndex();
    const int current = focusIdx >= 0 ? flat_[focusIdx].first : 0;
    TTF_Font* f = ui::Font(ui::Style::Body, Weight::SemiBold);
    const int h = ui::Kit().rowH * 50 / 76, gap = ui::space::s1 + 2;
    const int rad = ui::radius::md;
    int y = area.y + ui::space::s2;
    for (size_t g = 0; g < groups_.size(); ++g) {
        const SDL_Rect item{area.x, y, area.w, h};
        const bool on = (int)g == current;
        if (on) {
            FillRoundedRect(r, item, rad, WithAlpha(T().textPrimary, 26));
            FillRoundedRect(r, SDL_Rect{item.x, item.y + rad / 2, 3, item.h - rad}, 1, T().accentPrimary);
        }
        const int pad = ui::space::s4;
        DrawText(r, f, Ellipsize(f, groups_[g].name, item.w - 2 * pad), item.x + pad, item.y + (h - TextHeight(f)) / 2,
                 on ? T().textPrimary : lo());
        if (interactive) Touch::AddItem(item, kTapGroup + (int)g);
        y += h + gap;
    }
}
