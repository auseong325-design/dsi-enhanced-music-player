// Reading and writing what the drawer holds: text in the encoding it came
// in, pictures as PNG, and small views of both.
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "../pc_sound.h"
#include "../storage.h"

extern const uint16_t cp949_table[126 * 190];
extern size_t music_inflate_work(void);
extern size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);

// While a PC has the cartridge, its files come from the memory (carry.twl.c).
static uint8_t *read_file(const char *path, size_t limit, size_t *n)
{
    uint8_t *file = pico_usb_file(path, n);
    return file || pico_usb_shut() ? file : store_read_file(path, limit, n);
}

// ---------------------------------------------------------------------------
// Text

static int put_utf8(char *o, uint32_t c)
{
    if (c < 0x80) { o[0] = c; return 1; }
    if (c < 0x800) { o[0] = 0xc0 | c >> 6; o[1] = 0x80 | (c & 63); return 2; }
    if (c < 0x10000) { o[0] = 0xe0 | c >> 12; o[1] = 0x80 | (c >> 6 & 63); o[2] = 0x80 | (c & 63); return 3; }
    o[0] = 0xf0 | c >> 18; o[1] = 0x80 | (c >> 12 & 63); o[2] = 0x80 | (c >> 6 & 63); o[3] = 0x80 | (c & 63);
    return 4;
}

// One character; at least one byte is used. 0xfffd for a broken one.
uint32_t next_char(const char **p, const char *end)
{
    const uint8_t *s = (const uint8_t *)*p;
    int left = (int)(end - *p), n = s[0] < 0x80 ? 1 : s[0] >= 0xf0 ? 4 : s[0] >= 0xe0 ? 3 : s[0] >= 0xc2 ? 2 : 0;
    if (n == 1) { *p += 1; return s[0]; }
    if (!n || n > left) { *p += 1; return 0xfffd; }
    uint32_t c = s[0] & (0x7f >> n);
    for (int i = 1; i < n; i++)
    {
        if ((s[i] & 0xc0) != 0x80) { *p += 1; return 0xfffd; }
        c = c << 6 | (s[i] & 63);
    }
    *p += n;
    return c;
}

static bool is_utf8(const char *s, size_t n)
{
    const char *p = s, *end = s + n;
    while (p < end) if (next_char(&p, end) == 0xfffd) return false;
    return true;
}

char *text_read(const char *path, size_t *size, text_form_t *form)
{
    size_t n;
    *form = (text_form_t){TEXT_UTF8, false};
    uint8_t *raw = read_file(path, TEXT_LIMIT * 2, &n);
    if (!raw) return NULL;
    const uint8_t *s = raw;
    if (n >= 3 && s[0] == 0xef && s[1] == 0xbb && s[2] == 0xbf) { form->encoding = TEXT_BOM; s += 3; n -= 3; }
    else if (n >= 2 && s[0] == 0xff && s[1] == 0xfe) { form->encoding = TEXT_UTF16LE; s += 2; n -= 2; }
    else if (n >= 2 && s[0] == 0xfe && s[1] == 0xff) { form->encoding = TEXT_UTF16BE; s += 2; n -= 2; }
    else if (!is_utf8((const char *)s, n)) form->encoding = TEXT_CP949;
    char *out = malloc(TEXT_LIMIT + 8);
    size_t o = 0, breaks = 0, pairs = 0;
    bool ok = out != NULL;
    for (size_t i = 0; ok && i < n;)
    {
        if (!(i & 2047)) pump();
        uint32_t c;
        if (form->encoding <= TEXT_BOM)
        {
            const char *p = (const char *)s + i;
            c = next_char(&p, (const char *)s + n);
            i = p - (const char *)s;
            if (c == 0xfffd && form->encoding == TEXT_BOM) ok = false;
        }
        else if (form->encoding == TEXT_CP949)
        {
            c = s[i++];
            if (c >= 0x80)
            {
                unsigned lead = c - 0x81, trail = i < n ? s[i] - 0x41u : 999;
                c = lead < 126 && trail < 190 ? cp949_table[lead * 190 + trail] : 0;
                if (!c) ok = false;         // not Korean text: do not touch it
                i++;
            }
        }
        else
        {
            if (i + 1 >= n) { ok = false; break; }
            const int hi_ = form->encoding == TEXT_UTF16BE ? 0 : 1;
            c = s[i + hi_] << 8 | s[i + 1 - hi_];
            i += 2;
            if (c >= 0xd800 && c < 0xdc00 && i + 1 < n)
            {
                uint32_t low = s[i + hi_] << 8 | s[i + 1 - hi_];
                if (low < 0xdc00 || low > 0xdfff) { ok = false; break; }
                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                i += 2;
            }
        }
        if (!c) ok = false;
        if (c == '\r') { pairs++; continue; }
        if (c == '\n') breaks++;
        if (o + 5 > TEXT_LIMIT) { errno = EFBIG; ok = false; break; }
        o += put_utf8(out + o, c);
    }
    free(raw);
    // Mixed line ends could not be written back the same way.
    if (pairs && pairs != breaks) ok = false;
    if (!ok) { free(out); return NULL; }
    form->crlf = pairs > 0;
    out[o] = 0;
    *size = o;
    return out;
}

