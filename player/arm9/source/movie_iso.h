#ifndef MUSIC_MOVIE_ISO_H
#define MUSIC_MOVIE_ISO_H
#include "view_stream.h"

// The high bit on a video packet marks an independently decodable picture.
typedef struct { uint32_t offset, size; } iso_packet_t;
typedef struct {
    uint32_t video, width, height, frames, rate, scale, header, bytes;
    uint32_t audio, channels, frequency, packets;
    int32_t delay;
    uint32_t packet_samples, duration_ms, vorbis_header, vorbis_bytes;
} iso_info_t;
enum { ISO_JPEG=1, ISO_M4V=2, ISO_AVC=3, ISO_VP8=4, ISO_Y4M=5, ISO_H263=6, ISO_DIV3=7 };
enum { ISO_LE=1, ISO_BE, ISO_MP3, ISO_AAC, ISO_MP2, ISO_OPUS, ISO_VORBIS };
typedef struct {
    iso_info_t info;
    iso_packet_t *video, *audio;
    uint32_t *times; // ms from the first picture, only for varying frame durations
    uint8_t *config; // avcC rebuilt from Annex B SPS and PPS
    bool combined;
} iso_movie_t;
bool stream_movie_read(view_stream_t *s, iso_movie_t *mov, bool silent);
bool iso_movie_read(view_stream_t *s, iso_movie_t *mov, bool silent);
void iso_movie_free(iso_movie_t *mov);
#endif
