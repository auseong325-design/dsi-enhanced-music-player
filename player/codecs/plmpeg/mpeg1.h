#ifndef MUSIC_MPEG1_H
#define MUSIC_MPEG1_H
#include <stdint.h>
#include <stdbool.h>

typedef struct plm_video_t mpeg1_t;
// Sequence and picture point just past the corresponding 00 00 01 xx.
// Plane data is borrowed until the next decode or destruction.
mpeg1_t *mpeg1_open(const uint8_t *sequence, unsigned n, unsigned w, unsigned h);
bool mpeg1_is_mpeg2(const mpeg1_t *v);
void mpeg1_close(mpeg1_t *v);
bool mpeg1_decode(mpeg1_t *v, const uint8_t *picture, unsigned n, bool first);
void mpeg1_planes(const mpeg1_t *v, const uint8_t **planes, bool flush);

#endif
