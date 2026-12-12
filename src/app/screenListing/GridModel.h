#pragma once
// The game grid's pure logic (no SDL, no I/O; tested in tests/UiTests.cpp): the controls row
// above the grid (search, card size, cover shape), the page pill and L/R page jumps, and the
// size of a game card for a cover shape.
#include <cstddef>
#include <string>
#include <vector>
#include "../../art/CoverShape.h"
#include "../../ui/LayoutMath.h"

namespace GridModel {

// --- The controls row ---------------------------------------------------------------------
// One row of slots, left to right: the search field (or the Search & filter button) when the
// list has one, then the card sizes S M L, then the cover shapes Portrait Square Wide.
enum class Part { Search, Size, Shape };
struct Slot { Part part; int option; };   // option: 0..2 within Size / Shape, 0 for Search

constexpr int kOptions = 3;   // sizes, and shapes
int SlotCount(bool hasSearch);
Slot SlotAt(int cursor, bool hasSearch);           // cursor clamped to the row
int CursorOf(Part part, int option, bool hasSearch);
// Up from the grid lands on the search slot when there is one, else on the chosen size.
int EntryCursor(bool hasSearch, Art::CardSize size);
// Left / Right (delta -1 / +1), stopping at the row's ends.
int StepCursor(int cursor, int delta, bool hasSearch);

// Option order on screen: S M L, and Portrait Square Wide.
int SizeOption(Art::CardSize size);
Art::CardSize SizeAt(int option);
int ShapeOption(Art::CoverShape shape);
Art::CoverShape ShapeAt(int option);
const std::vector<std::string>& SizeLabels();                  // "S", "M", "L"
const std::vector<std::string>& ShapeLabels(bool narrow);      // "Portrait"... or "Tall"... when narrow

// --- Pages --------------------------------------------------------------------------------
// The header's pill. A list paged by its site: "Page 3 of 38" for the focused item, its page
// counted from the list's first page (firstPage) in pages of perPage items, never past
// totalPages. Otherwise "12 results" (search results) or "2,431 games"; "" when empty.
std::string PagePill(int focused, int perPage, int firstPage, int totalPages, size_t count, bool searchResults);

// L / R: the first item of the previous / next page (delta -1 / +1) among the count items
// loaded. -1: the previous page is not loaded; count: the next page is not loaded yet.
int PageJump(int focused, int perPage, int count, int delta);

// --- Cards --------------------------------------------------------------------------------
// ui::GridFor's columns and card width, with the card as tall as a cover of this shape
// (Wide ~3:2, Square, Portrait 2:3, as wide as the card) plus textH for its title strip.
ui::GridMetrics CardMetrics(const ui::GridMetrics& grid, Art::CoverShape shape, int textH);

}  // namespace GridModel
