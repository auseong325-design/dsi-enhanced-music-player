#ifndef MUSIC_MOVIE_VP8_H
#define MUSIC_MOVIE_VP8_H
#include "movie_iso.h"
bool ivf_read(view_stream_t *s, iso_movie_t *mov);
bool y4m_read(view_stream_t *s, iso_movie_t *mov);
void *movie_vp8_open(unsigned w, unsigned h);
bool movie_vp8_decode(void *codec, const uint8_t *src, unsigned n, bool reset, uint16_t *dst);
void movie_vp8_close(void *codec);
#endif
