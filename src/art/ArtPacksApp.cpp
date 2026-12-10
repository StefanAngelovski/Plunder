#include "ArtPacks.h"
#include "CoverShape.h"

#include "../platform/Platform.h"

namespace Art {

Store& Packs() {
    static Store store(Platform::AppPath("art"));
    return store;
}

namespace {
CoverShape& shapeSetting() {
    static CoverShape shape = LoadCoverShape(Platform::AppPath("cover_shape.txt"));
    return shape;
}
}  // namespace

CoverShape CurrentCoverShape() { return shapeSetting(); }

void SetCurrentCoverShape(CoverShape shape) {
    shapeSetting() = shape;
    SaveCoverShape(Platform::AppPath("cover_shape.txt"), shape);
}

namespace {
CardSize& sizeSetting() {
    static CardSize size = LoadCardSize(Platform::AppPath("card_size.txt"), CurrentCoverShape());
    return size;
}
}  // namespace

CardSize CurrentCardSize() { return sizeSetting(); }

void SetCurrentCardSize(CardSize size) {
    sizeSetting() = size;
    SaveCardSize(Platform::AppPath("card_size.txt"), size);
}

}  // namespace Art
