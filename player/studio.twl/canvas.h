// The drawing core of the drawer: paper, two layers, pens, fills and undo.
// No screen, file or console access. The caller owns all memory, so the DSi,
// the DS and the host tests run the same code.
#ifndef STUDIO_CANVAS_H
#define STUDIO_CANVAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Pixels are BGR555. Bit 15 marks paint; a clear pixel shows what is below.
enum { CV_MAX_W = 256, CV_MAX_H = 384, CV_TILE = 16, CV_MAX_TILES = 16 * 24, CV_OPS = 512, CV_MAX_SIZE = 48 };

enum { INK_PENCIL, INK_PEN, INK_BRUSH, INK_MARKER, INK_LIGHT, INK_CRAYON, INK_CHALK, INK_SPRAY,
       INK_GEL, INK_RAINBOW, INK_ERASER, INK_COUNT };
enum { PAPER_WHITE, PAPER_CREAM, PAPER_LINED, PAPER_GRID, PAPER_KRAFT, PAPER_BLACK, PAPER_BOARD, PAPER_CLEAR,
       PAPER_COUNT };
enum { SHAPE_LINE, SHAPE_RECT, SHAPE_OVAL, SHAPE_RECT_FULL, SHAPE_OVAL_FULL, SHAPE_COUNT };

typedef struct {
    uint8_t ink, size;      // INK_*, 1..CV_MAX_SIZE pixels
    uint8_t mirror;         // 1 = also draw the left/right mirror image
    uint16_t color;
    uint16_t seed;          // the same seed draws the same grain
} pen_t;

typedef struct { uint32_t at, size; uint16_t tiles; } canvas_op_t;

// What just happened, for whoever keeps a trail of the picture (trail.h).
enum { CS_BEGIN, CS_END, CS_REVERT, CS_UNDO, CS_REDO, CS_DOWN, CS_MOVE, CS_REST, CS_UP, CS_SHAPE, CS_FILL,
       CS_PASTE, CS_CUT, CS_FLIP, CS_MERGE, CS_ERASE };
typedef struct {
    uint8_t what, layer;
    int x, y, w, h, n;          // n: CS_END = something changed, else a shape, a colour, a scale
    const pen_t *pen;
    const uint16_t *px;         // CS_PASTE: valid until the operation ends
} canvas_step_t;

typedef struct canvas {
    int w, h, tw, th, layers, active;
    uint8_t paper, visible;     // visible: bit per layer
    uint16_t *layer[2], *flat;  // flat is the picture as it is seen
    uint8_t *mask;              // one bit per pixel: touched by this stroke, or by a fill
    uint8_t *grain;             // 64 x 64 paper tooth
    int16_t (*stack)[2];        // for fills
    // The area of flat that changed since canvas_take_dirty().
    int x0, y0, x1, y1;
    // The stroke in progress.
    pen_t pen;
    int px, py, mx, my, points; // last point, last midpoint, Q8
    int cx, cy, rest, width;    // pen position, distance to the next dab, Q8
    uint32_t rnd, hue;
    uint8_t span[CV_MAX_SIZE];
    int span_size;
    bool drawing, mask_used;
    // Undo: closed operations in a ring of bytes, each one the tiles before
    // it and the tiles after it.
    uint8_t *ring;
    uint32_t cap, head, tail;
    canvas_op_t ops[CV_OPS];
    int first, count, done;     // ops[(first + i) % CV_OPS], done of count are applied
    uint32_t open_at;
    uint16_t open_tiles;
    bool open, lost;
    uint32_t saved[2][(CV_MAX_TILES + 31) / 32];
    // Called before each change, and after an operation has ended.
    void (*log)(void *ctx, struct canvas *c, const canvas_step_t *s);
    void *log_ctx;
} canvas_t;

size_t canvas_bytes(int w, int h, int layers);
// memory: canvas_bytes() bytes, 4-byte aligned. undo: any size from 32 KB.
bool canvas_init(canvas_t *c, void *memory, int w, int h, int layers, void *undo, size_t undo_bytes);
void canvas_wipe(canvas_t *c, int paper);   // an empty page, no undo
void canvas_paper(canvas_t *c, int paper);  // the same drawing on other paper
uint16_t canvas_paper_at(int paper, int x, int y);
// Recomputes the picture from the layers.
void canvas_flatten(canvas_t *c, int x, int y, int w, int h);
void canvas_show(canvas_t *c, int visible);
bool canvas_take_dirty(canvas_t *c, int *x, int *y, int *w, int *h);

// A stroke. Coordinates are Q4 pixels. Each begin..end is one undo step.
void canvas_pen_down(canvas_t *c, const pen_t *pen, int x, int y);
void canvas_pen_move(canvas_t *c, int x, int y);
void canvas_pen_up(canvas_t *c);
// An empty dab counter for the airbrush while the stylus rests.
void canvas_pen_rest(canvas_t *c);

// One operation can hold several of these. Coordinates are whole pixels.
bool canvas_begin(canvas_t *c);
void canvas_end(canvas_t *c);
void canvas_revert(canvas_t *c);    // back to canvas_begin, still open
void canvas_shape(canvas_t *c, const pen_t *pen, int shape, int x0, int y0, int x1, int y1);
void canvas_fill(canvas_t *c, int x, int y, uint16_t color, void (*pump)(void));
// px: w x h pixels, bit 15 = paint. scale is 1..4.
void canvas_paste(canvas_t *c, const uint16_t *px, int w, int h, int x, int y, int scale);
// Copies paint of the active layer. clear: also remove it there.
void canvas_cut(canvas_t *c, uint16_t *out, int x, int y, int w, int h, bool clear);
void canvas_flip(canvas_t *c, bool vertical);
void canvas_merge(canvas_t *c);     // the upper layer onto the lower one
void canvas_erase(canvas_t *c);     // the active layer

bool canvas_undo(canvas_t *c);
bool canvas_redo(canvas_t *c);
static inline bool canvas_can_undo(const canvas_t *c) { return c->done > 0; }
static inline bool canvas_can_redo(const canvas_t *c) { return c->done < c->count; }

static inline uint16_t canvas_mix(uint16_t d, uint16_t s, unsigned k)   // k 0..32
{
    uint32_t rb = ((s & 0x7c1f) * k + (d & 0x7c1f) * (32 - k)) >> 5;
    uint32_t g = ((s & 0x03e0) * k + (d & 0x03e0) * (32 - k)) >> 5;
    return 0x8000 | (rb & 0x7c1f) | (g & 0x03e0);
}
uint16_t canvas_hue(uint32_t position);     // 0..191 around the colour circle

#endif
