// Drawing on the two screens' 16-bit bitmaps (BG2), shared by the UIs:
// rectangles, theme images (skin.c) with alpha, text, a background image
// per screen to restore regions from, and per-region change tracking so a
// region is redrawn only when what it shows changes.
#ifndef GFX_H__
#define GFX_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "skin.h"

#define RGB(r, g, b) ((uint16_t)(0x8000 | (((b) >> 3) << 10) | (((g) >> 3) << 5) | ((r) >> 3)))

enum { TOP = 0, BOT = 1 };
enum { LEFT, CENTER, RIGHT };

#define AT_OWN -1000    // put(): at the image's own position
#define REGIONS 16

// d blended toward s by a/255 (BGR555; red and blue move together, the
// fields cannot overflow into each other at 5 extra bits).
static inline uint16_t blend(uint16_t d, uint16_t s, int a)
{
    uint32_t k = (uint32_t)(a * 33) >> 8;       // 0..32
    uint32_t rb = ((s & 0x7C1F) * k + (d & 0x7C1F) * (32 - k)) >> 5;
    uint32_t g = ((s & 0x03E0) * k + (d & 0x03E0) * (32 - k)) >> 5;
    return 0x8000 | (rb & 0x7C1F) | (g & 0x03E0);
}

// Off-screen 256x192 surfaces. While one is bound to a screen, all drawing on that
// screen goes to it: its pixels, its chrome (fill) and its change tracking.
// The area drawn is recorded (dx0..dx1, dy0..dy1; empty when dx1 <= dx0)
// for the compositor, which takes it with gfx_take_dirty().
typedef struct {
    uint16_t *px;               // NULL: the screen's own bitmap
    const uint16_t *chrome;
    uint32_t key[REGIONS];
    bool valid[REGIONS];
    int dx0, dy0, dx1, dy1;
} gfx_surface_t;

void gfx_bind(int s, gfx_surface_t *surf);      // NULL: the screen itself
void gfx_dirty(int s, int x, int y, int w, int h);
// The drawn area of a surface since the last call (false if none).
bool gfx_take_dirty(gfx_surface_t *surf, int *x0, int *y0, int *x1, int *y1);

// Composed screens. The LCD bitmaps are single buffers: a region that is
// cleared and redrawn in place is visible half-drawn whenever the frame is
// late (audio decoding, the Wi-Fi worker, a storage read) and the LCD scans
// it in between. A screen with a back buffer (256x192, from gfx_set_buffer)
// is drawn there while gfx_compose() is on; gfx_present() then copies the
// area drawn to the LCD bitmap in one top-down pass, so the LCD only ever
// holds complete states. Without a buffer both calls do nothing and drawing
// goes to the LCD bitmap as before.
void gfx_set_buffer(int s, uint16_t *px);
// False if the screen has no buffer (drawing stays direct).
bool gfx_compose(int s, bool on);
// Clears the buffer to transparent, like a blank LCD bitmap. Nothing is
// shown until the next gfx_present(), which then copies the whole screen.
void gfx_wipe(int s);
// Detach a finished surface for the next pass, retaining its dirty bounds.
// False if there was no pending image.
bool gfx_defer(int s);
// True if pixels were copied to the LCD bitmap.
bool gfx_present(int s);

// Clip rectangle for all drawing (rect, fill, images, text); the whole
// screen by default.
typedef struct { int x0, y0, x1, y1; } gfx_clip_t;
extern gfx_clip_t gfx_clip_rect;
void gfx_clip(int x, int y, int w, int h);
void gfx_noclip(void);

void rect(int s, int x, int y, int w, int h, uint16_t c);
// Rectangle with 2 px rounded corners.
void rrect(int s, int x, int y, int w, int h, uint16_t c);

// Background of a screen (256x192 pixels, e.g. a theme image or a buffer
// the UI composed); NULL = flat colours. fill() restores regions from it.
void gfx_set_chrome(int s, const uint16_t *px);
const uint16_t *gfx_chrome(int s);
void fill(int s, int x, int y, int w, int h, uint16_t flat);

// Theme images: whether put() may use them (a file theme is loaded).
void gfx_use_images(bool on);
// Columns c0..c0+cw of an image at (dx, dy), alpha-blended.
void blit_cols(int s, const skin_img_t *im, int dx, int dy, int c0, int cw);
// Draws a theme image (x = AT_OWN: at its own position). False if missing.
bool put(int s, const char *name, int x, int y);
// A horizontal fill image cut to width w, keeping its rounded right end.
bool put_bar(int s, const char *name, int x, int y, int w);
// A horizontal image at width w: cut like put_bar, or when wider, its
// middle column repeated.
bool put_wide(int s, const char *name, int x, int y, int w);

// Text clipped to w (".." when cut), aligned in w; shadow != 0 draws a
// 1 px shadow below in that colour.
void gfx_text(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, uint16_t shadow);

// Change tracking
bool changed(int s, int region, uint32_t key);
void invalidate(int s);
bool region_ok(int s, int region);
void region_set(int s, int region, bool ok);
uint32_t hs(uint32_t h, const char *s);
uint32_t hi(uint32_t h, uint32_t v);

void fmt_time(char *out, size_t len, uint32_t ms);

#endif // GFX_H__
