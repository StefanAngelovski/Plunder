#include "CoverShape.h"

#include <algorithm>
#include <fstream>

namespace Art {

CoverShape LoadCoverShape(const std::string& path) {
    std::ifstream in(path);
    std::string word;
    in >> word;
    if (word == "square") return CoverShape::Square;
    if (word == "portrait") return CoverShape::Portrait;
    return CoverShape::Wide;
}

bool SaveCoverShape(const std::string& path, CoverShape shape) {
    std::ofstream out(path);
    out << (shape == CoverShape::Square ? "square" : shape == CoverShape::Portrait ? "portrait" : "wide") << "\n";
    return (bool)out;
}

const char* CoverShapeName(CoverShape shape) {
    return shape == CoverShape::Square ? "Square" : shape == CoverShape::Portrait ? "Portrait" : "Wide";
}

CoverShape NextCoverShape(CoverShape shape) {
    return shape == CoverShape::Wide ? CoverShape::Square : shape == CoverShape::Square ? CoverShape::Portrait : CoverShape::Wide;
}

CardSize DefaultCardSize(CoverShape shape) {
    return shape == CoverShape::Wide ? CardSize::Big : shape == CoverShape::Square ? CardSize::Medium : CardSize::Small;
}

CardSize LoadCardSize(const std::string& path, CoverShape shape) {
    std::ifstream in(path);
    std::string word;
    in >> word;
    if (word == "small") return CardSize::Small;
    if (word == "medium") return CardSize::Medium;
    if (word == "big") return CardSize::Big;
    return DefaultCardSize(shape);
}

bool SaveCardSize(const std::string& path, CardSize size) {
    std::ofstream out(path);
    out << (size == CardSize::Small ? "small" : size == CardSize::Medium ? "medium" : "big") << "\n";
    return (bool)out;
}

const char* CardSizeName(CardSize size) {
    return size == CardSize::Small ? "Small" : size == CardSize::Medium ? "Medium" : "Big";
}

CardSize NextCardSize(CardSize size) {
    return size == CardSize::Big ? CardSize::Medium : size == CardSize::Medium ? CardSize::Small : CardSize::Big;
}

GridLayout LayoutForColumns(CoverShape shape, int columns, int contentWidth, int gapX) {
    const int padding = 16, strip = 58;   // 8 px inset around the cover; title strip under it
    GridLayout g{};
    g.columns = std::max(1, columns);
    g.cardW = (contentWidth - (g.columns - 1) * gapX) / g.columns;
    const int artW = g.cardW - padding;
    if (shape == CoverShape::Wide) g.artH = (artW * 11 + 8) / 16;               // ~3:2 (180 px at 4 columns, as before)
    else if (shape == CoverShape::Square) g.artH = artW;
    else g.artH = (artW * 3 + 1) / 2;                                           // 2:3
    g.cardH = g.artH + padding + strip;
    return g;
}

GridLayout LayoutFor(CoverShape shape, CardSize size, int contentWidth, int gapX) {
    // Narrowest card per size: 4 / 5 / 6 columns at 1184 px (16:9), fewer on narrower screens.
    const int minCard = size == CardSize::Big ? 270 : size == CardSize::Medium ? 215 : 175;
    const int columns = std::max(2, std::min(8, (contentWidth + gapX) / (minCard + gapX)));
    return LayoutForColumns(shape, columns, contentWidth, gapX);
}

void FitCover(CoverShape shape, int maxW, int maxH, int& w, int& h) {
    // height = width * num / den
    const int num = shape == CoverShape::Wide ? 2 : shape == CoverShape::Square ? 1 : 3;
    const int den = shape == CoverShape::Wide ? 3 : shape == CoverShape::Square ? 1 : 2;
    w = maxW;
    h = w * num / den;
    if (h > maxH) { h = maxH; w = h * den / num; }
}

}  // namespace Art
