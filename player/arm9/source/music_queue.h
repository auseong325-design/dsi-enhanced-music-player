#ifndef MUSIC_QUEUE_H
#define MUSIC_QUEUE_H
#include <stdint.h>
#include "browser.h"

typedef struct {
    uint32_t offset;
    uint16_t order, pos;
} music_slot_t;

// Optional side table, only for lists with ranges/overrides. Times are
// integer CD frames (75/s). A zero end means the natural file end.
typedef struct {
    uint32_t first, end;
    uint32_t title, artist, album, track; // Offsets into text and track number
} music_clip_t;

typedef struct {
    music_slot_t *slots;
    const char *text;
    int count;
    uint32_t bytes;
    music_clip_t *clips;
} music_queue_t;

typedef struct {
    uint64_t a, b;
    int32_t track;
    uint32_t phase;
} music_loop_t;

int music_next(const music_slot_t *slots, uint32_t n, uint32_t from, uint32_t repeat, int automatic);
int music_move(music_slot_t *slots, uint32_t n, uint32_t from, uint32_t to);
uint64_t music_elapsed(uint64_t output, uint32_t l, uint32_t m, uint32_t carry);
uint64_t music_seek_frame(uint32_t ms, uint32_t rate);
int music_bounds(uint32_t first, uint32_t end, uint32_t rate, uint64_t total,
                 uint64_t *start, uint64_t *length);
int music_mark(music_loop_t *loop, int track, uint64_t frame, uint32_t rate, uint64_t total);
uint32_t music_limit(const music_loop_t *loop, int track, uint64_t pos, uint64_t end, uint32_t want);

// Returns the selected track index, or -1 without changing the active queue.
int music_queue_replace(music_queue_t *q, const browser_t *b, int selected, uint32_t seed);
void mq_order(music_slot_t *slots, uint32_t count, uint32_t first, uint32_t seed);
void music_queue_path(const music_queue_t *q, int index, char path[512]);

#endif
