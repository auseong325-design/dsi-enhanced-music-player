// Dots for the screen of the lying telephone. The game asks for thirty of
// these pictures a second beside the music: rows go in pairs of dots.
#include "lie_lcd.h"
#include "gen/lie.h"
#include "../pocket/gen/art.h"
#include "../arm9/source/app.h"
#include "../arm9/source/utext.h"

enum { ROWS = SMALL_TALL + 16, ALL = LIE_ROW * ROWS + LIE_SMALL * LIE_SMALL };      // below the picture a line for titles that go round
static uint16_t *block, *px, *small;
static const uint8_t *dots;
static int wide_;                           // dots across just now
const uint16_t *lie_pix;
unsigned lie_count;

bool lie_lcd_open(const uint8_t *art)
{
    if (!block) block = big_alloc(ALL * 2);
    if (block) memset(block, 0, ALL * 2);
    lie_pix = px = block;
    small = block ? block + LIE_ROW * ROWS : NULL;
    dots = art;
    return block != NULL;
}

void lie_lcd_close(void)
{
    free(block);
    block = px = small = NULL;
    lie_pix = NULL;
}

static inline uint16_t dot(uint32_t c) { return (uint16_t)(0x8000 | (c >> 19 & 31) | (c >> 11 & 31) << 5 | (c >> 3 & 31) << 10); }

static void i_fill(int x, int y, int w, int h, uint32_t colour)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > wide_) w = wide_ - x;
    if (y + h > SMALL_TALL) h = SMALL_TALL - y;
    if (w <= 0 || h <= 0) return;
    const uint16_t c = dot(colour);
    const uint32_t two = c | (uint32_t)c << 16;
    uint16_t *row_ = px + y * LIE_ROW + x;
    for (; h--; row_ += LIE_ROW)
    {
        uint16_t *o = row_;
        int n = w;
        if ((uintptr_t)o & 2) { *o++ = c; n--; }
        uint32_t *q = (uint32_t *)o;
        for (; n >= 8; n -= 8) { q[0] = two; q[1] = two; q[2] = two; q[3] = two; q += 4; }
        for (; n >= 2; n -= 2) *q++ = two;
        if (n) *(uint16_t *)q = c;
    }
}

static void i_art(int id, int x, int y, int top, int bottom)
{
    const art_t *a = &pocket_art[id];
    const uint16_t *pal = (const uint16_t *)dots;
    int x0 = x < 0 ? -x : 0, x1 = x + a->w > wide_ ? wide_ - x : a->w, y0 = y < top ? top - y : 0, y1 = y + a->h > bottom ? bottom - y : a->h;
    if (y + y0 < 0) y0 = -y;
    if (y + y1 > SMALL_TALL) y1 = SMALL_TALL - y;
    if (x1 <= x0) return;
    for (int j = y0; j < y1; j++)
    {
        const uint8_t *s = dots + a->at + j * a->w + x0, *const end = s + (x1 - x0);
        uint16_t *o = px + (y + j) * LIE_ROW + x + x0;
        for (; s < end; s++, o++) if (*s) *o = pal[*s] | 0x8000;
    }
}

static int i_wide(const char *t) { return utext_width(t); }

static void i_text(int x, int y, const char *t, uint32_t colour, int align, int room)
{
    const int n = utext_width(t);
    const uint16_t c = dot(colour);
    y++;                                    // the letters of the skin stand a row lower than those of the player
    if (align == INK_MID) x -= n / 2;
    else if (align == INK_RIGHT) x -= n;
    if (x >= 0 && x + (n < room ? n : room) <= wide_) { utext_draw(UTEXT_OFFSCREEN, FONT_12, x, y, room, t, c); return; }
    // Over an edge: into the spare line first, then what lies inside.
    uint16_t *line = px + SMALL_TALL * LIE_ROW;
    memset(line, 0, LIE_ROW * 16 * 2);
    utext_draw(UTEXT_OFFSCREEN, FONT_12, x, SMALL_TALL + 1, n + 1, t, c);
    for (int j = 0; j < 14 && y - 1 + j < SMALL_TALL; j++)
        for (int i = x < 0 ? 0 : x; i < wide_; i++)
            if (line[j * LIE_ROW + i]) px[(y - 1 + j) * LIE_ROW + i] = line[j * LIE_ROW + i];
}

bool lie_lcd_draw(const pocket_t *p, bool lying, int beat, bool all)
{
    static const ink_t ink = {i_fill, i_art, i_text, i_wide};
    if (!px) return false;
    wide_ = lying ? SMALL_LYING : SMALL_UP;
    utext_offscreen(px);
    lie_count++;
    return small_draw(p, &ink, language_en, lying, beat, all);
}

void lie_lcd_shrink(bool lying)
{
    // Every dot is the mean of nine. Upright 36 x 48 of 110 x 146, lying 64 x 48 of 195 x 146: a dot is left over at the edges.
    if (!px) return;
    const int w = lying ? 64 : 36;
    for (int y = 0; y < 48; y++)
    {
        const uint16_t *a = px + (y * 3 + 1) * LIE_ROW + 1, *b = a + LIE_ROW, *c = b + LIE_ROW;
        uint16_t *o = small + y * LIE_SMALL;
        for (int x = 0; x < w; x++, a += 3, b += 3, c += 3)
        {
            uint32_t g = 0, rb = 0;
            for (int i = 0; i < 3; i++)
            {
                g += (a[i] & 0x3E0) + (b[i] & 0x3E0) + (c[i] & 0x3E0);
                rb += (a[i] & 0x7C1F) + (b[i] & 0x7C1F) + (c[i] & 0x7C1F);
            }
            // By 9: times 57, over 512, with the two outer colours apart.
            const uint32_t r = (rb & 0x1FF) * 57 >> 9, bl = (rb >> 10) * 57 >> 9;
            o[x] = (uint16_t)(0x8000 | r | (((g >> 5) * 57 >> 9) << 5) | bl << 10);
        }
    }
}

bool lie_lcd_live(void) { return !px || gx_live(LIE_LCD_AT, small, LIE_SMALL * LIE_SMALL * 2); }
