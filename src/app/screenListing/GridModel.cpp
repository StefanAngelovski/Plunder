#include <cctype>
#include "GridModel.h"
#include <algorithm>
#include "../sitesScreen/SitesModel.h"

namespace GridModel {

// ---- The controls row ----------------------------------------------------------------------

int SlotCount(bool hasSearch) { return (hasSearch ? 1 : 0) + 2 * kOptions; }

Slot SlotAt(int cursor, bool hasSearch) {
    int i = std::max(0, std::min(cursor, SlotCount(hasSearch) - 1));
    if (hasSearch) {
        if (i == 0) return {Part::Search, 0};
        --i;
    }
    return i < kOptions ? Slot{Part::Size, i} : Slot{Part::Shape, i - kOptions};
}

int CursorOf(Part part, int option, bool hasSearch) {
    const int base = hasSearch ? 1 : 0;
    option = std::max(0, std::min(option, kOptions - 1));
    switch (part) {
        case Part::Search: return 0;
        case Part::Size: return base + option;
        case Part::Shape: return base + kOptions + option;
    }
    return 0;
}

int EntryCursor(bool hasSearch, Art::CardSize size) {
    return hasSearch ? 0 : CursorOf(Part::Size, SizeOption(size), false);
}

int StepCursor(int cursor, int delta, bool hasSearch) {
    return std::max(0, std::min(cursor + delta, SlotCount(hasSearch) - 1));
}

int SizeOption(Art::CardSize size) {
    return size == Art::CardSize::Small ? 0 : size == Art::CardSize::Medium ? 1 : 2;
}
Art::CardSize SizeAt(int option) {
    return option <= 0 ? Art::CardSize::Small : option == 1 ? Art::CardSize::Medium : Art::CardSize::Big;
}
int ShapeOption(Art::CoverShape shape) {
    return shape == Art::CoverShape::Portrait ? 0 : shape == Art::CoverShape::Square ? 1 : 2;
}
Art::CoverShape ShapeAt(int option) {
    return option <= 0 ? Art::CoverShape::Portrait : option == 1 ? Art::CoverShape::Square : Art::CoverShape::Wide;
}

const std::vector<std::string>& SizeLabels() {
    static const std::vector<std::string> labels{"S", "M", "L"};
    return labels;
}
const std::vector<std::string>& ShapeLabels(bool narrow) {
    static const std::vector<std::string> full{"Portrait", "Square", "Wide"}, shortLabels{"Tall", "Square", "Wide"};
    return narrow ? shortLabels : full;
}

// ---- Pages ---------------------------------------------------------------------------------

std::string PagePill(int focused, int perPage, int firstPage, int totalPages, size_t count, bool searchResults, bool shortText) {
    if (totalPages > 1) {
        const int page = perPage > 0 ? ui::PageOf(focused, perPage, firstPage) : firstPage;
        const std::string at = std::to_string(std::min(page, totalPages)), of = std::to_string(totalPages);
        return shortText ? at + " / " + of : "Page " + at + " of " + of;
    }
    if (searchResults) return SitesModel::FormatCount(count) + (count == 1 ? " result" : " results");
    return count ? SitesModel::GamesText(count) : "";
}

int PageJump(int focused, int perPage, int count, int delta) {
    if (perPage <= 0 || count <= 0) return focused;
    const int page = std::max(0, focused) / perPage + (delta > 0 ? 1 : -1);
    if (page < 0) return -1;
    return std::min(page * perPage, count);
}

// ---- Cards ---------------------------------------------------------------------------------

ui::GridMetrics CardMetrics(const ui::GridMetrics& grid, Art::CoverShape shape, int textH) {
    ui::GridMetrics m = grid;
    const int w = grid.cardW;
    m.artH = shape == Art::CoverShape::Wide ? w * 11 / 16 : shape == Art::CoverShape::Square ? w : w * 3 / 2;
    m.cardH = m.artH + std::max(0, textH);
    return m;
}

// --- Filter chips -------------------------------------------------------------------------
bool FilterIsPlaceholder(const std::string& option) {
    std::string low;
    for (char c : option) low += (char)std::tolower((unsigned char)c);
    const size_t a = low.find_first_not_of(" -"), b = low.find_last_not_of(' ');
    if (a == std::string::npos) return true;   // "", "-", "--"
    low = low.substr(a, b - a + 1);
    auto word = [&](const char* w) {   // the whole word, alone or followed by more ("Any region")
        const size_t n = std::char_traits<char>::length(w);
        return low.compare(0, n, w) == 0 && (low.size() == n || low[n] == ' ');
    };
    return word("select") || word("any") || word("all") || word("none") || word("choose");
}

std::string FilterChipLabel(const FilterField& field, int choice) {
    if (field.options.empty()) return field.label;
    const int c = std::max(0, std::min(choice, (int)field.options.size() - 1));
    if (c == 0 && FilterIsPlaceholder(field.options[0])) return field.label;
    return field.label + ": " + field.options[c];
}

bool FiltersChosen(const std::vector<int>& choices) {
    for (int c : choices) if (c != 0) return true;
    return false;
}

}  // namespace GridModel
