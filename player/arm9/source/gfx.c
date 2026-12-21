#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "utext.h"

// What each screen draws to: its own bitmap, or a bound surface.
static gfx_surface_t screens[2];
static gfx_surface_t *cur[2] = { &screens[0], &screens[1] };
static bool images;

gfx_clip_t gfx_clip_rect = { 0, 0, 256, 192 };

// Back buffers of the composed screens (gfx.h). present_all: the screen was
// invalidated, or drawn directly in between, so the next present copies the
// whole buffer and not only the area drawn since.
static uint16_t *back[2];
static bool present_all[2], deferred[2];

void gfx_bind(int s, gfx_surface_t *surf)
{
    cur[s] = surf ? surf : &screens[s];
    utext_redirect(s, cur[s]->px);
}

void gfx_set_buffer(int s, uint16_t *px)
{
    back[s] = px;
    gfx_wipe(s);
}

void gfx_wipe(int s)
{
    if (back[s] == NULL)
        return;
    memset(back[s], 0, 256 * 192 * sizeof(uint16_t));
    present_all[s] = true;
    deferred[s] = false;
}

bool gfx_compose(int s, bool on)
{
    if (back[s] == NULL)
        return false;
    uint16_t *px = on ? back[s] : NULL;
    if (screens[s].px != px)
    {
        screens[s].px = px;
        if (!deferred[s]) screens[s].dx0 = screens[s].dx1 = 0;
        if (on) deferred[s] = false;
        if (cur[s] == &screens[s])
            utext_redirect(s, px);
    }
    return true;
}

#ifdef MUSIC_UI_TEST
// tests/test_ui.c: before every drawing primitive, and before the copy.
void ui_test_draw(int s);
void ui_test_present(int s, const uint16_t *px, int x0, int y0, int x1, int y1);
#endif

bool gfx_defer(int s)
{
    gfx_surface_t *d = &screens[s];
    if (!d->px || (!present_all[s] && d->dx1 <= d->dx0)) return false;
    deferred[s] = true;
    gfx_compose(s, false);
    return true;
}

bool gfx_present(int s)
{
    gfx_surface_t *d = &screens[s];
    if (d->px == NULL)
        return false;
    int x0 = d->dx0, y0 = d->dy0, x1 = d->dx1, y1 = d->dy1;
    d->dx0 = d->dx1 = 0;
    if (present_all[s])
    {
        present_all[s] = false;
        x0 = y0 = 0;
        x1 = 256;
        y1 = 192;
    }
    if (x1 <= x0 || y1 <= y0)
        return false;
#ifdef MUSIC_UI_TEST
    ui_test_present(s, d->px, x0, y0, x1, y1);
#endif
    // Top down, like the LCD: a copy that starts behind the beam stays
    // behind it. No DMA: it would hold off the audio IRQ for the whole copy
    // and read main RAM behind the data cache.
    uint16_t *lcd = utext_own(s);
    if (x1 - x0 == 256)
        memcpy(lcd + y0 * 256, d->px + y0 * 256, (size_t)(y1 - y0) * 512);
    else
        for (int y = y0; y < y1; y++)
            memcpy(lcd + y * 256 + x0, d->px + y * 256 + x0, (size_t)(x1 - x0) * 2);
    return true;
}

void gfx_clip(int x, int y, int w, int h)
{
    gfx_clip_rect.x0 = x < 0 ? 0 : x;
    gfx_clip_rect.y0 = y < 0 ? 0 : y;
    gfx_clip_rect.x1 = x + w > 256 ? 256 : x + w;
    gfx_clip_rect.y1 = y + h > 192 ? 192 : y + h;
    utext_clip(gfx_clip_rect.x0, gfx_clip_rect.y0, gfx_clip_rect.x1, gfx_clip_rect.y1);
}

void gfx_noclip(void)
{
    gfx_clip(0, 0, 256, 192);
}