static uint16_t *korean_table(void)
{
    uint16_t *t = calloc(65536, 2);
    if (!t) return NULL;
    for (unsigned i = 0; i < 126 * 190; i++)
        if (cp949_table[i]) t[cp949_table[i]] = (0x81 + i / 190) << 8 | (0x41 + i % 190);
    return t;
}

bool text_write(const char *path, const char *text, size_t n, text_form_t *form)
{
    const char *p = text, *end = text + n;
    uint16_t *korean = NULL;
    if (form->encoding == TEXT_CP949)
    {
        korean = korean_table();
        if (!korean) { errno = ENOMEM; return false; }
        for (; p < end;)
        {
            uint32_t c = next_char(&p, end);
            if (c >= 0x80 && (c > 0xffff || !korean[c]))
            {
                // A letter the old encoding does not have: UTF-8 with its mark.
                form->encoding = TEXT_BOM;
                break;
            }
        }
        p = text;
    }
    size_t cap = n * 2 + 1024, o = 0;
    uint8_t *out = malloc(cap);
    if (!out) { free(korean); errno = ENOMEM; return false; }
    if (form->encoding == TEXT_BOM) { memcpy(out, "\xef\xbb\xbf", 3); o = 3; }
    if (form->encoding == TEXT_UTF16LE) { memcpy(out, "\xff\xfe", 2); o = 2; }
    if (form->encoding == TEXT_UTF16BE) { memcpy(out, "\xfe\xff", 2); o = 2; }
    while (p < end)
    {
        if (((p - text) & 2047) < 3) pump();
        uint32_t c = next_char(&p, end);
        for (int cr = c == '\n' && form->crlf; cr >= 0; cr--)
        {
            uint32_t u = cr ? '\r' : c;
            if (o + 8 > cap)
            {
                uint8_t *more = realloc(out, cap += cap / 2);
                if (!more) { free(out); free(korean); errno = ENOMEM; return false; }
                out = more;
            }
            if (form->encoding <= TEXT_BOM) o += put_utf8((char *)out + o, u);
            else if (form->encoding == TEXT_CP949)
            {
                uint16_t k = u < 0x80 ? u : korean[u];
                if (k > 255) out[o++] = k >> 8;
                out[o++] = k;
            }
            else
            {
                uint16_t w[2] = {u, 0};
                int count = 1;
                if (u > 0xffff) { w[0] = 0xd800 + ((u - 0x10000) >> 10); w[1] = 0xdc00 + ((u - 0x10000) & 1023); count = 2; }
                for (int i = 0; i < count; i++)
                {
                    bool big = form->encoding == TEXT_UTF16BE;
                    out[o++] = big ? w[i] >> 8 : w[i];
                    out[o++] = big ? w[i] : w[i] >> 8;
                }
            }
        }
    }
    free(korean);
    bool ok = store_replace(path, out, o);
    free(out);
    return ok;
}

// ---------------------------------------------------------------------------
// Pictures

static bool to_file(void *ctx, const void *data, size_t n) { return store_append(ctx, data, n); }
typedef struct { pack_t *pack; const png_page_t *page; } png_job_t;
static bool write_png(store_stream_t *s, const void *context)
{
    const png_job_t *j = context;
    return png_write(j->pack, j->page, to_file, s, pump);
}

