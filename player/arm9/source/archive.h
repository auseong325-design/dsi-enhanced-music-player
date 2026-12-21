// A private, read-only ZIP or TAR index. Member names never become OS paths.
#ifndef MUSIC_ARCHIVE_H
#define MUSIC_ARCHIVE_H
#include "view_stream.h"

typedef struct zip_file {
    const char *path;
    uint32_t offset, packed, size, crc;
    uint16_t method, flags;
} zip_file_t;

typedef struct {
    view_stream_t *src;
    zip_file_t *files;
    unsigned count, limit;
    uint16_t *bins;
    char *names;
    bool tar;
} archive_t;
bool archive_tar(archive_t *ar, view_stream_t *s);
bool archive_open(archive_t *ar, view_stream_t *s);
void archive_dispose(archive_t *ar);
int archive_find(const archive_t *ar, const char *name);
uint8_t *archive_read(archive_t *ar, unsigned i, uint32_t cap, size_t *length);
#endif