// Cuts a rectangle to the clip rectangle; false if nothing is left.
static bool cut(int *x, int *y, int *w, int *h)
{
    const gfx_clip_t *c = &gfx_clip_rect;
    if (*x < c->x0) { *w -= c->x0 - *x; *x = c->x0; }
    if (*y < c->y0) { *h -= c->y0 - *y; *y = c->y0; }
    if (*x + *w > c->x1) *w = c->x1 - *x;
    if (*y + *h > c->y1) *h = c->y1 - *y;
    return *w > 0 && *h > 0;
}

void gfx_dirty(int s, int x, int y, int w, int h)
{
#ifdef MUSIC_UI_TEST
    ui_test_draw(s);
#endif
    if (!cut(&x, &y, &w, &h))
        return;
    gfx_surface_t *d = cur[s];
    if (d->dx1 <= d->dx0)
    {
        d->dx0 = x;
        d->dy0 = y;
        d->dx1 = x + w;
        d->dy1 = y + h;
        return;
    }
    if (x < d->dx0) d->dx0 = x;
    if (y < d->dy0) d->dy0 = y;
    if (x + w > d->dx1) d->dx1 = x + w;
    if (y + h > d->dy1) d->dy1 = y + h;
}

bool gfx_take_dirty(gfx_surface_t *surf, int *x0, int *y0, int *x1, int *y1)
{
    if (surf->dx1 <= surf->dx0)
        return false;
    *x0 = surf->dx0;
    *y0 = surf->dy0;
    *x1 = surf->dx1;
    *y1 = surf->dy1;
    surf->dx0 = surf->dx1 = 0;
    return true;
}

void rect(int s, int x, int y, int w, int h, uint16_t c)
{
    if (!cut(&x, &y, &w, &h))
        return;
    gfx_dirty(s, x, y, w, h);
    uint16_t *fb = utext_fb(s);
    // Both LCD bitmaps accept halfword and word writes. Larger areas
    // benefit from grouped aligned stores. Keep small lines inexpensive.
    uint32_t pair = c | ((uint32_t)c << 16);
    if (w == 256) { w *= h; h = 1; }
    for (int j = 0; j < h; j++)
    {
        uint16_t *p = fb + (y + j) * 256 + x;
        int n = w;
        if (n >= 8)
        {
            if ((uintptr_t)p & 2) { *p++ = c; n--; }
            typedef uint32_t word_t __attribute__((may_alias));
            while (n >= 8)
            {
                word_t *d = (word_t *)p;
                d[0] = pair;
                d[1] = pair;
                d[2] = pair;
                d[3] = pair;
                p += 8;
                n -= 8;
            }
        }
        while (n-- > 0) *p++ = c;
    }
}

void rrect(int s, int x, int y, int w, int h, uint16_t c)
{
    rect(s, x + 2, y, w - 4, 1, c);
    rect(s, x + 1, y + 1, w - 2, 1, c);
    rect(s, x, y + 2, w, h - 4, c);
    rect(s, x + 1, y + h - 2, w - 2, 1, c);
    rect(s, x + 2, y + h - 1, w - 4, 1, c);
}

void gfx_set_chrome(int s, const uint16_t *px)
{
    cur[s]->chrome = px;
}

const uint16_t *gfx_chrome(int s)
{
    return cur[s]->chrome;
}

void fill(int s, int x, int y, int w, int h, uint16_t flat)
{
    const uint16_t *ch = cur[s]->chrome;
    if (ch == NULL)
    {
        rect(s, x, y, w, h, flat);
        return;
    }
    if (!cut(&x, &y, &w, &h))
        return;
    gfx_dirty(s, x, y, w, h);
    uint16_t *fb = utext_fb(s);
    if (w == 256) { w *= h; h = 1; }
    for (int j = 0; j < h; j++)
        memcpy(fb + (y + j) * 256 + x, ch + (y + j) * 256 + x, w * 2);
}

void gfx_use_images(bool on)
{
    images = on;
}