typedef struct { uint8_t *data; size_t n, cap; } bytes_t;
static bool to_memory(void *ctx, const void *data, size_t n)
{
    bytes_t *b = ctx;
    if (b->n + n > b->cap)
    {
        size_t cap = b->cap ? b->cap * 2 : 32768;
        while (cap < b->n + n) cap *= 2;
        uint8_t *more = realloc(b->data, cap);
        if (!more) return false;
        b->data = more;
        b->cap = cap;
    }
    memcpy(b->data + b->n, data, n);
    b->n += n;
    return true;
}

// path NULL: into memory.
static bool put_png(const char *path, bytes_t *b, png_page_t *page)
{
    pack_t *pack = malloc(sizeof(*pack));
    uint16_t *small = malloc(THUMB_W * THUMB_H * 2);
    if (!pack || !small) { free(pack); free(small); errno = ENOMEM; return false; }
    png_thumb(page->px, page->w, page->h, small);
    page->thumb = small;
    png_job_t j = {pack, page};
    bool ok = path ? store_replace_generated(path, write_png, &j) : png_write(pack, page, to_memory, b, pump);
    page->thumb = NULL;
    free(small);
    free(pack);
    return ok;
}

bool drawing_write(const char *path, png_page_t *page) { return put_png(path, NULL, page); }

void *drawing_pack(png_page_t *page, size_t head, size_t *n)
{
    bytes_t b = {calloc(1, 32768), head, 32768};
    if (!b.data || head > b.cap || !put_png(NULL, &b, page)) { free(b.data); return NULL; }
    *n = b.n;
    return b.data;
}

// file is used as working space.
bool drawing_unpack(uint8_t *file, size_t n, drawing_t *p, bool layers)
{
    memset(p, 0, sizeof(*p));
    uint8_t *raw = NULL;
    png_info_t info;
    void *work = NULL;
    bool ok = png_info(file, n, &info) && info.w <= 1024 && info.h <= 1024 && info.w * info.h <= 512 * 384;
    if (ok && layers && !info.layers) ok = false;
    const size_t packed = ok ? png_read_trail(file, n, &info, NULL, NULL, NULL, 0) : 0;
    if (ok)
    {
        int count = layers ? info.layers : 1;
        p->px = big_alloc((size_t)info.w * info.h * 2 * count);
        work = calloc(1, music_inflate_work());
        // The caller must know: opened without its layers and its history, a
        // picture would lose them when it is saved.
        if (ok && layers && packed) p->trail = big_alloc(TRAIL_ROOM);
        ok = p->px && work && (p->trail || !layers || !packed);
        if (!ok) errno = ENOMEM;
        if (ok && layers)
        {
            ok = png_read_layers(file, n, &info, music_inflate, work, p->px);
            if (ok && packed)
            {
                memset(work, 0, music_inflate_work());
                p->trail_bytes = png_read_trail(file, n, &info, music_inflate, work, p->trail, TRAIL_ROOM);
                if (!p->trail_bytes) { free(p->trail); p->trail = NULL; }
            }
        }
        else if (ok)
        {
            raw = big_alloc(png_raw_bytes(&info));
            ok = raw && png_read(file, n, &info, music_inflate, work, raw, p->px);
        }
    }
    free(raw);
    free(work);
    if (!ok) { drawing_free(p); return false; }
    if (!layers) p->trail_bytes = packed;
    p->w = info.w; p->h = info.h;
    p->layers = layers ? info.layers : 0;
    p->active = info.active;
    p->paper = info.paper;
    p->mark = info.mark;
    return true;
}

bool drawing_read(const char *path, drawing_t *p, bool layers)
{
    size_t n;
    uint8_t *file = read_file(path, 1536 * 1024, &n);
    memset(p, 0, sizeof(*p));
    if (!file) return false;
    bool ok = drawing_unpack(file, n, p, layers);
    free(file);
    return ok;
}

void drawing_free(drawing_t *p) { free(p->px); free(p->trail); p->px = NULL; p->trail = NULL; }

