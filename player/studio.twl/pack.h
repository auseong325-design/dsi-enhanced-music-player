// Files of the drawer: a small deflate, PNG out and in, GIF animation out and
// in. Everything streams through a sink, so no complete file is held.
#ifndef STUDIO_PACK_H
#define STUDIO_PACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*pack_sink_t)(void *ctx, const void *data, size_t n);

enum { PACK_WINDOW = 32768, PACK_SYMBOLS = 8192, GIF_CODES = 4096, GIF_SLOTS = 8192 };

typedef struct {
    pack_sink_t sink;
    void *ctx;
    void (*pump)(void);
    bool ok;
    uint32_t bits, adler;
    int have, used, syms, fill, at;
    uint32_t extra;             // raw bits that belong to the symbols of this block
    char chunk[5];              // PNG chunk the output is written into
    uint16_t literal[288], distance[32], lengths[20];
    uint16_t code[288], code_d[32], code_l[20];
    uint8_t len[288], len_d[32], len_l[20];
    uint32_t weight[576];
    int16_t parent[576], order[288];
    uint16_t head[4096][2];
    uint32_t sym[PACK_SYMBOLS]; // length << 16 | distance, or a literal
    uint8_t out[4096];
    uint8_t window[2 * PACK_WINDOW + 264];
    uint8_t map[32768];         // colour to palette index
    uint8_t row[3][256 * 4 + 1];
    uint8_t palette[768], before[256 * 4], line[256 * 4 + 1];
} pack_t;

typedef struct {
    int w, h;
    const uint16_t *px;         // BGR555, bit 15 = paint
    // Private part: the layers as they were drawn, so that the page can be
    // continued. count 0 leaves it out.
    const uint16_t *layer[2];
    uint8_t count, active, paper, mark;
    const uint16_t *thumb;      // 48 x 36, or NULL
    const void *trail;          // how it was drawn (trail.h), or NULL
    uint32_t trail_bytes;
} png_page_t;

enum { THUMB_W = 48, THUMB_H = 36 };

bool png_write(pack_t *p, const png_page_t *page, pack_sink_t sink, void *ctx, void (*pump)(void));
// Averages the picture down to a thumbnail, whole width, cut to 4:3.
void png_thumb(const uint16_t *px, int w, int h, uint16_t out[THUMB_W * THUMB_H]);

typedef struct {
    int w, h, bits, type, layers, active, paper, mark;
    bool interlaced;
} png_info_t;
// Reads the header and the drawer's own chunks. False if it is no PNG.
bool png_info(const uint8_t *file, size_t size, png_info_t *info);
const uint16_t *png_find_thumb(const uint8_t *file, size_t size);   // unaligned bytes, or NULL

typedef size_t (*inflate_t)(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);
// Moves the data chunks together inside file (it is destroyed) and inflates.
// layers: out takes w * h * layers pixels. False if the file has no layers.
bool png_read_layers(uint8_t *file, size_t size, const png_info_t *info, inflate_t inflate, void *work,
                     uint16_t *out);
// How it was drawn; call it after png_read_layers. out NULL: only what it
// takes in the file. 0 if there is none or it is damaged.
size_t png_read_trail(uint8_t *file, size_t size, const png_info_t *info, inflate_t inflate, void *work,
                      uint8_t *out, size_t cap);
// The visible picture: 8-bit gray, RGB, palette or alpha, not interlaced.
// raw takes png_raw_bytes(). Pixels under half opacity come out clear.
size_t png_raw_bytes(const png_info_t *info);
bool png_read(uint8_t *file, size_t size, const png_info_t *info, inflate_t inflate, void *work,
              uint8_t *raw, uint16_t *out);

// GIF animation with four colours a frame.
typedef struct {
    pack_sink_t sink;
    void *ctx;
    bool ok;
    int w, h;
    uint32_t bits;
    int have, used;
    uint8_t out[256];
    uint16_t child[GIF_CODES][4];   // the code for this one and one more pixel, 0 = none
} gif_t;

bool gif_begin(gif_t *g, int w, int h, const char *comment, pack_sink_t sink, void *ctx);
// index: one byte a pixel, 0..3. hundredths: display time, 2 or more.
bool gif_frame(gif_t *g, const uint8_t *index, const uint16_t palette[4], int hundredths);
bool gif_end(gif_t *g);

// The same with up to 256 colours for all frames, and frames that change only
// a part. rgb: 768 bytes. table: GIF_SLOTS words, used up.
bool gif_begin_wide(gif_t *g, int w, int h, const char *comment, const uint8_t *rgb, pack_sink_t sink, void *ctx);
bool gif_frame_wide(gif_t *g, const uint8_t *index, int stride, int x, int y, int w, int h, int hundredths,
                    uint32_t *table);

typedef struct {
    const uint8_t *file;
    size_t size, at;
    int w, h, hundredths, colors;
    char comment[64];
    uint16_t global[256];
    int global_count;
} gif_reader_t;
bool gif_open(gif_reader_t *r, const uint8_t *file, size_t size);
// The next frame over index (w * h bytes, kept between calls). work: 16 KB.
// 1 = frame, 0 = end, -1 = damaged. palette gets the first four colours.
int gif_next(gif_reader_t *r, uint8_t *index, uint16_t palette[4], void *work);

#endif
