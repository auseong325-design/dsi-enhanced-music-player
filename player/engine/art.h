// Cover art: finds a track's picture (embedded, or a cover file in its
// folder) and decodes a JPEG or PNG into a small square of DS pixels.
#ifndef ART_H__
#define ART_H__

#include <stdbool.h>
#include <stdint.h>

#include "decoder.h"

typedef struct {
    char path[512];
    uint32_t offset;    // Start of the image data in the file
    uint32_t size;      // 0 = to the end of the file
    uint32_t page;      // With a coding: see track_info_t
    uint8_t coding;
} art_src_t;

// Embedded art from the tags, else cover.jpg / folder.jpg / front.jpg /
// album.jpg or PNG equivalents next to the track. Returns false if there is none.
bool art_find(const char *track_path, const track_info_t *info, art_src_t *src);

// Baseline JPEG and non-interlaced PNG to box x box BGR555 (1..256).
// The background fills letterboxing and transparent pixels. art_load
// can retry with an adjacent image if the embedded one is damaged.
typedef bool (*art_renderer_t)(const art_src_t *, uint16_t *, int, uint16_t);
bool art_load(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t bg,
              art_renderer_t render);
bool art_decode(const art_src_t *src, uint16_t *out, int box, uint16_t bg);

// The same in pieces, so that a large picture never holds up the screen and
// the buttons. enough() is asked after every few pixels: true stops there,
// and the next art_more() goes on from the same place. art_yield is not
// asked. The file stays open and out is unfinished until art_end().
typedef struct art_job art_job_t;
art_job_t *art_begin(const art_src_t *src, uint16_t *out, int box, uint16_t bg, bool (*enough)(void));
int art_more(art_job_t *job);       // 1 = finished, 0 = cannot be read, -1 = not yet
void art_end(art_job_t *job);       // at any time; NULL is fine

// Last result: 100 + jd_prepare error, 200 + jd_decomp result (200 = OK),
// 300/301 PNG success/error, -1 = abandoned by art_yield.
extern int art_last_error;

// Called while reading and while emitting rows: the player refills
// audio here. Returning true abandons the decode (art_decode returns false
// and art_last_error is -1).
extern bool (*art_yield)(void);

#endif // ART_H__