void shrink(const uint16_t *src, int w, int h, uint16_t *dst, int dw, int dh, uint16_t back)
{
    for (int j = 0; j < dh; j++)
    {
        int y0 = j * h / dh, y1 = (j + 1) * h / dh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int i = 0; i < dw; i++)
        {
            int x0 = i * w / dw, x1 = (i + 1) * w / dw, r = 0, g = 0, b = 0, n = 0;
            if (x1 <= x0) x1 = x0 + 1;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++, n++)
                {
                    uint16_t c = src[y * w + x];
                    if (!(c & 0x8000)) c = back;
                    r += c & 31; g += c >> 5 & 31; b += c >> 10 & 31;
                }
            dst[j * dw + i] = 0x8000 | (b * 2 + n) / (n * 2) << 10 | (g * 2 + n) / (n * 2) << 5 | (r * 2 + n) / (n * 2);
        }
        if (!(j & 7)) pump();
    }
}

// ---------------------------------------------------------------------------
// A sticky note as it is seen on a page: 96 x 72.

void sticky_paper(uint16_t *px, int w, int h, int color, int fold)
{
    const uint16_t c = note_colors[color % 5], low = shade(c, -4), line = shade(c, -9);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            uint16_t p = c;
            if (y < h / 9) p = shade(c, -1);                    // the gummed strip
            if (x == w - 1 || y == h - 1) p = low;
            int d = (w - 1 - x) + (h - 1 - y);                  // the corner that comes off
            if (d < fold) p = 0;
            else if (x >= w - fold && y >= h - fold)
                p = d == fold ? line : x == w - fold || y == h - fold ? low : shade(c, 12);
            px[y * w + x] = p;
        }
}

static uint16_t strip[256 * 16];

uint16_t *text_pixels(const char *text, int font, uint16_t color, int *w, int *h)
{
    int width = utext_width_font(font, text);
    if (width < 1) return NULL;
    if (width > 254) width = 254;
    uint16_t *px = malloc(width * 16 * 2);
    if (!px) return NULL;
    memset(strip, 0, sizeof(strip));
    utext_clip(0, 0, 256, 16);
    utext_offscreen(strip);
    utext_draw(UTEXT_OFFSCREEN, font, 0, font == FONT_16 ? 0 : 2, 255, text, color);
    gfx_noclip();
    for (int y = 0; y < 16; y++) memcpy(px + y * width, strip + y * 256, width * 2);
    *w = width;
    *h = 16;
    return px;
}

void sticky_text(uint16_t *px, int w, int h, const char *text)
{
    const uint16_t ink = RGB(56, 44, 36);
    const char *t = text;
    utext_clip(0, 0, 256, 16);
    for (int row = 0; row < (h - 8) / 13 && *t; row++)
    {
        char line[96];
        int n = (int)strcspn(t, "\n");
        if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;
        memcpy(line, t, n);
        line[n] = 0;
        int fit = utext_fit(FONT_12, line, w - 10 - (row == (h - 8) / 13 - 1 ? 10 : 0));
        if (fit < 1) fit = n;
        if (fit < n && (uint8_t)line[fit] < 0x80 && line[fit] != ' ')
        {
            // A Latin word is not torn apart; Hangul may break anywhere.
            int k = fit;
            while (k > 0 && line[k - 1] != ' ' && (uint8_t)line[k - 1] < 0x80) k--;
            if (k > 0) fit = k;
        }
        line[fit] = 0;
        memset(strip, 0, sizeof(strip));
        utext_offscreen(strip);
        utext_draw(UTEXT_OFFSCREEN, FONT_12, 0, 2, 255, line, ink);
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < w - 6; x++)
            {
                int at = (6 + row * 13 + y - 2) * w + 5 + x;
                if ((strip[y * 256 + x] & 0x8000) && at < w * h && px[at]) px[at] = strip[y * 256 + x];
            }
        t += fit;
        while (*t == ' ') t++;
        if (*t == '\n') t++;
    }
    gfx_noclip();
}

void sticky_small(const uint16_t *big, int w, int h, int color, uint16_t *px)
{
    static uint16_t small[STICKY_W * STICKY_H];
    const uint16_t paper = note_colors[color % 5];
    shrink(big, w, h, small, STICKY_W, STICKY_H, paper);
    sticky_paper(px, STICKY_W, STICKY_H, color, 13);
    for (int i = 0; i < STICKY_W * STICKY_H; i++)
    {
        // Lines get half their width here: give them their weight back.
        int d = abs((small[i] & 31) - (paper & 31)) + abs((small[i] >> 5 & 31) - (paper >> 5 & 31)) +
                abs((small[i] >> 10 & 31) - (paper >> 10 & 31));
        if (px[i] && d > 3) px[i] = blend(small[i], RGB(40, 32, 30), 48);
    }
}

