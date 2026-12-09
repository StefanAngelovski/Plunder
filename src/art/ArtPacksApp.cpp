#include "ArtPacks.h"

#include "../platform/Platform.h"

namespace Art {

Store& Packs() {
    static Store store(Platform::AppPath("art"));
    return store;
}

}  // namespace Art
