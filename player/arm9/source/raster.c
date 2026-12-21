// Bounded decoders for simple still formats: PNM, PCX, PSD composite, DDS,
// XBM and XPM. Input is streamed through view_read in small heap chunks and
// every working buffer lives on the heap; the ARM9 stack holds only headers.
#include "picture.h"
#include <stdlib.h>
#include <string.h>

#define MAX_SIDE 4096u
#define MAX_PIXELS 1572864u
#define CHUNK 2048u

typedef struct {
    view_stream_t *s;
    uint8_t *buf;            // CHUNK bytes of input at file offset base
    uint32_t base, fill, at;
    unsigned rows;
    bool bad;
    uint16_t *px;
    unsigned w, h;
    const char *codec;
    uint8_t *row;            // decoder scratch, freed by raster_load
    void *aux;
} dec_t;

static inline uint16_t rgb(unsigned r, unsigned g, unsigned b)
{
    return 0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10);
}

// ---- buffered input ----

static uint32_t rd_tell(const dec_t *d) { return d->base + d->at; }

static void rd_seek(dec_t *d, uint32_t pos)
{
    if (pos >= d->base && pos - d->base <= d->fill) d->at = pos - d->base;
    else { d->base = pos; d->fill = d->at = 0; }
}

static bool rd_refill(dec_t *d)
{
    uint32_t pos = rd_tell(d);
    if (d->bad || pos >= d->s->size) return false;
    uint32_t n = d->s->size - pos;
    if (n > CHUNK) n = CHUNK;
    if (!view_read(d->s, pos, d->buf, n)) { d->bad = true; return false; }
    d->base = pos;
    d->fill = n;
    d->at = 0;
    return true;
}

static inline int rd_byte(dec_t *d)
{
    if (d->at >= d->fill && !rd_refill(d)) return -1;
    return d->buf[d->at++];
}

static bool rd_bytes(dec_t *d, uint8_t *out, uint32_t n)
{
    while (n)
    {
        if (d->at >= d->fill && !rd_refill(d)) return false;
        uint32_t k = d->fill - d->at;
        if (k > n) k = n;
        memcpy(out, d->buf + d->at, k);
        d->at += k;
        out += k;
        n -= k;
    }
    return true;
}

static bool rd_skip(dec_t *d, uint32_t n)
{
    uint32_t pos = rd_tell(d);
    if (n > d->s->size - pos) return false;
    rd_seek(d, pos + n);
    return true;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3]; }
static unsigned be16(const uint8_t *p) { return p[0] << 8 | p[1]; }

// Called once per produced row: services the caller every 16 rows.
static bool rd_rows(dec_t *d, unsigned n)
{
    unsigned before = d->rows;
    d->rows += n;
    if ((before >> 4) != (d->rows >> 4) && d->s->pump) d->s->pump();
    return !d->bad && !view_cancelled();
}

static bool image(dec_t *d, uint32_t w, uint32_t h, const char *codec)
{
    if (!w || !h || w > MAX_SIDE || h > MAX_SIDE || w * h > MAX_PIXELS) return false;
    if (!(d->px = malloc((size_t)w * h * 2))) return false;
    d->w = w;
    d->h = h;
    d->codec = codec;
    return true;
}

static bool scratch(dec_t *d, size_t n)
{
    return (d->row = malloc(n ? n : 1)) != NULL;
}