void blit_cols(int s, const skin_img_t *im, int dx, int dy, int c0, int cw)
{
    const gfx_clip_t *c = &gfx_clip_rect;
    gfx_dirty(s, dx, dy, cw, im->h);
    uint16_t *fb = utext_fb(s);
    for (int j = 0; j < im->h; j++)
    {
        int y = dy + j;
        if (y < c->y0 || y >= c->y1)
            continue;
        const uint16_t *src = im->px + j * im->w + c0;
        const uint8_t *al = im->alpha ? im->alpha + j * im->w + c0 : NULL;
        uint16_t *d = fb + y * 256;
        for (int i = 0; i < cw; i++)
        {
            int x = dx + i;
            if (x < c->x0 || x >= c->x1)
                continue;
            if (al == NULL || al[i] == 255)
                d[x] = src[i];
            else if (al[i])
                d[x] = blend(d[x], src[i], al[i]);
        }
    }
}

bool put(int s, const char *name, int x, int y)
{
    if (!images)
        return false;
    const skin_img_t *im = skin_get(name);
    if (im == NULL)
        return false;
    if (x == AT_OWN)
    {
        x = im->x;
        y = im->y;
    }
    blit_cols(s, im, x, y, 0, im->w);
    return true;
}

bool put_bar(int s, const char *name, int x, int y, int w)
{
    if (!images)
        return false;
    const skin_img_t *im = skin_get(name);
    if (im == NULL)
        return false;
    if (w > im->w)
        w = im->w;
    if (w <= 0)
        return true;
    int cap = im->h / 2 + 1;
    if (w <= cap)
        blit_cols(s, im, x, y, im->w - w, w);
    else
    {
        blit_cols(s, im, x, y, 0, w - cap);
        blit_cols(s, im, x + w - cap, y, im->w - cap, cap);
    }
    return true;
}

bool put_wide(int s, const char *name, int x, int y, int w)
{
    if (!images)
        return false;
    const skin_img_t *im = skin_get(name);
    if (im == NULL)
        return false;
    if (w <= im->w)
        return put_bar(s, name, x, y, w);
    int half = im->w / 2;
    blit_cols(s, im, x, y, 0, half);
    for (int i = half; i < half + w - im->w; i++)
        blit_cols(s, im, x + i, y, half, 1);
    blit_cols(s, im, x + w - (im->w - half), y, half, im->w - half);
    return true;
}

void gfx_text(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, uint16_t shadow)
{
    int tw = utext_width_font(font, t);
    if (align == CENTER && tw < w)
        x += (w - tw) / 2;
    else if (align == RIGHT && tw < w)
        x += w - tw;
    // Every pixel utext_draw can touch: the glyph cells start utext_rise()
    // rows above y, the shadow is one row lower, and the last glyph may be
    // wider than its advance. A composed screen shows only this rectangle.
    int top = y - utext_rise(font), rows = utext_height(font) + 1;
    if (top > y - 4) { rows += top - (y - 4); top = y - 4; }
    if (rows < utext_height(font) + 8) rows = utext_height(font) + 8;
    gfx_dirty(s, x, top, tw + 15 < w ? tw + 15 : w, rows);
    if (shadow)
        utext_draw(s, font, x, y + 1, w, t, shadow);
    utext_draw(s, font, x, y, w, t, c);
}

uint32_t hs(uint32_t h, const char *s)
{
    while (s && *s)
        h = (h ^ (uint8_t)*s++) * 16777619u;
    return h * 16777619u;
}

uint32_t hi(uint32_t h, uint32_t v)
{
    for (int i = 0; i < 4; i++, v >>= 8)
        h = (h ^ (v & 0xFF)) * 16777619u;
    return h;
}

bool changed(int s, int region, uint32_t key)
{
    gfx_surface_t *d = cur[s];
    if (d->valid[region] && d->key[region] == key)
        return false;
    d->valid[region] = true;
    d->key[region] = key;
    return true;
}

void invalidate(int s)
{
    memset(cur[s]->valid, 0, sizeof(cur[s]->valid));
    if (cur[s] == &screens[s])
        present_all[s] = true;
}

bool region_ok(int s, int region)
{
    return cur[s]->valid[region];
}

void region_set(int s, int region, bool ok)
{
    cur[s]->valid[region] = ok;
}

void fmt_time(char *out, size_t len, uint32_t ms)
{
    uint32_t s = ms / 1000;
    if (s >= 3600)
        snprintf(out, len, "%lu:%02lu:%02lu", (unsigned long)(s / 3600),
                 (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else
        snprintf(out, len, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}
