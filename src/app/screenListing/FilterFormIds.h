#pragma once
// FilterForm's touch ids (offsets from FilterForm::kTapBase), in ranges that never meet: the
// rows (the search field, the fields, the Apply button), the sheet's own parts, an open list's
// options, and the options of fields shown side by side. ListScreen checks that the whole range
// stays below GlobalSearchController's ids.

namespace FilterFormIds {

enum class Kind { None, Row, ClosePull, Panel, Outside, Option, Segment };
struct Tap { Kind kind; int a, b; };   // Row: a = row; Option: a = option; Segment: a = field, b = option

constexpr int kMaxRows = 1000, kMaxOptions = 100000, kMaxFields = 1000, kMaxSegments = 16;
constexpr int kClosePull = kMaxRows, kPanel = kMaxRows + 1, kOutside = kMaxRows + 2;
constexpr int kOptionBase = 10000, kSegmentBase = kOptionBase + kMaxOptions + 10000;
constexpr int kEnd = kSegmentBase + kMaxFields * kMaxSegments;

constexpr int Row(int row) { return row; }
constexpr int Option(int option) { return kOptionBase + option; }
constexpr int Segment(int field, int option) { return kSegmentBase + field * kMaxSegments + option; }

constexpr Tap Decode(int t) {
    if (t < 0) return Tap{Kind::None, 0, 0};
    if (t < kMaxRows) return Tap{Kind::Row, t, 0};
    if (t == kClosePull) return Tap{Kind::ClosePull, 0, 0};
    if (t == kPanel) return Tap{Kind::Panel, 0, 0};
    if (t == kOutside) return Tap{Kind::Outside, 0, 0};
    if (t >= kOptionBase && t < kOptionBase + kMaxOptions) return Tap{Kind::Option, t - kOptionBase, 0};
    if (t >= kSegmentBase && t < kEnd) return Tap{Kind::Segment, (t - kSegmentBase) / kMaxSegments, (t - kSegmentBase) % kMaxSegments};
    return Tap{Kind::None, 0, 0};
}
static_assert(kOutside < kOptionBase && kOptionBase + kMaxOptions <= kSegmentBase, "FilterForm tap id ranges overlap");

}  // namespace FilterFormIds
