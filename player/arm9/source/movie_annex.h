#ifndef MUSIC_MOVIE_ANNEX_H
#define MUSIC_MOVIE_ANNEX_H
#include "movie_dpg.h"
#include "movie_iso.h"

// Incremental packet index. Only the two parameter sets need a copy after
// indexing. Source data and access units always stay in the original file.
typedef struct {
    iso_movie_t *movie;
    iso_packet_t sps, pps;
    uint32_t video_cap, audio_cap, picture, nal, audio_at, skip;
    uint8_t first, have, audio_header[7];
    bool idr;
} annex_t;

bool annex_mark(annex_t *a, uint32_t at, const uint8_t *unit);
bool annex_finish(annex_t *a, dpg_t *d, view_stream_t *file);
bool annex_audio(annex_t *a, const uint8_t *data, size_t len);
#endif
