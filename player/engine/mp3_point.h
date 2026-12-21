// A compact, optional resume hint. Config files without it keep pos_ms.
// The frame number and file offset refer to the start of decoder preroll.
#ifndef MP3_POINT_H
#define MP3_POINT_H
#include <stdint.h>

typedef struct {
    uint64_t sample;
    uint32_t ordinal, offset, guard, estimated;
} mp3_point_t;
_Static_assert(sizeof(mp3_point_t) == 24, "Rust Point");
#endif
