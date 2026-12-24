#ifndef MUSIC_PICTURE_H
#define MUSIC_PICTURE_H

#include "view_stream.h"

// RGB555 working image retained for panning. Source dimensions may be larger.
typedef struct {
    view_image_t pixels;
    unsigned width, height, turn;
    bool mirror, preview;
    const char *codec;
    void *animation;
    unsigned delay_ms;
} picture_t;

// Caller owns the stream. Only a playing animation continues to reference it.
bool picture_load(picture_t *p, view_stream_t *s, const char *name, bool animate);
// The size and the turn of a baseline JPEG, without its pixels.
bool picture_jpeg(picture_t *p, view_stream_t *s);
bool picture_advance(picture_t *p);
bool picture_refine(picture_t *p, view_stream_t *s);
void picture_dispose(picture_t *p);

// Additional bounded raster formats. The decoder chooses by signature.
bool raster_load(picture_t *p, view_stream_t *s, const char *ext);
#endif
