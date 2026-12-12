#include "ArtPacks.h"
#include "CoverShape.h"

#include <cstdlib>

#include "../platform/Platform.h"

namespace Art {

Store& Packs() {
    static Store store(Platform::AppPath("art"));
    return store;
}

namespace {
// PLUNDER_COVER_SHAPE / PLUNDER_CARD_SIZE: a run's setting (the screenshot harness), never saved.
bool shapeFromEnv(CoverShape& shape) {
    const char* v = std::getenv("PLUNDER_COVER_SHAPE");
    return v && ParseCoverShape(v, shape);
}
bool sizeFromEnv(CardSize& size) {
    const char* v = std::getenv("PLUNDER_CARD_SIZE");
    return v && ParseCardSize(v, size);
}

CoverShape& shapeSetting() {
    static CoverShape shape = [] {
        CoverShape s = LoadCoverShape(Platform::AppPath("cover_shape.txt"));
        shapeFromEnv(s);
        return s;
    }();
    return shape;
}

CardSize& sizeSetting() {
    static CardSize size = [] {
        CardSize s = LoadCardSize(Platform::AppPath("card_size.txt"), CurrentCoverShape());
        sizeFromEnv(s);
        return s;
    }();
    return size;
}
}  // namespace

CoverShape CurrentCoverShape() { return shapeSetting(); }

void SetCurrentCoverShape(CoverShape shape) {
    shapeSetting() = shape;
    CoverShape ignored;
    if (!shapeFromEnv(ignored)) SaveCoverShape(Platform::AppPath("cover_shape.txt"), shape);
}

CardSize CurrentCardSize() { return sizeSetting(); }

void SetCurrentCardSize(CardSize size) {
    sizeSetting() = size;
    CardSize ignored;
    if (!sizeFromEnv(ignored)) SaveCardSize(Platform::AppPath("card_size.txt"), size);
}

}  // namespace Art
