// A flipbook played small and in a loop, for a card on the upper screen. One
// at a time; about 270 KB while it is open.
#ifndef STUDIO_FLIP_PLAY_H
#define STUDIO_FLIP_PLAY_H
#include <stdbool.h>
#include <stdint.h>

bool flip_play_open(const char *path);      // false: not a flipbook, or no memory
// The page of this moment in w x h pixels (BGR555 with bit 15, at most 160
// wide). False if it is the one already drawn. The film begins at the first call.
bool flip_play_frame(uint32_t ms, uint16_t *px, int stride, int w, int h);
void flip_play_close(void);
#endif