static inline bool is_space(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// ---- PNM (P1-P6) ----

static bool pnm_skip_comment(dec_t *d)
{
    int c;
    while ((c = rd_byte(d)) >= 0 && c != '\n' && c != '\r');
    return c >= 0;
}

// Header field or ASCII sample. Consumes exactly one terminator, which in a
// binary file is the single whitespace before raster data.
static bool pnm_num(dec_t *d, uint32_t *v, uint32_t max)
{
    int c;
    for (;;)
    {
        c = rd_byte(d);
        if (c == '#') { if (!pnm_skip_comment(d)) return false; continue; }
        if (!is_space(c)) break;
    }
    if (c < '0' || c > '9') return false;
    uint32_t n = 0;
    while (c >= '0' && c <= '9')
    {
        n = n * 10 + (unsigned)(c - '0');
        if (n > max) return false;
        c = rd_byte(d);
    }
    if (c == '#') { if (!pnm_skip_comment(d)) return false; }
    else if (c >= 0 && !is_space(c)) return false;
    *v = n;
    return true;
}

static bool load_pnm(dec_t *d, int type)
{
    static const char *const names[] = {"PBM", "PGM", "PPM"};
    uint32_t w, h, maxval = 1;
    rd_seek(d, 2);
    if (!pnm_num(d, &w, MAX_SIDE) || !pnm_num(d, &h, MAX_SIDE)) return false;
    int kind = (type - 1) % 3;      // 0 bitmap, 1 gray, 2 colour
    bool raw = type >= 4;
    if (kind && (!pnm_num(d, &maxval, 65535) || !maxval)) return false;
    if (!image(d, w, h, names[kind])) return false;
    unsigned chans = kind == 2 ? 3 : 1, bps = maxval > 255 ? 2 : 1;
    uint32_t k = ((255u << 16) + maxval / 2) / maxval;  // sample -> 8 bit, Q16
    uint32_t rowbytes = kind ? w * chans * bps : (w + 7) / 8;
    if (raw && !scratch(d, rowbytes)) return false;
    uint16_t *out = d->px;
    for (uint32_t y = 0; y < h; y++)
    {
        if (raw && !rd_bytes(d, d->row, rowbytes)) return false;
        for (uint32_t x = 0; x < w; x++)
        {
            if (!kind)
            {
                int bit;
                if (raw) bit = d->row[x >> 3] >> (7 - (x & 7)) & 1;
                else
                {
                    int c;
                    do {
                        c = rd_byte(d);
                        if (c == '#' && !pnm_skip_comment(d)) return false;
                    } while (is_space(c) || c == '#');
                    if (c != '0' && c != '1') return false;
                    bit = c - '0';
                }
                *out++ = bit ? 0x8000 : 0xFFFF;
                continue;
            }
            unsigned v[3];
            for (unsigned c = 0; c < chans; c++)
            {
                uint32_t s;
                if (raw)
                {
                    const uint8_t *p = d->row + (x * chans + c) * bps;
                    s = bps == 2 ? (uint32_t)p[0] << 8 | p[1] : p[0];
                }
                else if (!pnm_num(d, &s, 65535)) return false;
                if (s > maxval) s = maxval;
                v[c] = (uint32_t)(((uint64_t)s * k + 0x8000) >> 16);
                if (v[c] > 255) v[c] = 255;
            }
            *out++ = chans == 3 ? rgb(v[0], v[1], v[2]) : rgb(v[0], v[0], v[0]);
        }
        if (!rd_rows(d, 1)) return false;
    }
    return true;
}

// ---- PCX ----

static const uint8_t ega[48] = {
    0,0,0, 0,0,170, 0,170,0, 0,170,170, 170,0,0, 170,0,170, 170,85,0, 170,170,170,
    85,85,85, 85,85,255, 85,255,85, 85,255,255, 255,85,85, 255,85,255, 255,255,85, 255,255,255,
};

static bool load_pcx(dec_t *d)
{
    uint8_t hd[128];
    if (!rd_bytes(d, hd, 128)) return false;
    unsigned enc = hd[2], bpp = hd[3], planes = hd[65], bpl = view_u16(hd + 66);
    unsigned x0 = view_u16(hd + 4), y0 = view_u16(hd + 6), x1 = view_u16(hd + 8), y1 = view_u16(hd + 10);
    if (hd[0] != 0x0A || enc > 1 || x1 < x0 || y1 < y0) return false;
    bool truecolour = bpp == 8 && (planes == 3 || planes == 4);
    bool ok = truecolour || (bpp == 8 && planes == 1) || (bpp == 1 && planes >= 1 && planes <= 4) ||
              ((bpp == 2 || bpp == 4) && planes == 1);
    uint32_t w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (!ok || w > MAX_SIDE || h > MAX_SIDE || bpl < (w * bpp + 7) / 8 || bpl > 16384) return false;
    uint32_t total = planes * bpl;
    if (!(d->aux = malloc(768)) || !scratch(d, total)) return false;
    uint8_t *pal = d->aux;
    if (bpp == 8 && planes == 1)
    {
        uint8_t mark = 0;
        bool have = d->s->size >= 128 + 769 && view_read(d->s, d->s->size - 769, &mark, 1) && mark == 0x0C &&
                    view_read(d->s, d->s->size - 768, pal, 768);
        if (view_cancelled()) return false;
        if (!have) for (unsigned i = 0; i < 256; i++) pal[i * 3] = pal[i * 3 + 1] = pal[i * 3 + 2] = i;
    }
    else if (bpp == 1 && planes == 1)
    {
        memset(pal, 0, 3);
        memset(pal + 3, 255, 3);
    }
    else if (!truecolour)
    {
        bool blank = true;
        for (unsigned i = 16; i < 64; i++) if (hd[i]) blank = false;
        memcpy(pal, blank ? ega : hd + 16, 48);
    }
    if (!image(d, w, h, "PCX")) return false;
    rd_seek(d, 128);
    uint8_t *row = d->row;
    unsigned run = 0, val = 0, mask = (1u << bpp) - 1;
    for (uint32_t y = 0; y < h; y++)
    {
        // Runs may legally continue into the next scanline.
        for (uint32_t i = 0; i < total;)
        {
            if (run)
            {
                uint32_t n = run < total - i ? run : total - i;
                memset(row + i, val, n);
                i += n;
                run -= n;
                continue;
            }
            int c = rd_byte(d);
            if (c < 0) return false;
            if (enc && (c & 0xC0) == 0xC0)
            {
                int v = rd_byte(d);
                if (v < 0) return false;
                run = c & 0x3F;
                val = v;
            }
            else row[i++] = c;
        }
        uint16_t *out = d->px + y * w;
        for (uint32_t x = 0; x < w; x++)
        {
            if (truecolour) { out[x] = rgb(row[x], row[bpl + x], row[2 * bpl + x]); continue; }
            unsigned idx;
            if (bpp == 8) idx = row[x];
            else if (planes == 1)
            {
                uint32_t bit = x * bpp;
                idx = row[bit >> 3] >> (8 - bpp - (bit & 7)) & mask;
            }
            else
            {
                idx = 0;
                for (unsigned p = 0; p < planes; p++) idx |= (row[p * bpl + (x >> 3)] >> (7 - (x & 7)) & 1) << p;
            }
            const uint8_t *c = pal + idx * 3;
            out[x] = rgb(c[0], c[1], c[2]);
        }
        if (!rd_rows(d, 1)) return false;
    }
    return true;
}

// ---- PSD composite (version 1) ----

static bool packbits(dec_t *d, uint8_t *row, uint32_t n)
{
    for (uint32_t i = 0; i < n;)
    {
        int c = rd_byte(d);
        if (c < 0) return false;
        if (c < 128)
        {
            uint32_t k = (uint32_t)c + 1;
            if (k > n - i || !rd_bytes(d, row + i, k)) return false;
            i += k;
        }
        else if (c > 128)
        {
            uint32_t k = 257 - (uint32_t)c;
            int v = rd_byte(d);
            if (v < 0 || k > n - i) return false;
            memset(row + i, v, k);
            i += k;
        }
    }
    return true;
}

static bool load_psd(dec_t *d)
{
    uint8_t hd[26], len[4];
    if (!rd_bytes(d, hd, 26) || memcmp(hd, "8BPS", 4) || be16(hd + 4) != 1) return false;
    unsigned channels = be16(hd + 12), depth = be16(hd + 22), mode = be16(hd + 24);
    uint32_t h = be32(hd + 14), w = be32(hd + 18);
    bool ok = (mode == 0 && depth == 1) || ((mode == 1 || mode == 8 || mode == 3) && (depth == 8 || depth == 16)) ||
              (mode == 2 && depth == 8);
    unsigned used = mode == 3 ? 3 : 1;
    if (!ok || channels < used || channels > 56) return false;
    if (!rd_bytes(d, len, 4)) return false;
    uint32_t cm = be32(len);
    if (mode == 2)
    {
        if (cm < 768 || !(d->aux = malloc(768)) || !rd_bytes(d, d->aux, 768) || !rd_skip(d, cm - 768)) return false;
    }
    else if (!rd_skip(d, cm)) return false;
    for (int i = 0; i < 2; i++)  // image resources, layer and mask information
        if (!rd_bytes(d, len, 4) || !rd_skip(d, be32(len))) return false;
    if (!rd_bytes(d, len, 2)) return false;
    unsigned comp = be16(len);
    if (comp > 1 || !image(d, w, h, "PSD")) return false;
    unsigned bps = depth == 16 ? 2 : 1;
    uint32_t rowbytes = depth == 1 ? (w + 7) / 8 : w * bps;
    // RLE: skip the per-row byte counts of every channel; rows are self-delimiting.
    if (comp && !rd_skip(d, 2u * channels * h)) return false;
    if (!scratch(d, rowbytes)) return false;
    const uint8_t *pal = d->aux;
    for (unsigned c = 0; c < used; c++)
        for (uint32_t y = 0; y < h; y++)
        {
            if (comp ? !packbits(d, d->row, rowbytes) : !rd_bytes(d, d->row, rowbytes)) return false;
            uint16_t *out = d->px + y * w;
            const uint8_t *row = d->row;
            for (uint32_t x = 0; x < w; x++)
            {
                if (depth == 1) { out[x] = row[x >> 3] >> (7 - (x & 7)) & 1 ? 0x8000 : 0xFFFF; continue; }
                unsigned v = row[x * bps];
                if (mode == 2) out[x] = rgb(pal[v], pal[256 + v], pal[512 + v]);
                else if (mode != 3) out[x] = rgb(v, v, v);
                else if (c == 0) out[x] = 0x8000 | (v >> 3);
                else out[x] |= (v >> 3) << (c * 5);
            }
            if (!rd_rows(d, 1)) return false;
        }
    return true;
}

// ---- DDS ----

typedef struct { uint8_t shift, bits; } chan_t;

static bool mask_chan(uint32_t m, chan_t *c)
{
    c->shift = c->bits = 0;
    if (!m) return true;
    while (!(m & 1)) { m >>= 1; c->shift++; }
    while (m & 1) { m >>= 1; c->bits++; }
    return m == 0;  // contiguous
}

static unsigned chan8(uint32_t v, const chan_t *c)
{
    if (!c->bits) return 0;
    v = v >> c->shift & (UINT32_MAX >> (32-c->bits));
    if (c->bits >= 8) return v >> (c->bits - 8);
    unsigned out = 0;
    for (int s = 8 - c->bits;; s -= c->bits)
    {
        if (s < 0) return out | v >> -s;
        out |= v << s;
        if (!s) return out;
    }
}

static void expand565(unsigned c, unsigned *r, unsigned *g, unsigned *b)
{
    unsigned r5 = c >> 11, g6 = c >> 5 & 63, b5 = c & 31;
    *r = r5 << 3 | r5 >> 2;
    *g = g6 << 2 | g6 >> 4;
    *b = b5 << 3 | b5 >> 2;
}

static void bc_block(const uint8_t *b, bool bc1, uint16_t *out, uint32_t stride, unsigned cw, unsigned ch)
{
    unsigned c0 = view_u16(b), c1 = view_u16(b + 2), r0, g0, b0, r1, g1, b1;
    uint16_t pal[4];
    expand565(c0, &r0, &g0, &b0);
    expand565(c1, &r1, &g1, &b1);
    pal[0] = rgb(r0, g0, b0);
    pal[1] = rgb(r1, g1, b1);
    if (c0 > c1 || !bc1)
    {
        pal[2] = rgb((2 * r0 + r1) / 3, (2 * g0 + g1) / 3, (2 * b0 + b1) / 3);
        pal[3] = rgb((r0 + 2 * r1) / 3, (g0 + 2 * g1) / 3, (b0 + 2 * b1) / 3);
    }
    else
    {
        pal[2] = rgb((r0 + r1) / 2, (g0 + g1) / 2, (b0 + b1) / 2);
        pal[3] = 0x8000;  // transparent shown as black
    }
    uint32_t idx = view_u32(b + 4);
    for (unsigned y = 0; y < ch; y++)
        for (unsigned x = 0; x < cw; x++) out[y * stride + x] = pal[idx >> (2 * (y * 4 + x)) & 3];
}

static bool load_dds(dec_t *d)
{
    uint8_t hd[128];
    if (!rd_bytes(d, hd, 128) || memcmp(hd, "DDS ", 4) || view_u32(hd + 4) != 124) return false;
    uint32_t h = view_u32(hd + 12), w = view_u32(hd + 16), flags = view_u32(hd + 80);
    uint32_t bits = view_u32(hd + 88), masks[3] = {view_u32(hd + 92), view_u32(hd + 96), view_u32(hd + 100)};
    unsigned block = 0;  // 8 = BC1, 16 = BC2/BC3
    bool bc1 = false;
    if (flags & 4)
    {
        const uint8_t *cc = hd + 84;
        if (!memcmp(cc, "DXT1", 4)) block = 8, bc1 = true;
        else if (!memcmp(cc, "DXT2", 4) || !memcmp(cc, "DXT3", 4) || !memcmp(cc, "DXT4", 4) || !memcmp(cc, "DXT5", 4))
            block = 16;
        else if (!memcmp(cc, "DX10", 4))
        {
            uint8_t x[20];
            if (!rd_bytes(d, x, 20) || view_u32(x + 4) != 3 || !view_u32(x + 12)) return false;  // 2D texture only
            switch (view_u32(x))
            {
            case 71: case 72: block = 8; bc1 = true; break;
            case 74: case 75: case 77: case 78: block = 16; break;
            case 28: case 29: bits = 32; masks[0] = 0xFF; masks[1] = 0xFF00; masks[2] = 0xFF0000; break;
            case 87: case 88: case 91: case 93:
                bits = 32; masks[0] = 0xFF0000; masks[1] = 0xFF00; masks[2] = 0xFF; break;
            case 85: bits = 16; masks[0] = 0xF800; masks[1] = 0x07E0; masks[2] = 0x001F; break;
            case 86: bits = 16; masks[0] = 0x7C00; masks[1] = 0x03E0; masks[2] = 0x001F; break;
            default: return false;
            }
        }
        else return false;
    }
    else if (!(flags & (0x40 | 0x20000))) return false;
    if (!image(d, w, h, "DDS")) return false;
    if (block)
    {
        uint32_t bw = (w + 3) / 4, rowbytes = bw * block;
        if (!scratch(d, rowbytes)) return false;
        for (uint32_t by = 0; by < (h + 3) / 4; by++)
        {
            if (!rd_bytes(d, d->row, rowbytes)) return false;
            unsigned ch = h - by * 4 < 4 ? h - by * 4 : 4;
            for (uint32_t bx = 0; bx < bw; bx++)
            {
                unsigned cw = w - bx * 4 < 4 ? w - bx * 4 : 4;
                const uint8_t *b = d->row + bx * block + (block == 16 ? 8 : 0);
                bc_block(b, bc1, d->px + by * 4 * w + bx * 4, w, cw, ch);
            }
            if (!rd_rows(d, ch)) return false;
        }
        return true;
    }
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    chan_t c[3];
    if (flags & 0x20000) masks[1] = masks[2] = masks[0];  // luminance
    for (int i = 0; i < 3; i++) if (!mask_chan(masks[i], &c[i])) return false;
    unsigned bpp = bits / 8;
    if (!scratch(d, w * bpp)) return false;
    for (uint32_t y = 0; y < h; y++)
    {
        if (!rd_bytes(d, d->row, w * bpp)) return false;
        const uint8_t *p = d->row;
        uint16_t *out = d->px + y * w;
        for (uint32_t x = 0; x < w; x++, p += bpp)
        {
            uint32_t v = p[0];
            if (bpp > 1) v |= p[1] << 8;
            if (bpp > 2) v |= (uint32_t)p[2] << 16;
            if (bpp > 3) v |= (uint32_t)p[3] << 24;
            out[x] = rgb(chan8(v, &c[0]), chan8(v, &c[1]), chan8(v, &c[2]));
        }
        if (!rd_rows(d, 1)) return false;
    }
    return true;
}

// ---- C-source text (XBM, XPM) ----

// Skips whitespace and /* */ comments; returns the next significant byte.
static int c_next(dec_t *d)
{
    for (;;)
    {
        int c = rd_byte(d);
        if (c != '/') { if (is_space(c)) continue; return c; }
        uint32_t back = rd_tell(d);
        if (rd_byte(d) != '*') { rd_seek(d, back); return '/'; }
        int prev = 0;
        while ((c = rd_byte(d)) >= 0 && !(prev == '*' && c == '/')) prev = c;
        if (c < 0) return -1;
    }
}

static bool ident_char(int c) { return c == '_' || (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z'); }

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Reads an identifier that starts with c; keeps its last 15 characters.
static void c_ident(dec_t *d, int c, char tail[16])
{
    unsigned n = 0;
    for (;;)
    {
        if (n == 15) { memmove(tail, tail + 1, 14); n = 14; }
        tail[n++] = c;
        uint32_t back = rd_tell(d);
        c = rd_byte(d);
        if (!ident_char(c)) { if (c >= 0) rd_seek(d, back); break; }
    }
    tail[n] = 0;
}

// Decimal or 0x-hex integer starting with c.
static bool c_number(dec_t *d, int c, uint32_t *v)
{
    uint32_t n = 0, base = 10;
    if (c < '0' || c > '9') return false;
    uint32_t back = rd_tell(d);
    if (c == '0' && lower(rd_byte(d)) == 'x') { base = 16; c = rd_byte(d); if (hexval(c) < 0) return false; }
    else rd_seek(d, back);
    for (;;)
    {
        int digit = hexval(c);
        if (digit < 0 || (unsigned)digit >= base) break;
        if (n > 0x0FFFFFFF) return false;
        n = n * base + digit;
        back = rd_tell(d);
        c = rd_byte(d);
    }
    if (c >= 0) rd_seek(d, back);
    *v = n;
    return true;
}

static bool ends_with(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && !strcmp(s + a - b, suffix);
}

static bool load_xbm(dec_t *d)
{
    char tail[16];
    uint32_t w = 0, h = 0, v;
    bool x10 = false;
    rd_seek(d, 0);
    for (;;)
    {
        int c = c_next(d);
        if (c < 0) return false;
        if (c == '{') break;
        if (c == '#')
        {
            c = c_next(d);
            if (!ident_char(c)) continue;
            c_ident(d, c, tail);
            if (strcmp(tail, "define")) continue;
            c = c_next(d);
            if (!ident_char(c)) continue;
            c_ident(d, c, tail);
            bool isw = ends_with(tail, "_width") || !strcmp(tail, "width");
            bool ish = ends_with(tail, "_height") || !strcmp(tail, "height");
            c = c_next(d);
            if ((isw || ish) && c_number(d, c, &v)) *(isw ? &w : &h) = v;
        }
        else if (ident_char(c) && !(c >= '0' && c <= '9'))
        {
            c_ident(d, c, tail);
            if (!strcmp(tail, "short")) x10 = true;
        }
    }
    if (!image(d, w, h, "XBM")) return false;
    unsigned unit = x10 ? 16 : 8;
    uint32_t units = (w + unit - 1) / unit;
    for (uint32_t y = 0; y < h; y++)
    {
        uint16_t *out = d->px + y * w;
        for (uint32_t u = 0; u < units; u++)
        {
            int c = c_next(d);
            if (c == ',') c = c_next(d);
            if (!c_number(d, c, &v)) return false;
            for (unsigned b = 0; b < unit; b++)
            {
                uint32_t x = u * unit + b;
                if (x < w) out[x] = v >> b & 1 ? 0x8000 : 0xFFFF;
            }
        }
        if (!rd_rows(d, 1)) return false;
    }
    return true;
}

#define XPM_LINE 512u

typedef struct { const char *name; uint8_t r, g, b; } named_t;
static const named_t named[] = {
    {"black", 0, 0, 0}, {"white", 255, 255, 255}, {"red", 255, 0, 0}, {"green", 0, 255, 0},
    {"blue", 0, 0, 255}, {"yellow", 255, 255, 0}, {"cyan", 0, 255, 255}, {"magenta", 255, 0, 255},
    {"gray", 190, 190, 190}, {"grey", 190, 190, 190}, {"lightgray", 211, 211, 211}, {"lightgrey", 211, 211, 211},
    {"darkgray", 169, 169, 169}, {"darkgrey", 169, 169, 169}, {"orange", 255, 165, 0}, {"brown", 165, 42, 42},
    {"pink", 255, 192, 203}, {"purple", 160, 32, 240}, {"navy", 0, 0, 128}, {"gray50", 127, 127, 127},
};

// Advances past the opening quote of the next C string.
static bool xpm_open(dec_t *d)
{
    for (;;)
    {
        int c = c_next(d);
        if (c < 0) return false;
        if (c == '"') return true;
    }
}

static bool xpm_string(dec_t *d, char *s)
{
    if (!xpm_open(d)) return false;
    unsigned n = 0;
    for (;;)
    {
        int c = rd_byte(d);
        if (c < 0 || c == '\n') return false;
        if (c == '"') break;
        if (c == '\\' && (c = rd_byte(d)) < 0) return false;
        if (n < XPM_LINE - 1) s[n++] = c;
    }
    s[n] = 0;
    return true;
}

static uint16_t xpm_colour(const char *v, size_t n)
{
    if (n && v[0] == '#')
    {
        size_t digits = n - 1, per = digits / 3;
        if (!per || per > 4 || digits % 3) return 0x8000;
        unsigned c[3];
        for (int i = 0; i < 3; i++)
        {
            uint32_t x = 0;
            for (size_t j = 0; j < per; j++)
            {
                int h = hexval(v[1 + i * per + j]);
                if (h < 0) return 0x8000;
                x = x << 4 | h;
            }
            c[i] = per == 1 ? x * 17 : per == 2 ? x : x >> (4 * (per - 2));
        }
        return rgb(c[0], c[1], c[2]);
    }
    for (size_t i = 0; i < sizeof named / sizeof *named; i++)
    {
        const char *a = named[i].name;
        size_t j = 0;
        for (size_t k = 0; k < n; k++)
        {
            if (v[k] == ' ') continue;
            if (!a[j] || lower(v[k]) != a[j]) { j = (size_t)-1; break; }
            j++;
        }
        if (j != (size_t)-1 && !a[j]) return rgb(named[i].r, named[i].g, named[i].b);
    }
    return 0x8000;  // None (transparent) and unknown names
}

// Picks the "c" visual, then g, g4, m from "<chars> key value [key value]...".
static uint16_t xpm_entry(const char *s)
{
    static const char *const keys[] = {"c", "g", "g4", "m"};
    const char *best = NULL;
    size_t best_len = 0;
    int best_rank = 4;
    const char *p = s;
    while (*p)
    {
        while (*p == ' ' || *p == '\t') p++;
        const char *k = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        size_t kl = p - k;
        int rank = 4;
        for (int i = 0; i < 4; i++) if (strlen(keys[i]) == kl && !memcmp(k, keys[i], kl)) rank = i;
        if (rank == 4 && kl != 1) continue;  // stray word of a multi-word value
        // Value runs until the next key word.
        while (*p == ' ' || *p == '\t') p++;
        const char *v = p, *end = p;
        while (*p)
        {
            const char *w = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            size_t wl = p - w;
            bool key = (wl == 1 && strchr("cgms", *w)) || (wl == 2 && !memcmp(w, "g4", 2));
            if (key && w != v) { p = w; break; }
            end = p;
            while (*p == ' ' || *p == '\t') p++;
        }
        if (rank < best_rank && end > v) { best = v; best_len = end - v; best_rank = rank; }
    }
    return best ? xpm_colour(best, best_len) : 0x8000;
}

typedef struct { uint32_t key; uint16_t colour; } xpm_pair_t;

static int pair_cmp(const void *a, const void *b)
{
    uint32_t x = ((const xpm_pair_t *)a)->key, y = ((const xpm_pair_t *)b)->key;
    return x < y ? -1 : x > y;
}

static bool load_xpm(dec_t *d)
{
    char *s;
    uint32_t w, h, n, cpp;
    rd_seek(d, 0);
    if (!scratch(d, XPM_LINE)) return false;
    s = (char *)d->row;
    if (!xpm_string(d, s)) return false;
    {
        const char *p = s;
        uint32_t *f[4] = {&w, &h, &n, &cpp};
        for (int i = 0; i < 4; i++)
        {
            while (*p == ' ' || *p == '\t') p++;
            if (*p < '0' || *p > '9') return false;
            uint32_t v = 0;
            while (*p >= '0' && *p <= '9') { v = v * 10 + (*p++ - '0'); if (v > 1000000) return false; }
            *f[i] = v;
        }
    }
    if (cpp < 1 || cpp > 4 || n < 1 || n > 65536) return false;
    bool direct = cpp <= 2;
    uint16_t *table = NULL;
    xpm_pair_t *pairs = NULL;
    if (direct) { if (!(d->aux = table = calloc(1u << (8 * cpp), 2))) return false; }
    else if (!(d->aux = pairs = malloc(n * sizeof *pairs))) return false;
    for (uint32_t i = 0; i < n; i++)
    {
        if (!xpm_string(d, s) || strlen(s) < cpp) return false;
        uint32_t key = 0;
        for (uint32_t j = 0; j < cpp; j++) key = key << 8 | (uint8_t)s[j];
        uint16_t colour = xpm_entry(s + cpp);
        if (direct) table[key] = colour;
        else { pairs[i].key = key; pairs[i].colour = colour; }
        if (!(i & 255) && !rd_rows(d, 0)) return false;
    }
    if (!direct) qsort(pairs, n, sizeof *pairs, pair_cmp);
    if (!image(d, w, h, "XPM")) return false;
    uint32_t last = UINT32_MAX;
    uint16_t last_colour = 0x8000;
    for (uint32_t y = 0; y < h; y++)
    {
        if (!xpm_open(d)) return false;
        uint16_t *out = d->px + y * w;
        for (uint32_t x = 0; x < w; x++)
        {
            uint32_t key = 0;
            for (uint32_t j = 0; j < cpp; j++)
            {
                int c = rd_byte(d);
                if (c < 0 || c == '"') return false;
                key = key << 8 | c;
            }
            if (direct) { out[x] = table[key] ? table[key] : 0x8000; continue; }
            if (key != last)
            {
                last = key;
                last_colour = 0x8000;
                uint32_t lo = 0, hi = n;
                while (lo < hi)
                {
                    uint32_t mid = (lo + hi) / 2;
                    if (pairs[mid].key < key) lo = mid + 1; else hi = mid;
                }
                if (lo < n && pairs[lo].key == key) last_colour = pairs[lo].colour;
            }
            out[x] = last_colour;
        }
        if (rd_byte(d) != '"' || !rd_rows(d, 1)) return false;
    }
    return true;
}

// ---- dispatch ----

static bool ext_is(const char *ext, const char *want)
{
    if (!ext) return false;
    while (*ext && *want && lower(*ext) == *want) ext++, want++;
    return !*ext && !*want;
}

// TGA may start in any corner. Both raw and RLE packets can cross rows.
static bool tga_color(dec_t *d, unsigned bits, bool gray, uint16_t *c)
{
    uint8_t v[4];
    if (!rd_bytes(d,v,(bits+7)/8)) return false;
    if (gray) *c=rgb(v[0],v[0],v[0]);
    else if (bits<=16)
    {
        unsigned q=view_u16(v);
        *c=0x8000|((q&31)<<10)|(q&0x3e0)|((q>>10)&31);
    }
    else *c=rgb(v[2],v[1],v[0]);
    return true;
}

static bool load_tga(dec_t *d)
{
    uint8_t h[18];
    if (!rd_bytes(d,h,18) || h[2]>11 || (h[17]&0xc0) || !rd_skip(d,h[0])) return false;
    unsigned type=h[2]&7, bits=h[16], first=view_u16(h+3), count=view_u16(h+5);
    if (type<1 || type>3 || h[1]!=(type==1) ||
        (type==1 && (!count || first+count>65536 || (h[7]!=15 && h[7]!=16 && h[7]!=24 && h[7]!=32))) ||
        (type==2 ? (bits!=15 && bits!=16 && bits!=24 && bits!=32) : (bits!=8 && bits!=16)) ||
        !image(d,view_u16(h+12),view_u16(h+14),"TGA")) return false;
    uint16_t *palette=NULL;
    if (type==1)
    {
        d->aux=palette=malloc(2*count);
        if (!palette) return false;
        for (unsigned i=0;i<count;i++)
            if (!tga_color(d,h[7],false,palette+i)) return false;
    }
    unsigned left=0;
    bool repeat=false;
    uint16_t color=0;
    for (unsigned y=0;y<d->h;y++)
    {
        uint16_t *row=d->px+((h[17]&32)?y:d->h-1-y)*d->w;
        for (unsigned x=0;x<d->w;x++)
        {
            bool read=!left || !repeat;
            if (!left)
            {
                int code=(h[2]&8) ? rd_byte(d) : 0;
                if (code<0) return false;
                repeat=code>=128;
                left=1+(code&127);
            }
            if (read && palette)
            {
                uint8_t v[2]={0};
                if (!rd_bytes(d,v,bits/8) || view_u16(v)-first>=count) return false;
                color=palette[view_u16(v)-first];
            }
            else if (read && !tga_color(d,bits,type==3,&color)) return false;
            row[(h[17]&16)?d->w-1-x:x]=color;
            left--;
        }
        if (!rd_rows(d,1)) return false;
    }
    return !left;
}

// SGI stores planar colour in bottom-up order. Even RLE rows have individual
// offsets, so the index is the only data proportional to the number of rows.
static bool sgi_row(dec_t *d, uint8_t *row, unsigned offset, unsigned len, unsigned bytes)
{
    if (offset>=d->s->size || len>d->s->size-offset) return false;
    rd_seek(d,offset);
    unsigned x=0;
    while (len>=bytes)
    {
        int code=rd_byte(d);
        if (bytes==2) code=rd_byte(d);
        if (code<0) return false;
        len-=bytes;
        unsigned n=code&127;
        if (!n) return x==d->w;
        unsigned span=(code&128 ? n : 1)*bytes;
        if (n>d->w-x || span>len) return false;
        len-=span;
        if (code&128)
        {
            if (!rd_bytes(d,row+x*bytes,span)) return false;
        }
        else
        {
            uint8_t sample[2];
            if (!rd_bytes(d,sample,bytes)) return false;
            for (unsigned j=0;j<n;j++) row[(x+j)*bytes]=sample[0];
        }
        x+=n;
    }
    return false;
}

static bool load_sgi(dec_t *d)
{
    uint8_t h[108];
    if (!rd_bytes(d,h,sizeof(h)) || be32(h+104)!=0 || h[2]>1 || (h[3]!=1 && h[3]!=2)) return false;
    unsigned dim=be16(h+4),w=be16(h+6),height=be16(h+8),channels=be16(h+10),bytes=h[3];
    if (dim<1 || dim>3 || !channels || channels>4 || (dim<3 && channels!=1) ||
        (dim==1 && height!=1) || d->s->size<512 || !image(d,w,height,"SGI") ||
        !scratch(d,w*bytes)) return false;
    rd_seek(d,512);
    unsigned rows=channels*height;
    if (!h[2] && d->s->size-512!=w*rows*bytes) return false;
    uint8_t *table=NULL;
    if (h[2])
    {
        table=d->aux=malloc(8*rows);
        if (!table || !rd_bytes(d,table,8*rows)) return false;
    }
    for (unsigned i=0;i<rows;i++)
    {
        unsigned c=i/height,y=i%height;
        if (table)
        {
            unsigned off=be32(table+i*4),n=be32(table+(rows+i)*4);
            if (off<512+8*rows || !sgi_row(d,d->row,off,n,bytes)) return false;
        }
        else if (!rd_bytes(d,d->row,w*bytes)) return false;
        uint16_t *out=d->px+(height-1-y)*w;
        if (channels<=2 && !c)
        {
            for (unsigned x=0;x<w;x++) out[x]=0x8000|(d->row[x*bytes]>>3)*1057;
        }
        else if (channels>=3 && c<3)
        {
            for (unsigned x=0;x<w;x++)
                out[x]=(c ? out[x] : 0x8000)|((d->row[x*bytes]>>3)<<(5*c));
        }
        if (!rd_rows(d,1)) return false;
    }
    return true;
}

static bool load_sun(dec_t *d)
{
    uint8_t h[32];
    if (!rd_bytes(d,h,sizeof(h))) return false;
    unsigned w=be32(h+4),height=be32(h+8),bits=be32(h+12),n=be32(h+16);
    unsigned type=be32(h+20),map=be32(h+24),m=be32(h+28);
    if ((bits!=1 && bits!=4 && bits!=8 && bits!=24 && bits!=32) || type>3 ||
        (map==0 ? m!=0 : map!=1 || bits>8 || !m || m>768 || m%3) ||
        m>d->s->size-32 || n>d->s->size-32-m || !image(d,w,height,"SUN")) return false;
    unsigned stride=((w*bits+15)/16)*2,colors=m/3;
    if (type!=2 && n && n<stride*height) return false;
    if (!scratch(d,stride+m)) return false;
    uint8_t *palette=d->row+stride;
    if (!rd_bytes(d,palette,m)) return false;
    unsigned run=0;
    int value=0;
    for (unsigned y=0;y<height;y++)
    {
        if (type==2)
        {
            for (unsigned j=0;j<stride;j++)
            {
                if (!run)
                {
                    value=rd_byte(d);
                    int repeat=value==128 ? rd_byte(d) : 0;
                    if (repeat<0) return false;
                    if (repeat) value=rd_byte(d);
                    if (value<0) return false;
                    run=(unsigned)repeat+1;
                }
                d->row[j]=(uint8_t)value;
                --run;
            }
        }
        else if (!rd_bytes(d,d->row,stride)) return false;
        uint16_t *out=d->px+y*w;
        for (unsigned x=0;x<w;x++)
        {
            if (bits<=8)
            {
                unsigned mask=(1u<<bits)-1;
                unsigned v=(d->row[x*bits/8]>>(8-bits-(x*bits%8)))&mask;
                if (map)
                {
                    if (v>=colors) return false;
                    out[x]=rgb(palette[v],palette[v+colors],palette[v+colors*2]);
                }
                else
                {
                    unsigned gray=bits==1 ? 255*(1-v) : bits==4 ? v*17 : v;
                    out[x]=rgb(gray,gray,gray);
                }
            }
            else
            {
                // Sun 32-bit pixels carry an unused leading byte.
                uint8_t *p=d->row+x*(bits/8)+(bits==32);
                out[x]=type==3 ? rgb(p[0],p[1],p[2]) : rgb(p[2],p[1],p[0]);
            }
        }
        if (!rd_rows(d,1)) return false;
    }
    return !run && (!n || rd_tell(d)<=32+m+n);
}

// A standalone DIB starts at the INFO header. Keep the conventional bottom-up
// order and top-down negative heights without constructing a second bitmap.
static bool load_dib(dec_t *d)
{
    uint8_t head[124];
    if (!rd_bytes(d,head,40)) return false;
    unsigned hdr=view_u32(head),w=view_u32(head+4),height=view_u32(head+8);
    unsigned bits=view_u16(head+14),mode=view_u32(head+16),colors=view_u32(head+32);
    bool top=(height>>31)!=0;
    if (top) height=0u-height;
    if ((hdr!=40 && hdr!=52 && hdr!=56 && hdr!=108 && hdr!=124) ||
        !rd_bytes(d,head+40,hdr-40) || view_u16(head+12)!=1 ||
        (bits!=1 && bits!=4 && bits!=8 && bits!=16 && bits!=24 && bits!=32) ||
        (mode && (mode!=3 || (bits!=16 && bits!=32))) || colors>256 ||
        !image(d,w,height,"DIB")) return false;
    chan_t r={0},g={0},b={0};
    if (mode)
    {
        if (hdr==40 && !rd_bytes(d,head+40,12)) return false;
        uint32_t a=view_u32(head+40),u=view_u32(head+44),v=view_u32(head+48);
        if (!a || !u || !v || (a&u) || (u&v) || (a&v) || (bits==16 && (a|u|v)>65535) ||
            !mask_chan(a,&r) || !mask_chan(u,&g) || !mask_chan(v,&b)) return false;
    }
    if (bits<=8 && !colors) colors=1u<<bits;
    unsigned stride=((w*bits+31)/32)*4;
    if (colors*4+stride*height>d->s->size-rd_tell(d) || !scratch(d,stride+colors*4)) return false;
    uint8_t *palette=d->row+stride;
    if (!rd_bytes(d,palette,colors*4)) return false;
    for (unsigned y=0;y<height;y++)
    {
        if (!rd_bytes(d,d->row,stride)) return false;
        uint16_t *out=d->px+(top ? y : height-y-1)*w;
        for (unsigned x=0;x<w;x++)
        {
            const uint8_t *p=d->row+(x*bits)/8;
            if (bits<=8)
            {
                unsigned idx=(*p>>(8-bits-(x*bits%8)))&((1u<<bits)-1);
                if (idx>=colors) return false;
                p=palette+idx*4;
            }
            if (mode)
            {
                uint32_t v=bits==16 ? view_u16(p) : view_u32(p);
                out[x]=rgb(chan8(v,&r),chan8(v,&g),chan8(v,&b));
            }
            else if (bits==16)
            {
                unsigned v=view_u16(p);
                out[x]=0x8000|((v>>10)&31)|(v&0x3e0)|((v&31)<<10);
            }
            else out[x]=rgb(p[2],p[1],p[0]);
        }
        if (!rd_rows(d,1)) return false;
    }
    return true;
}

enum { NONE, PNM, PCX, PSD, DDS, XBM, XPM, TGA, SGI, SUN, DIB };

static int sniff(const uint8_t *h, uint32_t n, const char *ext)
{
    if (n >= 3 && h[0] == 'P' && h[1] >= '1' && h[1] <= '6' && (is_space(h[2]) || h[2] == '#')) return PNM;
    if (n>=4 && be16(h)==0x01da) return SGI;
    if (n>=4 && be32(h)==0x59a66a95) return SUN;
    if (n>=40 && ext_is(ext,"dib")) return DIB;
    if (n >= 4 && !memcmp(h, "8BPS", 4)) return PSD;
    if (n >= 4 && !memcmp(h, "DDS ", 4)) return DDS;
    if (n >= 128 && h[0] == 0x0A && h[1] <= 5 && h[2] <= 1 && h[3] && h[3] <= 8 && !(h[3] & (h[3] - 1)) &&
        h[64] == 0 && h[65] >= 1 && h[65] <= 4) return PCX;
    uint32_t i = 0;
    while (i < n && is_space(h[i])) i++;
    if (n - i >= 9 && !memcmp(h + i, "/* XPM */", 9)) return XPM;
    if (n - i >= 7 && !memcmp(h + i, "#define", 7)) return XBM;
    if (ext_is(ext,"tga") || ext_is(ext,"icb") || ext_is(ext,"vda") || ext_is(ext,"vst")) return TGA;
    if (ext_is(ext, "xpm")) return XPM;
    if (ext_is(ext, "xbm")) return XBM;
    return NONE;
}

bool raster_load(picture_t *p, view_stream_t *s, const char *ext)
{
    uint8_t *head = malloc(128);
    if (!head) return false;
    uint32_t n = s->size < 128 ? s->size : 128;
    memset(head, 0, 128);
    int kind = view_read(s, 0, head, n) ? sniff(head, n, ext) : NONE;
    int pnm = head[1] - '0';
    free(head);
    if (kind == NONE || view_cancelled()) return false;
    dec_t d = {.s = s};
    bool ok = false;
    if ((d.buf = malloc(CHUNK)))
        switch (kind)
        {
        case PNM: ok = load_pnm(&d, pnm); break;
        case TGA: ok = load_tga(&d); break;
        case PCX: ok = load_pcx(&d); break;
        case PSD: ok = load_psd(&d); break;
        case DDS: ok = load_dds(&d); break;
        case SGI: ok=load_sgi(&d); break;
        case SUN: ok=load_sun(&d); break;
        case DIB: ok=load_dib(&d); break;
        case XBM: ok = load_xbm(&d); break;
        case XPM: ok = load_xpm(&d); break;
        }
    ok = ok && !d.bad && !view_cancelled();
    free(d.buf);
    free(d.row);
    free(d.aux);
    if (!ok)
    {
        free(d.px);
        return false;
    }
    p->width = p->pixels.w = d.w;
    p->height = p->pixels.h = d.h;
    p->pixels.px = d.px;
    p->pixels.capacity = d.w * d.h;
    p->codec = d.codec;
    return true;
}
