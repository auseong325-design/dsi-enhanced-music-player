// System calls in high-level form, after their public description (GBATEK).
#include <string.h>
#include "gba.h"

enum { MOST = 0x40000 };    // No call can usefully move more than the largest RAM

static void divide(gba_t *g, uint32_t a, uint32_t b)
{
    int32_t n = (int32_t)a, d = (int32_t)b;
    if (!d) d = n < 0 ? -1 : 1;     // The real one never returns
    uint32_t un = n < 0 ? -(uint32_t)n : (uint32_t)n, ud = d < 0 ? -(uint32_t)d : (uint32_t)d;
    uint32_t q = un / ud, m = un - q * ud;
    g->r[0] = (n < 0) != (d < 0) ? -q : q;
    g->r[1] = n < 0 ? -m : m;
    g->r[3] = q;
    g->cycles -= 80;
}

static uint32_t root(uint32_t v)
{
    uint32_t r = 0;
    for (uint32_t bit = 1u << 30; bit; bit >>= 2)
        if (v >= r + bit)
        {
            v -= r + bit;
            r = r / 2 + bit;
        }
        else r /= 2;
    return r;
}

static int32_t arctan(int32_t x)
{
    static const int16_t term[7] = {0x390, 0x91c, 0xfb6, 0x16aa, 0x2081, 0x3651, (int16_t)0xa2f9};
    int32_t a = -(x * x >> 14), b = 0xa9;
    for (unsigned i = 0; i < 7; i++) b = (b * a >> 14) + (uint16_t)term[i];
    return x * b >> 16;
}

static uint32_t arctan2(int32_t x, int32_t y)
{
    if (!y) return x < 0 ? 0x8000 : 0;
    if (!x) return y < 0 ? 0xc000 : 0x4000;
    int32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    uint32_t v;
    if (ax >= ay) v = arctan((y << 14) / x) + (x < 0 ? 0x8000 : y < 0 ? 0x10000 : 0);
    else v = 0x4000 - arctan((x << 14) / y) + (y < 0 ? 0x8000 : 0);
    return v & 0xffff;
}

static void set(gba_t *g)
{
    uint32_t from = g->r[0], to = g->r[1], c = g->r[2], n = c & 0x1fffff;
    bool fill = c & 0x01000000, word = c & 0x04000000;
    if (from < 0x4000) return;
    if (n > MOST) n = MOST;
    g->cycles -= n * (word ? 6 : 4);
    if (word)
    {
        uint32_t v = gba_r32(g, from);
        for (from &= ~3u, to &= ~3u; n; n--, to += 4)
        {
            if (!fill) v = gba_r32(g, from), from += 4;
            gba_w32(g, to, v);
        }
    }
    else
    {
        uint32_t v = gba_r16(g, from);
        for (from &= ~1u, to &= ~1u; n; n--, to += 2)
        {
            if (!fill) v = gba_r16(g, from), from += 2;
            gba_w16(g, to, v);
        }
    }
}

static void fast_set(gba_t *g)
{
    uint32_t from = g->r[0] & ~3u, to = g->r[1] & ~3u, c = g->r[2], n = ((c & 0x1fffff) + 7) & ~7u;
    if (from < 0x4000) return;
    if (n > MOST / 4) n = MOST / 4;
    g->cycles -= n * 3;
    uint32_t v = gba_r32(g, from);
    for (; n; n--, to += 4)
    {
        if (!(c & 0x01000000)) v = gba_r32(g, from), from += 4;
        gba_w32(g, to, v);
    }
}

// Decompressed bytes, joined to halfwords for memory without byte access.
typedef struct {
    gba_t *g;
    uint32_t to, left, hold;
    bool wide;
} out_t;

static void put(out_t *o, uint32_t v)
{
    if (!o->left) return;
    o->left--;
    if (!o->wide) gba_w8(o->g, o->to, v);
    else if (o->to & 1) gba_w16(o->g, o->to, o->hold | (v & 255) << 8);
    else o->hold = v & 255;
    o->to++;
}

static out_t begin(gba_t *g, uint32_t head, bool wide)
{
    uint32_t n = head >> 8;
    if (n > MOST) n = MOST;
    g->cycles -= n * 8;
    return (out_t){g, g->r[1], n, 0, wide};
}

