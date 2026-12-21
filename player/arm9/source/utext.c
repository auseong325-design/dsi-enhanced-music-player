#include <string.h>

#include <nds.h>

#include "font12_bin.h"
#include "font16_bin.h"
#include "utext.h"

// Font file layouts: tools/gen_player_fonts.py (built in, 1 bit per pixel) and
// tools/gen_aa_font.py (file themes, 2 bits per pixel, anti-aliased).
typedef struct {
    uint32_t count, height;
    const uint8_t *cp, *adv, *bmp;
    bool aa;                // 2 bits per pixel, rows of u32
    int y_shift;            // Rows the glyph cell starts above y
} font_t;

static font_t fonts[2];
static uint16_t *fb[3];             // Top, bottom, off screen
static uint16_t *fb_own[2];         // The screens' own bitmaps (utext_redirect)
static int clip_x0, clip_y0, clip_x1 = 256, clip_y1 = 192;

typedef struct {
    int16_t x, y, w, drawn_w;
    uint16_t color;
    char text[160];
} slot_t;

static slot_t slots[2][UTEXT_SLOTS];

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static bool font_load(font_t *f, const uint8_t *d)
{
    bool aa = memcmp(d, "UFA2", 4) == 0;
    if (!aa && memcmp(d, "UF12", 4) != 0)
        return false;
    f->count = rd32(d + 4);
    f->height = rd32(d + 8);
    f->cp = d + rd32(d + 12);
    f->adv = d + rd32(d + 16);
    f->bmp = d + rd32(d + 20);
    f->aa = aa;
    f->y_shift = aa ? (int32_t)rd32(d + 24) : 0;
    return true;
}

bool utext_set_font(int font, const uint8_t *data)
{
    if (data && font_load(&fonts[font], data))
        return true;
    font_load(&fonts[font], font == FONT_12 ? font12_bin : font16_bin);
    return data == NULL;
}

void utext_init(int top_bg, int bottom_bg)
{
    font_load(&fonts[FONT_12], font12_bin);
    font_load(&fonts[FONT_16], font16_bin);
    fb[0] = fb_own[0] = bgGetGfxPtr(top_bg);
    fb[1] = fb_own[1] = bgGetGfxPtr(bottom_bg);
    utext_clear(0);
    utext_clear(1);
}

void utext_offscreen(uint16_t *buf)
{
    fb[UTEXT_OFFSCREEN] = buf;
}

void utext_redirect(int screen, uint16_t *buf)
{
    fb[screen] = buf ? buf : fb_own[screen];
}

void utext_clip(int x0, int y0, int x1, int y1)
{
    clip_x0 = x0 < 0 ? 0 : x0;
    clip_y0 = y0 < 0 ? 0 : y0;
    clip_x1 = x1 > 256 ? 256 : x1;
    clip_y1 = y1 > 192 ? 192 : y1;
}

uint16_t *utext_fb(int screen)
{
    return fb[screen];
}

uint16_t *utext_own(int screen)
{
    return fb_own[screen];
}

void utext_forget(int screen)
{
    memset(slots[screen], 0, sizeof(slots[screen]));
}

void utext_clear(int screen)
{
    uint32_t *p = (uint32_t *)fb[screen];
    for (int i = 0; i < 256 * 192 / 2; i++)
        p[i] = 0;
    memset(slots[screen], 0, sizeof(slots[screen]));
}

// Glyph index for a code point, or -1.
static int find(const font_t *f, uint32_t cp)
{
    if (cp > 0xFFFF || f->count == 0)
        return -1;
    int lo = 0, hi = (int)f->count - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        uint16_t v = rd16(f->cp + 2 * mid);
        if (v == cp)
            return mid;
        if (v < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

// Decodes one UTF-8 character; advances *s. Invalid bytes give U+FFFD.
static uint32_t next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && extra == 0)
        c = 0xFFFD;
    else if (extra)
    {
        c &= 0x3F >> extra;
        for (int i = 0; i < extra; i++)
        {
            if ((*p & 0xC0) != 0x80)
            {
                c = 0xFFFD;
                break;
            }
            c = (c << 6) | (*p++ & 0x3F);
        }
    }
    *s = (const char *)p;
    return c;
}

static int glyph_for(const font_t *f, uint32_t cp)
{
    int g = find(f, cp);
    return g >= 0 ? g : find(f, '?');
}

static int advance(const font_t *f, int g)
{
    return g >= 0 ? f->adv[g] : 0;
}

int utext_width_font(int font, const char *s)
{
    const font_t *f = &fonts[font];
    int w = 0;
    while (*s)
        w += advance(f, glyph_for(f, next_cp(&s)));
    return w;
}

int utext_width(const char *s)
{
    return utext_width_font(FONT_12, s);
}

int utext_height(int font)
{
    return (int)fonts[font].height;
}

int utext_rise(int font)
{
    return fonts[font].y_shift;
}

int utext_fit(int font, const char *s, int w)
{
    const font_t *f = &fonts[font];
    const char *p = s;
    int x = 0;
    while (*p)
    {
        const char *q = p;
        int a = advance(f, glyph_for(f, next_cp(&q)));
        if (x + a > w)
            break;
        x += a;
        p = q;
    }
    return (int)(p - s);
}

