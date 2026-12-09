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

GridLayout LayoutFor(CoverShape shape, int contentWidth, int gapX) {
    const int padding = 16, strip = 58;   // 8 px inset around the cover; title strip under it
    const int minCard = shape == CoverShape::Wide ? 260 : shape == CoverShape::Square ? 200 : 150;
    const int maxColumns = shape == CoverShape::Wide ? 6 : 8;
    GridLayout g{};
    g.columns = std::max(2, std::min(maxColumns, (contentWidth + gapX) / (minCard + gapX)));
    g.cardW = (contentWidth - (g.columns - 1) * gapX) / g.columns;
    const int artW = g.cardW - padding;
    if (shape == CoverShape::Wide) g.artH = 254 - padding - strip;              // today's cards
    else if (shape == CoverShape::Square) g.artH = artW;
    else g.artH = (artW * 3 + 1) / 2;                                           // 2:3
    g.cardH = g.artH + padding + strip;
    return g;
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
