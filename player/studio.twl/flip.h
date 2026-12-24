// The flipbook's core: up to 300 pages of 256 x 192, each with two one-bit
// layers in one of three inks. The open page lies plain in memory, all others
// are packed in one pool together with the steps for undo. No screen, file or
// console access; the caller gives the memory.
#ifndef STUDIO_FLIP_H
#define STUDIO_FLIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pack.h"

enum { FLIP_W = 256, FLIP_H = 192, FLIP_WORDS = 8, FLIP_LAYER = FLIP_H * FLIP_WORDS * 4, FLIP_RAW = 2 * FLIP_LAYER,
       FLIP_PAGES = 300, FLIP_STEPS = 64, FLIP_BLOCKS = 2 * FLIP_PAGES + FLIP_STEPS + 8,
       FLIP_PACKED = FLIP_RAW + 1 };           // the most a packed page can take
enum { FLIP_BLACK, FLIP_RED, FLIP_BLUE, FLIP_INKS };    // black is white on dark paper
enum { FLIP_SOLID, FLIP_HALF, FLIP_LIGHT, FLIP_TONES };
enum { FLIP_NONE = 0xffff };

// Bit 0 of a word is the left one of 32 pixels. Layer 0 lies on top.
typedef uint32_t flip_row_t[FLIP_WORDS];
typedef struct { flip_row_t layer[2][FLIP_H]; } flip_bits_t;

// The colours of a page in one byte: ink of layer 0, of layer 1, dark paper.
#define FLIP_LOOK(front, rear, dark) ((front) | (rear) << 2 | (dark) << 4)
static inline int flip_ink(int look, int layer) { return look >> (layer ? 2 : 0) & 3; }
static inline bool flip_dark(int look) { return look >> 4 & 1; }
bool flip_look_valid(int look);

typedef struct { uint32_t uid; uint16_t block; uint8_t look, fresh; } flip_leaf_t;    // fresh: turned to, never drawn on
typedef struct { uint32_t at, serial; uint16_t size, refs; } flip_block_t;
typedef struct { uint32_t uid; uint16_t block; uint8_t before, after, undone; } flip_step_t;
// Everything a draft needs, directly in front of the pool.
typedef struct {
    char magic[4];
    uint32_t used;
    uint16_t count, open, speed;                // speed in tenths of a page a second
    uint8_t loop, spare;
    flip_leaf_t leaf[FLIP_PAGES];
} flip_head_t;

typedef struct { uint8_t size, tone, layer; bool clear; } flip_pen_t;   // size 1..24

typedef struct {
    flip_head_t *head;
    uint8_t *pool;
    uint32_t cap, live, steps_live, uid, serial;
    flip_block_t block[FLIP_BLOCKS];
    flip_step_t step[FLIP_STEPS];               // oldest first
    int steps;
    flip_leaf_t clip[FLIP_PAGES];
    int clips;
    uint16_t area;                              // a copied piece of a page
    uint8_t area_look;
    int ax, ay, aw, ah, adx, ady;
    // The open page, the page before the operation in progress, and the piece
    // that is being moved with the page below it.
    flip_bits_t *now, *base, *temp, *lift, *rest;
    uint8_t base_look;
    bool touched, busy, lifted;
    int lx, ly, lw, lh, dx, dy;
    int x0, y0, x1, y1;                         // changed since flip_take_dirty()
    // The stroke.
    flip_pen_t pen;
    int px, py, mx, my, cx, cy;                 // last point, last midpoint (Q4), pen in pixels
    int last[2], held[2], corner;               // corners of thin lines are cut
    uint8_t span[24];
} flip_t;

// memory: flip_bytes(pool) bytes, 32-byte aligned.
size_t flip_bytes(size_t pool);
void flip_init(flip_t *b, void *memory, size_t pool, int look);

// ---- Pages
static inline int flip_count(const flip_t *b) { return b->head->count; }
static inline int flip_at(const flip_t *b) { return b->head->open; }
static inline int flip_look(const flip_t *b, int page) { return b->head->leaf[page].look; }
int flip_length(const flip_t *b);               // pages of the film: not an untouched last one
bool flip_go(flip_t *b, int page);              // packs the open page and opens another
bool flip_commit(flip_t *b);                    // packs the open page
void flip_read(const flip_t *b, int page, flip_bits_t *out);
// The same number means the same drawing; the open page has none while it changes.
uint32_t flip_serial(const flip_t *b, int page);
bool flip_blank(const flip_t *b, int page);
bool flip_empty(const flip_t *b);               // nothing drawn in the whole book
// False: 300 pages, or no room.
bool flip_insert(flip_t *b, int at, bool fresh);    // an empty page with the look of its neighbour; opens it
bool flip_repeat(flip_t *b, int from, int n);       // the same pages once more, behind them; opens the first
bool flip_delete(flip_t *b, int from, int n);       // into the clipboard
bool flip_move(flip_t *b, int from, int n, int to); // to: position of the first page afterwards
bool flip_copy(flip_t *b, int from, int n);
int flip_paste(flip_t *b, int at);                  // pages added
// Room for one more full page. Without it nothing may be drawn or added.
bool flip_room(const flip_t *b);
uint32_t flip_free(const flip_t *b);                // bytes