static void fill(int screen, int x, int y, int w, int h)
{
    if (w <= 0)
        return;
    for (int r = 0; r < h && y + r < 192; r++)
    {
        uint16_t *line = fb[screen] + (y + r) * 256;
        for (int i = x; i < x + w && i < 256; i++)
            line[i] = 0;
    }
}

// d blended toward s by k/32 (BGR555).
static inline uint16_t blend(uint16_t d, uint16_t s, uint32_t k)
{
    uint32_t rb = ((s & 0x7C1F) * k + (d & 0x7C1F) * (32 - k)) >> 5;
    uint32_t g = ((s & 0x03E0) * k + (d & 0x03E0) * (32 - k)) >> 5;
    return 0x8000 | (rb & 0x7C1F) | (g & 0x03E0);
}

// Anti-aliased glyph: coverage 1..3 blends with what is there. On a
// transparent pixel (text layer over the console) only strong coverage
// draws.
static void draw_glyph_aa(int screen, const font_t *f, int g, int x, int y, int minx, int maxx, int miny, int maxy,
                          uint16_t color)
{
    const uint32_t *b = (const uint32_t *)(f->bmp + 4 * f->height * g);
    y -= f->y_shift;
    for (uint32_t r = 0; r < f->height; r++)
    {
        int yy = y + (int)r;
        uint32_t bits = b[r];
        if (bits == 0 || yy < miny || yy >= maxy)
            continue;
        uint16_t *line = fb[screen] + yy * 256;
        for (int i = 0; i < 16 && x + i < maxx; i++, bits <<= 2)
        {
            uint32_t lvl = bits >> 30;
            if (lvl == 0 || x + i < minx)
                continue;
            uint16_t *p = &line[x + i];
            if (lvl == 3)
                *p = color;
            else if (*p & 0x8000)
                *p = blend(*p, color, lvl == 2 ? 22 : 11);
            else if (lvl == 2)
                *p = color;
        }
    }
}

static void draw_glyph(int screen, const font_t *f, int g, int x, int y, int maxx, uint16_t color)
{
    // The clip rectangle (utext_clip) applies to the screens.
    bool clip = screen != UTEXT_OFFSCREEN;
    int minx = clip ? clip_x0 : 0, miny = clip ? clip_y0 : 0, maxy = clip ? clip_y1 : 192;
    if (clip && maxx > clip_x1)
        maxx = clip_x1;
    if (f->aa)
    {
        draw_glyph_aa(screen, f, g, x, y, minx, maxx, miny, maxy, color);
        return;
    }
    const uint8_t *b = f->bmp + 2 * f->height * g;
    for (uint32_t r = 0; r < f->height; r++)
    {
        int yy = y + (int)r;
        if (yy < miny || yy >= maxy)
            continue;
        uint16_t bits = rd16(b + 2 * r);
        if (bits == 0)
            continue;
        uint16_t *line = fb[screen] + yy * 256;
        for (int i = 0; i < 16 && x + i < maxx; i++)
        {
            if ((bits & (0x8000 >> i)) && x + i >= minx)
                line[x + i] = color;
        }
    }
}

int utext_draw(int screen, int font, int x, int y, int w, const char *s, uint16_t color)
{
    const font_t *f = &fonts[font];
    if (f->count == 0)
        return 0;
    int maxx = x + w > 256 ? 256 : x + w;
    int total = utext_width_font(font, s);
    int dot = glyph_for(f, '.');
    int ell = total > w ? 2 * advance(f, dot) : 0;   // ".." marks cut text
    int cx = x;
    const char *p = s;
    while (*p)
    {
        int g = glyph_for(f, next_cp(&p));
        int a = advance(f, g);
        if (ell && cx + a > x + w - ell)
            break;
        draw_glyph(screen, f, g, cx, y, maxx, color);
        cx += a;
    }
    if (ell)
    {
        draw_glyph(screen, f, dot, cx, y, maxx, color);
        cx += advance(f, dot);
        draw_glyph(screen, f, dot, cx, y, maxx, color);
        cx += advance(f, dot);
    }
    return cx - x;
}

void utext_line(int screen, int slot, int x, int y, int w, const char *s, uint16_t color)
{
    slot_t *sl = &slots[screen][slot];
    if (sl->x == x && sl->y == y && sl->w == w && sl->color == color &&
        strncmp(sl->text, s, sizeof(sl->text) - 1) == 0 && (sl->text[0] || !s[0]))
        return;

    const font_t *f = &fonts[FONT_12];
    fill(screen, sl->x, sl->y - f->y_shift, sl->drawn_w, f->height);
    sl->x = x;
    sl->y = y;
    sl->w = w;
    sl->color = color;
    strncpy(sl->text, s, sizeof(sl->text) - 1);
    sl->text[sizeof(sl->text) - 1] = '\0';
    fill(screen, x, y - f->y_shift, w, f->height);
    sl->drawn_w = w;
    utext_draw(screen, FONT_12, x, y, w, s, color);
}
