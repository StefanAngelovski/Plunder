/* RetroAchievements' ROM hashing (rcheevos rhash, third_party/rcheevos), compiled as one unit,
 * behind two plain functions (RcHash.h) so the C++ code needs none of its headers. */
#include "RcHash.h"

#ifndef _WIN32
#include <strings.h>   /* strcasecmp: rcheevos expects it from its own build flags */
#endif

#include "../../third_party/rcheevos/src/rc_compat.c"
#include "../../third_party/rcheevos/src/rhash/md5.c"
#include "../../third_party/rcheevos/src/rhash/aes.c"
#include "../../third_party/rcheevos/src/rhash/cdreader.c"
#include "../../third_party/rcheevos/src/rhash/hash.c"
#include "../../third_party/rcheevos/src/rhash/hash_disc.c"
#include "../../third_party/rcheevos/src/rhash/hash_rom.c"
#include "../../third_party/rcheevos/src/rhash/hash_zip.c"
#include "../../third_party/rcheevos/src/rhash/hash_encrypted.c"

int plunder_rc_hash_file(int console, const char* path, char out[33]) {
    out[0] = '\0';
    return rc_hash_generate_from_file(out, (uint32_t)console, path) ? 1 : 0;
}

int plunder_rc_hash_buffer(int console, const unsigned char* data, size_t size, char out[33]) {
    out[0] = '\0';
    return rc_hash_generate_from_buffer(out, (uint32_t)console, data, size) ? 1 : 0;
}
