// Skin helpers from ui.h: 12 px UF12 bitmap font (player/arm9/data/font12.bin,
// layout from tools/gen_player_fonts.py), rectangles and hit boxes.
#include <stddef.h>
#include <string.h>

#include "font12_bin.h"
#include "ui.h"

static struct {
    uint32_t count, height;
    const uint8_t *cp, *adv, *bmp;
} font;

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static bool font_ready(void)
{
    if (font.count)
        return true;
    const uint8_t *d = font12_bin;
    if (memcmp(d, "UF12", 4) != 0)
        return false;
    uint32_t count = rd32(d + 4), height = rd32(d + 8);
    uint32_t cp = rd32(d + 12), adv = rd32(d + 16), bmp = rd32(d + 20);
    // Reject a table that would read outside the embedded file.
    if (!count || height == 0 || height > 16 || cp + 2 * count > font12_bin_size ||
        adv + count > font12_bin_size || bmp + 2 * height * count > font12_bin_size)
        return false;
    font.height = height;
    font.cp = d + cp;
    font.adv = d + adv;
    font.bmp = d + bmp;
    font.count = count;
    return true;
}

static int find(uint32_t c)
{
    if (c > 0xFFFF)
        return -1;
    int lo = 0, hi = (int)font.count - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        uint16_t v = rd16(font.cp + 2 * mid);
        if (v == c)
            return mid;
        if (v < c)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

// One UTF-8 character; invalid bytes give U+FFFD.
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

// Most labels are measured and then immediately painted. The immutable
// 12 px font lets the two passes share a 512-byte glyph cache. Comparing
// the full code point keeps colliding Hangul and ASCII characters distinct.
static int glyph(uint32_t c)
{
    static struct { uint16_t cp, index; } cache[128];
    unsigned slot = (c ^ (c >> 7)) & 127;
    if (cache[slot].index && cache[slot].cp == c)
        return cache[slot].index - 1;
    int g = find(c);
    if (g < 0)
        g = find('?');
    if (c <= 0xFFFF && (unsigned)g < 0xFFFF)
    {
        cache[slot].cp = (uint16_t)c;
        cache[slot].index = (uint16_t)(g + 1);
    }
    return g;
}

static int advance(int g)
{
    return g >= 0 ? font.adv[g] : 0;
}

int ui_text_width(const char *s)
{
    if (!s || !font_ready())
        return 0;
    int w = 0;
    while (*s)
        w += advance(glyph(next_cp(&s)));
    return w;
}

int ui_text_fit(const char *s, int w)
{
    if (!s || !font_ready())
        return 0;
    const char *p = s;
    int x = 0;
    while (*p)
    {
        const char *q = p;
        int a = advance(glyph(next_cp(&q)));
        if (x + a > w)
            break;
        x += a;
        p = q;
    }
    return (int)(p - s);
}

static int clip_y0, clip_y1 = UI_H, clip_x0, clip_x1 = UI_W;
void ui_text_clip(int x0, int y0, int x1, int y1)
{
    clip_x0 = x0; clip_y0 = y0; clip_x1 = x1; clip_y1 = y1;
}

static void draw_glyph(uint16_t *fb, int g, int x, int y, int minx, int maxx, uint16_t color)
{
    if (g < 0)
        return;
    const uint8_t *b = font.bmp + 2 * font.height * g;
    for (uint32_t r = 0; r < font.height; r++)
    {
        int yy = y + (int)r;
        if (yy < clip_y0 || yy >= clip_y1)
            continue;
        uint16_t bits = rd16(b + 2 * r);
        if (!bits)
            continue;
        uint16_t *line = fb + yy * UI_W;
        for (int i = 0; i < 16; i++)
        {
            int xx = x + i;
            if ((bits & (0x8000 >> i)) && xx >= minx && xx < maxx)
                line[xx] = color;
        }
    }
}

int ui_text_draw(uint16_t *fb, int x, int y, int max_w, const char *s, uint16_t color)
{
    if (!fb || !s || max_w <= 0 || !font_ready())
        return 0;
    int minx = x < clip_x0 ? clip_x0 : x;
    int maxx = x + max_w > clip_x1 ? clip_x1 : x + max_w;
    bool clipped = s[ui_text_fit(s, max_w)] != 0;
    int dot = glyph('.');
    int ell = clipped ? 2 * advance(dot) : 0;
    int cx = x;
    const char *p = s;
    while (*p)
    {
        int g = glyph(next_cp(&p));
        int a = advance(g);
        if (ell && cx + a > x + max_w - ell)
            break;
        draw_glyph(fb, g, cx, y, minx, maxx, color);
        cx += a;
    }
    if (ell)
    {
        draw_glyph(fb, dot, cx, y, minx, maxx, color);
        cx += advance(dot);
        draw_glyph(fb, dot, cx, y, minx, maxx, color);
        cx += advance(dot);
    }
    // Glyphs are clipped at x + max_w even when the ".." alone is wider.
    return cx - x < max_w ? cx - x : max_w;
}

void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t color)
{
    if (!fb)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    if (w <= 0 || h <= 0)
        return;
    for (int r = 0; r < h; r++)
    {
        uint16_t *line = fb + (y + r) * UI_W + x;
        for (int i = 0; i < w; i++)
            line[i] = color;
    }
}

const ui_hitbox_t ui_default_hitboxes[] = {
    {   0, 0, 32, UI_HEADER_H, UI_CTL_BACK },
    { 160, 0, 32, UI_HEADER_H, UI_CTL_FAVORITE },
    { 192, 0, 32, UI_HEADER_H, UI_CTL_SHUFFLE },
    { 224, 0, 32, UI_HEADER_H, UI_CTL_REPEAT },
    { 0, UI_LIST_Y + 0 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 0 },
    { 0, UI_LIST_Y + 1 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 1 },
    { 0, UI_LIST_Y + 2 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 2 },
    { 0, UI_LIST_Y + 3 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 3 },
    { 0, UI_LIST_Y + 4 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 4 },
    { 0, UI_LIST_Y + 5 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 5 },
    {   0, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_PREV },
    {  51, UI_TRANSPORT_Y, 52, UI_TRANSPORT_H, UI_CTL_PLAY_PAUSE },
    { 103, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_NEXT },
    { 154, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_VOL_DOWN },
    { 205, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_VOL_UP },
};
const int ui_default_hitbox_count = sizeof(ui_default_hitboxes) / sizeof(ui_default_hitboxes[0]);

int ui_hit_boxes(const ui_hitbox_t *boxes, int count, int x, int y)
{
    for (int i = 0; i < count; i++)
    {
        const ui_hitbox_t *b = &boxes[i];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h)
            return b->control;
    }
    return UI_CTL_NONE;
}

int ui_default_hit(const ui_snapshot_t *s, int x, int y)
{
    if (s && s->list_count > UI_ROWS && x >= UI_SCROLLBAR_X && x < UI_W &&
        y >= UI_LIST_Y && y < UI_LIST_Y + UI_LIST_H)
        return UI_CTL_SCROLLBAR;
    return ui_hit_boxes(ui_default_hitboxes, ui_default_hitbox_count, x, y);
}
