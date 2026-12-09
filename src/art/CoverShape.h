#pragma once
#include <string>

// The shape of game cards (Settings -> Cover Shape). Covers are cropped to fill
// whichever shape is chosen, so one art download serves all of them.
namespace Art {

enum class CoverShape { Wide = 0, Square = 1, Portrait = 2 };

CoverShape LoadCoverShape(const std::string& path);   // missing or unknown -> Wide
bool SaveCoverShape(const std::string& path, CoverShape shape);
const char* CoverShapeName(CoverShape shape);         // "Wide", "Square", "Portrait"
CoverShape NextCoverShape(CoverShape shape);          // Wide -> Square -> Portrait -> Wide

struct GridLayout { int columns, cardW, cardH, artH; };
// Card grid for a content area `contentWidth` wide. Each card is the cover
// (artH tall, cardW - 16 wide) plus a 74 px title strip and padding.
GridLayout LayoutFor(CoverShape shape, int contentWidth, int gapX);

// The largest cover box of this shape inside maxW x maxH (game page):
// Wide 3:2, Square 1:1, Portrait 2:3 (width:height).
void FitCover(CoverShape shape, int maxW, int maxH, int& w, int& h);

// The app's setting (ArtPacksApp.cpp): loaded at startup, saved when changed.
CoverShape CurrentCoverShape();
void SetCurrentCoverShape(CoverShape shape);

}  // namespace Art
