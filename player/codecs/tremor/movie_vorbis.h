#ifndef MUSIC_MOVIE_VORBIS_H
#define MUSIC_MOVIE_VORBIS_H
#include "../../arm9/source/movie_iso.h"
#define VORBIS_PACKET 8192u

bool movie_vorbis_open(view_stream_t *input,iso_movie_t *movie);
bool movie_vorbis_reset(void);
bool movie_vorbis_frame(uint8_t *data,unsigned bytes,int16_t *dst,unsigned frames);
void movie_vorbis_close(void);
#endif
