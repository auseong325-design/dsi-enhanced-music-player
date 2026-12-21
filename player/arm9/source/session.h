#ifndef MUSIC_SESSION_H
#define MUSIC_SESSION_H
#include "config.h"
#include "player.h"
bool session_restore(const config_t *cfg);
bool session_snapshot(config_t *cfg);
bool session_export(char *name, size_t cap);
typedef enum { EXPORT_SAVED, EXPORT_EMPTY, EXPORT_NAME, EXPORT_EXISTS, EXPORT_FAILED } export_result_t;
// A typed playlist name as a file name in _dsimusic, with ".m3u8". False
// for path separators, characters FAT or Windows reject, reserved device
// names, a trailing dot and names that are empty after trimming spaces.
bool session_name(const char *typed, char *file, size_t cap);
// An empty name keeps the numbered DSi-####.m3u8. Never overwrites a file;
// on success the file name is written to name.
export_result_t session_export_as(const char *typed, char *name, size_t cap);
#endif
