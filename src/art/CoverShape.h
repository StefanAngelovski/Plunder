#pragma once
#include <string>

// The shape of game cards (Settings -> Cover Shape). Covers are cropped to fill
// whichever shape is chosen, so one art download serves all of them.
namespace Art {

enum class CoverShape { Wide = 0, Square = 1, Portrait = 2 };

CoverShape LoadCoverShape(const std::string& path);   // missing or unknown -> Wide
bool SaveCoverShape(const std::string& path, CoverShape shape);
const char* CoverShapeName(CoverShape shape);         // "Wide", "Square", "Portrait"
// The settings file's words ("wide", "square", "portrait", any case); false if not one of them.
bool ParseCoverShape(const std::string& word, CoverShape& shape);
CoverShape NextCoverShape(CoverShape shape);          // Wide -> Square -> Portrait -> Wide

// How big game cards are (Settings -> Card Size). On a 16:9 screen: Big = 4
// cards per row, Medium = 5, Small = 6, whatever the shape.
enum class CardSize { Small = 0, Medium = 1, Big = 2 };

// Missing file: the size today's layout had for that shape (Wide 4 columns =
// Big, Square 5 = Medium, Portrait 6 = Small), so nothing changes until chosen.
CardSize DefaultCardSize(CoverShape shape);
CardSize LoadCardSize(const std::string& path, CoverShape shape);
bool SaveCardSize(const std::string& path, CardSize size);
const char* CardSizeName(CardSize size);              // "Small", "Medium", "Big"
// "small", "medium", "big" (any case); false if not one of them.
bool ParseCardSize(const std::string& word, CardSize& size);
CardSize NextCardSize(CardSize size);                 // Big -> Medium -> Small -> Big

struct GridLayout { int columns, cardW, cardH, artH; };
// Card grid for a content area `contentWidth` wide. Each card is the cover
// (artH tall, cardW - 16 wide) plus a 58 px title strip and padding.
GridLayout LayoutFor(CoverShape shape, CardSize size, int contentWidth, int gapX);
// The same card proportions for a chosen number of columns.
GridLayout LayoutForColumns(CoverShape shape, int columns, int contentWidth, int gapX);

// The largest cover box of this shape inside maxW x maxH (game page):
// Wide 3:2, Square 1:1, Portrait 2:3 (width:height).
void FitCover(CoverShape shape, int maxW, int maxH, int& w, int& h);

// The app's setting (ArtPacksApp.cpp): loaded at startup, saved when changed. The
// environment's PLUNDER_COVER_SHAPE / PLUNDER_CARD_SIZE (the file's words) override the files
// for a run (the screenshot harness); a setting given that way is never saved.
CoverShape CurrentCoverShape();
void SetCurrentCoverShape(CoverShape shape);
CardSize CurrentCardSize();
void SetCurrentCardSize(CardSize size);

}  // namespace Art
