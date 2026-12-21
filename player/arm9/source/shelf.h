#ifndef MUSIC_SHELF_H
#define MUSIC_SHELF_H
#include "view_stream.h"

#define SHELF_MARKS 8
typedef struct {
    uint32_t sheet, offset;
} location_t;
typedef struct {
    uint32_t path, content, size;
    location_t last, marks[SHELF_MARKS];
    uint8_t count, turn, tone, large, wide, span, rotation, reserved;
} shelf_entry_t;
bool shelf_open(shelf_entry_t *item, const char *path, view_stream_t *file);
bool shelf_save(const shelf_entry_t *item);
#endif