// ---- Drawing on the open page. Each begin..end is one step of undo.
bool flip_begin(flip_t *b);
bool flip_end(flip_t *b);                       // true if something changed
void flip_pen_down(flip_t *b, const flip_pen_t *pen, int x, int y);     // Q4 pixels
void flip_pen_move(flip_t *b, int x, int y);
bool flip_pen_up(flip_t *b);
bool flip_fill(flip_t *b, int x, int y, int layer, int tone);
bool flip_clear(flip_t *b);
bool flip_set_look(flip_t *b, int look);        // a step as well
void flip_paper_all(flip_t *b, bool dark);       // every page, without a step
bool flip_layer_blank(const flip_t *b, int layer);
bool flip_undo(flip_t *b);
bool flip_redo(flip_t *b);
bool flip_can_undo(const flip_t *b);
bool flip_can_redo(const flip_t *b);
bool flip_take_dirty(flip_t *b, int *x0, int *y0, int *x1, int *y1);

// ---- Moving a piece. Both layers go with it, as they are seen.
bool flip_lift(flip_t *b, int x, int y, int w, int h);
void flip_shift(flip_t *b, int dx, int dy);     // from where it was lifted
bool flip_drop(flip_t *b);
void flip_lift_clear(flip_t *b);                // the piece is thrown away
bool flip_area_copy(flip_t *b, int x, int y, int w, int h);     // also while it is lifted
bool flip_area_paste(flip_t *b);                // lifted, ready to be moved
static inline bool flip_has_area(const flip_t *b) { return b->area != FLIP_NONE; }

// ---- Packing (also the film file's private part)
size_t flip_pack(const flip_bits_t *p, uint8_t out[FLIP_PACKED]);
bool flip_unpack(const uint8_t *data, size_t n, flip_bits_t *out);     // false: damaged, out is blank

// ---- Seeing it (flip_view.c). Colours are BGR555 with bit 15.
typedef struct { uint16_t paper, ink[2], ghost[2]; } flip_colors_t;
enum { FLIP_BEFORE, FLIP_LONG_BEFORE, FLIP_AFTER };
uint16_t flip_paper(int look);
uint16_t flip_ink_color(int look, int ink);
uint16_t flip_ghost_color(int look, int which);
void flip_colors(int look, flip_colors_t *c);
// One picture of both layers, for the pages that shine through.
void flip_ghost(const flip_bits_t *p, flip_row_t out[FLIP_H]);
// Draws x0..x1, y0..y1 into a picture 256 pixels wide. ghost may be NULL.
void flip_show(uint16_t *out, const flip_bits_t *p, const flip_row_t *near, const flip_row_t *far,
               const flip_colors_t *c, int x0, int y0, int x1, int y1);
// The rows in which two pages differ. False if they are equal.
bool flip_differ(const flip_bits_t *a, const flip_bits_t *b, int *y0, int *y1);
// The page at w x h pixels, only x0..x1, y0..y1 of it. weight: 16 = as it is,
// more keeps thin lines dark. At most 160 wide.
void flip_small(const flip_bits_t *p, int look, int w, int h, int weight, uint16_t *out, int stride,
                int x0, int y0, int x1, int y1);

// ---- Time
extern const uint16_t flip_speeds[11];          // tenths of a page a second
int flip_speed_index(int speed);                // the nearest one
// The page on show after some time, -1 = the film is over.
int flip_frame_at(uint32_t ms, int speed, int start, int length, bool loop);

// ---- The film file (flip_file.c): a GIF animation that any program shows,
// with the two layers of every page in a block of its own behind the header.
typedef bool (*flip_read_t)(void *ctx, uint32_t at, void *out, uint32_t n);
enum { FLIP_OK, FLIP_FRAMES, FLIP_BAD };        // FRAMES: a GIF without our block, or changed since
enum { FLIP_WRITE_WORK = FLIP_W * FLIP_H + sizeof(gif_t) + 64, FLIP_FRAMES_WORK = 3 * FLIP_W * FLIP_H + 20480 };
bool flip_write(flip_t *b, void *work, pack_sink_t sink, void *ctx, void (*step)(int done, int all));
// quick: do not compare with the pictures, stop when the pool is full.
int flip_load(flip_t *b, uint32_t size, flip_read_t read, void *ctx, bool quick, void (*pump)(void));
// A GIF of up to four colours a frame and at most 256 x 192, from its pictures.
bool flip_load_frames(flip_t *b, const uint8_t *file, size_t size, void *work, bool quick, void (*pump)(void));
// The book as one piece of memory, for a draft, with m bytes of the caller's
// behind it. Those do not count in the n of flip_restore().
const void *flip_draft(flip_t *b, const void *more, size_t m, size_t *n);
bool flip_restore(flip_t *b, const void *data, size_t n);

// For flip_file.c: a new page behind the last one with this packed drawing.
bool flip_add_packed(flip_t *b, const uint8_t *data, size_t n, int look);
bool flip_add_same(flip_t *b, int page, int look);
bool flip_add_bits(flip_t *b, const flip_bits_t *p, int look);
const uint8_t *flip_packed(const flip_t *b, int page, size_t *n);  // after flip_commit()
bool flip_opened(flip_t *b);                    // the first page, after the last one was added
void flip_reset(flip_t *b, int look);           // a new book with one empty page

#endif