static void lz77(gba_t *g, bool wide)
{
    uint32_t p = g->r[0];
    out_t o = begin(g, gba_r32(g, p), wide);
    for (p += 4; o.left;)
    {
        uint32_t flags = gba_r8(g, p++);
        for (int i = 0; i < 8 && o.left; i++, flags <<= 1)
        {
            if (!(flags & 0x80))
            {
                put(&o, gba_r8(g, p++));
                continue;
            }
            uint32_t a = gba_r8(g, p), b = gba_r8(g, p + 1), back = ((a & 15) << 8 | b) + 1;
            p += 2;
            for (uint32_t n = (a >> 4) + 3; n && o.left; n--)
            {
                uint32_t at = o.to - back;
                put(&o, wide && at == (o.to & ~1u) && o.to & 1 ? o.hold : gba_r8(g, at));
            }
        }
    }
}

static void run_length(gba_t *g, bool wide)
{
    uint32_t p = g->r[0];
    out_t o = begin(g, gba_r32(g, p), wide);
    for (p += 4; o.left;)
    {
        uint32_t c = gba_r8(g, p++);
        if (c & 0x80)
        {
            uint32_t v = gba_r8(g, p++);
            for (uint32_t n = (c & 127) + 3; n && o.left; n--) put(&o, v);
        }
        else
            for (uint32_t n = (c & 127) + 1; n && o.left; n--) put(&o, gba_r8(g, p++));
    }
}

static void huffman(gba_t *g)
{
    uint32_t p = g->r[0], head = gba_r32(g, p), to = g->r[1], width = head & 15, left = head >> 8;
    if (width != 4 && width != 8) return;
    if (left > MOST) left = MOST;
    g->cycles -= left * 16;
    uint32_t tree = p + 5, node = tree, word = 0, filled = 0;
    p += 4 + 2 * (gba_r8(g, p + 4) + 1);
    left = (left + 3) / 4;
    // Every bit moves one node down. A broken tree ends with the input limit.
    for (uint32_t limit = MOST; left && limit; limit--, p += 4)
    {
        uint32_t bits = gba_r32(g, p);
        for (int i = 0; i < 32 && left; i++, bits <<= 1)
        {
            uint32_t v = gba_r8(g, node), side = bits >> 31;
            uint32_t next = (node & ~1u) + ((v & 63) + 1) * 2 + side;
            if (!(v & (side ? 0x40 : 0x80))) { node = next; continue; }
            word |= gba_r8(g, next) << filled;
            filled += width;
            node = tree;
            if (filled < 32) continue;
            gba_w32(g, to, word);
            to += 4;
            left--;
            word = filled = 0;
        }
    }
}

static void unpack_bits(gba_t *g)
{
    uint32_t from = g->r[0], to = g->r[1], info = g->r[2];
    uint32_t n = gba_r16(g, info), in = gba_r8(g, info + 2), out = gba_r8(g, info + 3), base = gba_r32(g, info + 4);
    if (!in || in > 8 || !out || out > 32) return;
    uint32_t word = 0, filled = 0;
    g->cycles -= n * 16;
    for (; n; n--)
    {
        uint32_t v = gba_r8(g, from++);
        for (uint32_t i = 0; i < 8; i += in, v >>= in)
        {
            uint32_t c = v & ((1u << in) - 1);
            if (c || base >> 31) c += base & 0x7fffffff;
            word |= c << filled;
            filled += out;
            if (filled < 32) continue;
            gba_w32(g, to, word);
            to += 4;
            word = filled = 0;
        }
    }
}

static void difference(gba_t *g, unsigned size, bool wide)
{
    uint32_t p = g->r[0], last = 0;
    out_t o = begin(g, gba_r32(g, p), wide);
    for (p += 4; o.left; p += size)
    {
        last += size == 1 ? gba_r8(g, p) : gba_r16(g, p);
        put(&o, last);
        if (size == 2) put(&o, last >> 8);
    }
}

// Frequency of a sample for a key, 2^((key - 180) / 12) of its base.
static void key_frequency(gba_t *g)
{
    // 2^(i/12) in Q31
    static const uint32_t semitone[13] = {
        0x80000000, 0x879c7c97, 0x8fac61d6, 0x9837f052, 0xa14517cc, 0xaadc0848, 0xb504f334, 0xbfc886bb,
        0xcb2ff52a, 0xd744fcca, 0xe411f03a, 0xf1a1bf39, 0xffffffff };
    uint32_t base = gba_r32(g, g->r[0] + 4), key = g->r[1] & 255, fine = g->r[2] & 255;
    if (key > 179) key = 179;
    uint32_t down = 180 - key, octave = (down + 11) / 12, step = octave * 12 - down;
    uint32_t a = semitone[step], b = semitone[step + 1];
    a += (uint32_t)((uint64_t)(b - a) * fine >> 8);
    g->r[0] = (uint32_t)((uint64_t)base * a >> 31 >> octave);
}

