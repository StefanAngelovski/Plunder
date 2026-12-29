#pragma once
// Global search's pure logic (no SDL, no I/O; tested in tests/UiTests.cpp): the results grouped
// by console for the chip row ("All consoles", "GBA · 6", ...), what a result row and the search
// field say, keeping the focus on the same game when the results change, and the chip row's
// sideways scroll.
#include <cstddef>
#include <string>
#include <vector>
#include "../../model/ListItem.h"

namespace SearchGroups {

// Results without a console are grouped under this name, after every other console.
extern const char* const kOther;
// The console a result is grouped under: its unified name, else the site's label, else kOther.
std::string ConsoleOf(const ListItem& item);

struct ConsoleGroup {
    std::string name;
    int count = 0;
    bool operator==(const ConsoleGroup& o) const { return name == o.name && count == o.count; }
};
// The consoles in the results with how many results each: most results first, then by name
// (A-Z); kOther (results without a console) last.
std::vector<ConsoleGroup> GroupByConsole(const std::vector<ListItem>& items);

// The chip row: "All consoles" (console "") first, then a chip per group, "GBA · 6".
// `selected` (a console name, "" = all) keeps its chip even when the results have none of it
// any more (count 0, at the end): a chosen console stays chosen while the results change.
struct Chip {
    std::string console;   // "" = All consoles
    std::string label;
};
std::vector<Chip> Chips(const std::vector<ConsoleGroup>& groups, const std::string& selected);
// The Filters pickers' search field: the indexes of `options` to show for `text`. The first option
// ("All consoles", "All sites") always; then each containing every typed word (any case), in the
// option or in its other names (also[i], when given: "Game Boy" for "GB").
std::vector<int> FilterOptions(const std::vector<std::string>& options, const std::string& text,
                               const std::vector<std::string>& also = {});
// The selected chip's index in `chips` (0, All consoles, when it isn't there).
int ChipIndex(const std::vector<Chip>& chips, const std::string& selected);
// The results of one console ("" = all of them), in their order.
std::vector<ListItem> OfConsole(const std::vector<ListItem>& items, const std::string& console);

// The focus after the results changed from `before` to `after`: the same game (site and page)
// where it is now, else the first result.
int RefocusIndex(const std::vector<ListItem>& before, int focused, const std::vector<ListItem>& after);

// A result row: the sites that have the game ("On 4 sites"), or the one site ("Hexrom").
std::string SitesText(const ListItem& item);
// The row's second line: the console; `withDetails` (no room for the trailing size and sites,
// Portrait) adds them: "GBA · On 4 sites · 8 MB".
std::string RowSub(const ListItem& item, bool withDetails);
// The search field's note: "18 games · 6 sites", "1 game · 1 site"; "" without results.
std::string CountText(size_t games, size_t sites);
// While the sites are searched live: "Searching 3 of 7 sites…".
std::string ProgressText(int done, int total);
// Sites that failed to answer a live search: "Romspedia didn't answer", "Romspedia and Vimm didn't
// answer", "3 sites didn't answer"; "" for none.
std::string FailedText(const std::vector<std::string>& sites);

// The chip row's scroll (units from its left end) that shows chip `index` whole with `peek`
// units of its neighbours, moving as little as possible from `current`. Chips are `widths`
// wide, `gap` apart, in a view `viewW` wide.
float ChipScroll(const std::vector<int>& widths, int gap, int index, int viewW, int peek, float current);
// The chip row's whole width.
int ChipsWidth(const std::vector<int>& widths, int gap);

}  // namespace SearchGroups
