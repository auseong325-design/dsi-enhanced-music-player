#ifndef MUSIC_GALLERY_H
#define MUSIC_GALLERY_H
#include "picture.h"

// A virtual canvas is sampled into a single LCD, two LCDs or the navigator.
// Rotation and EXIF mirroring never require an extra full-sized allocation.
typedef struct {
    picture_t pic;
    unsigned zoom, rotation, x, y, w, h;
    bool dual, paused;
    uint32_t revision;          // The view: place, size, turn, what the buttons say
    uint32_t frame;             // The picture of an animation that is shown
} gallery_t;

void gallery_layout(gallery_t *g, bool reset);
void gallery_move(gallery_t *g, int action);
void gallery_blit(const gallery_t *g, uint16_t *lcd, bool bottom, void (*pump)(void));
void gallery_preview(const gallery_t *g, uint16_t *lcd, int x, int y, int w, int h, uint16_t border);
#endif