static void clear(gba_t *g, uint32_t a, uint32_t bytes)
{
    for (; bytes; bytes -= 4, a += 4) gba_w32(g, a, 0);
}

static void reset_memory(gba_t *g, uint32_t what)
{
    if (what & 1) clear(g, 0x02000000, EWRAM);
    if (what & 2) clear(g, 0x03000000, IWRAM - 0x200);
    if (what & 8) clear(g, 0x06000000, VRAM);
    if (what & 64)
    {
        for (uint32_t reg = 0x04000060; reg < 0x04000080; reg += 2) gba_w16(g, reg, 0);
        gba_w16(g, 0x04000080, 0);
        gba_w16(g, 0x04000082, 0x880e);
        gba_w16(g, 0x04000084, 0);
        gba_w16(g, 0x04000088, 0x200);
    }
    if (what & 128)
    {
        for (uint32_t reg = 0x040000b0; reg < 0x04000110; reg += 2) gba_w16(g, reg, 0);
        gba_w16(g, 0x04000200, 0);
        gba_w16(g, 0x04000202, 0xffff);
        gba_w16(g, 0x04000204, 0);
        gba_w16(g, 0x04000208, 0);
    }
    g->cycles -= 20000;
}

static void wait_for(gba_t *g, uint32_t flags, bool fresh)
{
    uint32_t have = gba_r16(g, 0x03007ff8);
    g->dirty++;
    gba_w16(g, 0x04000208, 1);
    if (!flags)
    {
        g->halted = true;
        gba_break(g);
        return;
    }
    if (have & flags)
    {
        gba_w16(g, 0x03007ff8, have & ~flags);
        if (!fresh) return;
    }
    g->wait = flags;
    g->halted = true;
    gba_break(g);
}

void gba_swi(gba_t *g, unsigned number)
{
    uint32_t *r = g->r;
    g->cycles -= 30;
    switch (number)
    {
    case 0x00:
    {
        bool ram = gba_r8(g, 0x03007ffa);
        clear(g, 0x03007e00, 0x200);
        gba_set_cpsr(g, 31);
        memset(r, 0, sizeof(g->r));
        r[13] = 0x03007f00;
        g->bank[2][0] = 0x03007fa0;
        g->bank[3][0] = 0x03007fe0;
        r[15] = ram ? 0x02000000 : 0x08000000;
        g->dirty++;
        break;
    }
    case 0x01: reset_memory(g, r[0]); break;
    case 0x02:
        g->dirty++;
        g->halted = true;
        gba_break(g);
        break;
    case 0x03:
        g->dead = true;
        gba_break(g);
        break;
    case 0x04: wait_for(g, r[1] & 0x3fff, r[0]); break;
    case 0x05:
        r[0] = r[1] = 1;
        wait_for(g, 1, true);
        break;
    case 0x06: divide(g, r[0], r[1]); break;
    case 0x07: divide(g, r[1], r[0]); break;
    case 0x08: r[0] = root(r[0]); break;
    case 0x09: r[0] = (uint32_t)arctan((int16_t)r[0]); break;
    case 0x0a: r[0] = arctan2((int16_t)r[0], (int16_t)r[1]); break;
    case 0x0b: set(g); break;
    case 0x0c: fast_set(g); break;
    case 0x0d: r[0] = 0xbaae187f; break;
    case 0x10: unpack_bits(g); break;
    case 0x11: lz77(g, false); break;
    case 0x12: lz77(g, true); break;
    case 0x13: huffman(g); break;
    case 0x14: run_length(g, false); break;
    case 0x15: run_length(g, true); break;
    case 0x16: difference(g, 1, false); break;
    case 0x17: difference(g, 1, true); break;
    case 0x18: difference(g, 2, true); break;
    case 0x1f: key_frequency(g); break;
    default: break;     // Graphics, multiplayer, and the BIOS sound driver
    }
}
