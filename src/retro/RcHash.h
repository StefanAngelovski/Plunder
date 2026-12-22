#pragma once
/* RetroAchievements' hash of a game (the MD5 its servers know a version by), from rcheevos.
 * console: RetroAchievements' console id. 1 and the 32 hex digits in out, else 0. */
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int plunder_rc_hash_file(int console, const char* path, char out[33]);
int plunder_rc_hash_buffer(int console, const unsigned char* data, size_t size, char out[33]);
#ifdef __cplusplus
}
#endif
