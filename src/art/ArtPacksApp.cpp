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

}  // namespace Art