bool sticky_read(const char *path, int color, uint16_t *px)
{
    if (pico_usb_small(path, px)) return true;
    const char *dot = strrchr(path, '.');
    if (dot && !strcasecmp(dot, ".png"))
    {
        drawing_t p;
        if (!drawing_read(path, &p, false)) return false;
        sticky_small(p.px, p.w, p.h, color, px);
        drawing_free(&p);
        return true;
    }
    size_t n;
    text_form_t form;
    char *t = text_read(path, &n, &form);
    if (!t) return false;
    sticky_paper(px, STICKY_W, STICKY_H, color, 13);
    sticky_text(px, STICKY_W, STICKY_H, t);
    free(t);
    return true;
}

// ---------------------------------------------------------------------------
// Canvas on a screen: the part from (vx, vy), each pixel zoom x zoom. Clear
// pixels of a page without paper get a pale check, so that white shows.

void canvas_view(int s, const canvas_t *c, int vx, int vy, int zoom, int x, int y, int w, int h, uint16_t back)
{
    const gfx_clip_t *k = &gfx_clip_rect;
    int x0 = x < k->x0 ? k->x0 : x, y0 = y < k->y0 ? k->y0 : y, x1 = x + w > k->x1 ? k->x1 : x + w,
        y1 = y + h > k->y1 ? k->y1 : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    gfx_dirty(s, x0, y0, x1 - x0, y1 - y0);
    uint16_t *fb = utext_fb(s);
    for (int j = y0; j < y1; j++)
    {
        const int sy = vy + (j - y) / zoom;
        uint16_t *d = fb + j * 256 + x0;
        if (sy < 0 || sy >= c->h) { for (int i = x0; i < x1; i++) *d++ = back; continue; }
        if (zoom > 1 && j > y0 && (j - y) % zoom) { memcpy(d, d - 256, (x1 - x0) * 2); continue; }
        const uint16_t *row = c->flat + sy * c->w;
        int sx = vx + (x0 - x) / zoom, part = (x0 - x) % zoom;
        for (int i = x0; i < x1; i++, d++)
        {
            if ((unsigned)sx >= (unsigned)c->w) *d = back;
            else if (row[sx] & 0x8000) *d = row[sx];
            else *d = (sx ^ sy) & 4 ? CLEAR_A : CLEAR_B;
            if (++part == zoom) { part = 0; sx++; }
        }
    }
}

void canvas_small(int s, const canvas_t *cv, int left, int top, int w, int h, int x0, int y0, int x1, int y1)
{
    int a = x0 * w / cv->w - 1, b = y0 * h / cv->h - 1, c = (x1 * w + cv->w - 1) / cv->w + 1, d = (y1 * h + cv->h - 1) / cv->h + 1;
    if (a < 0) a = 0;
    if (b < 0) b = 0;
    if (c > w) c = w;
    if (d > h) d = h;
    if (c <= a || d <= b) return;
    uint16_t *fb = utext_fb(s);
    gfx_dirty(s, left + a, top + b, c - a, d - b);
    const int sx = cv->w * 256 / w, sy = cv->h * 256 / h;
    const bool whole = w >= cv->w;
    for (int y = b; y < d; y++)
    {
        const uint16_t *r0 = cv->flat + (y * sy >> 8) * cv->w, *r1 = cv->flat + ((y * sy + sy / 2) >> 8) * cv->w;
        uint16_t *out = fb + (top + y) * 256 + left + a;
        for (int x = a; x < c; x++)
        {
            const int i = x * sx >> 8, j = (x * sx + sx / 2) >> 8;
            uint32_t p = r0[i];
            if (!whole)
            {
                const uint32_t q = r0[j], r = r1[i], t = r1[j];
                if (p & q & r & t & 0x8000)
                {
                    uint32_t rb = (p & 0x7c1f) + (q & 0x7c1f) + (r & 0x7c1f) + (t & 0x7c1f);
                    uint32_t g = (p & 0x3e0) + (q & 0x3e0) + (r & 0x3e0) + (t & 0x3e0);
                    p = 0x8000 | ((rb >> 2) & 0x7c1f) | ((g >> 2) & 0x3e0);
                }
            }
            *out++ = p & 0x8000 ? p : (x ^ y) & 8 ? CLEAR_A : CLEAR_B;
        }
    }
}
