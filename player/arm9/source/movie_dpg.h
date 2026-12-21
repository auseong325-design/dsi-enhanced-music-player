#ifndef MUSIC_MOVIE_DPG_H
#define MUSIC_MOVIE_DPG_H
#include "view_stream.h"
#include "movie_iso.h"
#include "../../codecs/plmpeg/mpeg1.h"

typedef struct { uint32_t offset, end; } mpeg_piece_t;
typedef struct { uint32_t frame, at; } mpeg_key_t;
typedef struct {
    unsigned w, h, frames, rate, scale, frequency;
    mpeg_piece_t *pieces;
    uint32_t video_count, audio_count;
    int32_t delay;
    mpeg_key_t *index;
    uint32_t audio_start, audio_end, video_start, video_end;
    uint32_t table, keys, next, origin, offset, limit;
    uint32_t saved, saved_at;
    bool silent;
    unsigned stride;
    uint8_t *data;
    mpeg1_t *decoder;
} dpg_t;

bool dpg_open(dpg_t *d, view_stream_t *s);
void dpg_close(dpg_t *d);
bool dpg_picture(dpg_t *d, view_stream_t *s, unsigned target, bool reset, uint16_t *dst);
bool mpeg_open(dpg_t *d, view_stream_t *s, bool program, iso_movie_t *mov);
bool dpg_read_video(const dpg_t *d, view_stream_t *s, uint32_t pos, void *dst, uint32_t n);
unsigned mpeg_key(const dpg_t *d, unsigned frame);
bool dpg_read_audio(const dpg_t *d, view_stream_t *s, uint32_t pos, void *dst, uint32_t n);
bool dpg_audio(const dpg_t *d, view_stream_t *s, uint32_t *pos, uint32_t *size);
#endif
