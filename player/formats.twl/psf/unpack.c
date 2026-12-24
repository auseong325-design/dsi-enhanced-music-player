// Streaming inflate with a 32 KiB window. The programs unpack to as much as
// 32 MiB, mostly zeros, so they never exist in memory in one piece.
#include <stdlib.h>
#include <string.h>
#include "container.h"
#include "tags.h"

enum { WINDOW = 32768, LIT_BITS = 10, DIST_BITS = 8, CHUNK = 512 };

typedef struct {
    uint16_t count[16];
    uint16_t *symbol, *fast;
    unsigned bits;
} code_t;

typedef struct {
    decoder_t *d;
    psfc_sink_t *sink;
    const uint8_t *in, *in_end;
    uint32_t left;              // Packed bytes not yet requested
    uint32_t hold, held;        // Bit buffer
    unsigned overrun;           // Zero bytes supplied after the end
    uint32_t crc, made, at;     // at: write position in the window
    code_t lit, dist;
    uint16_t lit_symbol[288], dist_symbol[32];
    uint16_t lit_fast[1 << LIT_BITS], dist_fast[1 << DIST_BITS];
    uint8_t lengths[320];
    uint32_t table[256];        // CRC-32
    uint8_t scratch[CHUNK];
    uint8_t window[WINDOW];
} unpack_t;

static bool refill(unpack_t *u)
{
    uint32_t n = u->left < CHUNK ? u->left : CHUNK;
    if (!n) return false;
    u->left -= n;
    u->in = dio_view(u->d, n, u->scratch);
    if (!u->in)
    {
        u->left = 0;
        u->in_end = NULL;
        return false;
    }
    u->in_end = u->in + n;
    uint32_t crc = u->crc;
    for (const uint8_t *p = u->in; p < u->in_end; p++) crc = crc >> 8 ^ u->table[(crc ^ *p) & 255];
    u->crc = crc;
    return true;
}

static inline void need(unpack_t *u, unsigned n)
{
    while (u->held < n)
    {
        uint32_t c = 0;
        if (u->in < u->in_end || refill(u)) c = *u->in++;
        else u->overrun++;
        u->hold |= c << u->held;
        u->held += 8;
    }
}

static inline uint32_t bits(unpack_t *u, unsigned n)
{
    need(u, n);
    uint32_t v = u->hold & ((1u << n) - 1);
    u->hold >>= n;
    u->held -= n;
    return v;
}

// Canonical code. fast holds symbol << 4 | length for short codes.
static bool build(code_t *c, const uint8_t *lengths, unsigned n)
{
    uint16_t at[16], next[16];
    memset(c->count, 0, sizeof(c->count));
    for (unsigned i = 0; i < n; i++) c->count[lengths[i]]++;
    c->count[0] = 0;
    int left = 1;
    unsigned code = 0;
    at[0] = next[0] = 0;
    for (unsigned i = 1; i < 16; i++)
    {
        left = left * 2 - c->count[i];
        if (left < 0) return false;
        at[i] = i > 1 ? at[i-1] + c->count[i-1] : 0;
        code = (code + c->count[i-1]) << 1;
        next[i] = code;
    }
    memset(c->fast, 0, sizeof(uint16_t) << c->bits);
    for (unsigned i = 0; i < n; i++)
    {
        unsigned len = lengths[i];
        if (!len) continue;
        c->symbol[at[len]++] = i;
        unsigned v = next[len]++;
        if (len > c->bits) continue;
        unsigned r = 0;
        for (unsigned k = 0; k < len; k++) r |= (v >> k & 1) << (len - 1 - k);
        for (; r < 1u << c->bits; r += 1u << len) c->fast[r] = i << 4 | len;
    }
    return true;
}

static int symbol(unpack_t *u, const code_t *c)
{
    need(u, 15);
    unsigned e = c->fast[u->hold & ((1u << c->bits) - 1)];
    if (e)
    {
        u->hold >>= e & 15;
        u->held -= e & 15;
        return e >> 4;
    }
    int code = 0, first = 0, index = 0;
    uint32_t hold = u->hold;
    for (unsigned len = 1; len < 16; len++, hold >>= 1)
    {
        code |= hold & 1;
        int count = c->count[len];
        if (code - count < first)
        {
            u->hold >>= len;
            u->held -= len;
            return c->symbol[index + code - first];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static bool flush(unpack_t *u)
{
    if (!u->at) return true;
    bool ok = u->sink->data(u->sink, u->made, u->window, u->at) && decoder_continue();
    u->made += u->at;
    u->at = 0;
    return ok;
}

static bool codes(unpack_t *u)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    unsigned nlit = bits(u, 5) + 257, ndist = bits(u, 5) + 1, ncode = bits(u, 4) + 4;
    if (nlit > 286 || ndist > 30) return false;
    memset(u->lengths, 0, 19);
    for (unsigned i = 0; i < ncode; i++) u->lengths[order[i]] = bits(u, 3);
    if (!build(&u->lit, u->lengths, 19)) return false;
    for (unsigned i = 0; i < nlit + ndist;)
    {
        int s = symbol(u, &u->lit);
        if (s < 0 || u->overrun > 8) return false;
        if (s < 16)
        {
            u->lengths[i++] = s;
            continue;
        }
        if (s == 16 && !i) return false;
        uint8_t v = s == 16 ? u->lengths[i-1] : 0;
        unsigned n = s == 16 ? 3 + bits(u, 2) : s == 17 ? 3 + bits(u, 3) : 11 + bits(u, 7);
        if (n > nlit + ndist - i) return false;
        while (n--) u->lengths[i++] = v;
    }
    // The tables are built in place, so keep the distances apart first.
    uint8_t dist[32];
    memcpy(dist, u->lengths + nlit, ndist);
    return u->lengths[256] && build(&u->lit, u->lengths, nlit) && build(&u->dist, dist, ndist);
}

static bool fixed(unpack_t *u)
{
    memset(u->lengths, 8, 144);
    memset(u->lengths + 144, 9, 112);
    memset(u->lengths + 256, 7, 24);
    memset(u->lengths + 280, 8, 8);
    if (!build(&u->lit, u->lengths, 288)) return false;
    memset(u->lengths, 5, 30);
    return build(&u->dist, u->lengths, 30);
}

static bool copy(unpack_t *u, uint32_t dist, uint32_t n)
{
    if (dist > u->made + u->at) return false;
    while (n)
    {
        uint32_t from = (u->at - dist) & (WINDOW - 1), to = u->at, run = n;
        if (run > WINDOW - to) run = WINDOW - to;
        if (run > WINDOW - from) run = WINDOW - from;
        if (dist == 1) memset(u->window + to, u->window[from], run);
        else
            for (uint32_t i = 0; i < run; i++) u->window[to + i] = u->window[from + i];
        u->at += run;
        n -= run;
        if (u->at == WINDOW && !flush(u)) return false;
    }
    return true;
}

static bool block(unpack_t *u)
{
    static const uint16_t base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                      67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
                                      5, 5, 5, 5, 0};
    for (;;)
    {
        int s = symbol(u, &u->lit);
        if (s < 256)
        {
            if (s < 0 || u->overrun > 8) return false;
            u->window[u->at++] = s;
            if (u->at == WINDOW && !flush(u)) return false;
            continue;
        }
        if (s == 256) return true;
        s -= 257;
        if (s >= 29) return false;
        uint32_t n = base[s] + (extra[s] ? bits(u, extra[s]) : 0);
        int t = symbol(u, &u->dist);
        if (t < 0 || t >= 30) return false;
        unsigned x = t < 4 ? 0 : (t >> 1) - 1;
        uint32_t dist = t < 4 ? t + 1 : ((2u + (t & 1)) << x) + 1 + bits(u, x);
        if (!copy(u, dist, n)) return false;
    }
}

static bool stored(unpack_t *u)
{
    bits(u, u->held & 7);
    uint32_t n = bits(u, 16), check = bits(u, 16);
    if ((n ^ check) != 0xffff) return false;
    while (n--)
    {
        u->window[u->at++] = bits(u, 8);
        if (u->overrun) return false;
        if (u->at == WINDOW && !flush(u)) return false;
    }
    return true;
}

bool psfc_unpack(decoder_t *d, uint32_t packed, uint32_t crc, psfc_sink_t *sink)
{
    unpack_t *u = malloc(sizeof(*u));
    if (!u)
    {
        snprintf(d->error, sizeof(d->error), "Out of memory");
        return false;
    }
    memset(u, 0, offsetof(unpack_t, lit_symbol));
    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t v = i;
        for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xedb88320u : 0);
        u->table[i] = v;
    }
    u->d = d;
    u->sink = sink;
    u->left = packed;
    u->crc = ~0u;
    u->lit = (code_t){.symbol = u->lit_symbol, .fast = u->lit_fast, .bits = LIT_BITS};
    u->dist = (code_t){.symbol = u->dist_symbol, .fast = u->dist_fast, .bits = DIST_BITS};
    unsigned method = bits(u, 8), flags = bits(u, 8);
    bool ok = (method & 15) == 8 && !((method << 8 | flags) % 31) && !(flags & 32), last = false;
    while (ok && !last)
    {
        last = bits(u, 1);
        unsigned type = bits(u, 2);
        ok = type == 0 ? stored(u) : type == 1 ? fixed(u) && block(u) : type == 2 ? codes(u) && block(u) : false;
        ok = ok && u->overrun <= 8;
    }
    ok = ok && flush(u);
    while (ok && u->left && refill(u)) {}   // The rest counts in the checksum
    if (ok && ~u->crc != crc) ok = false;
    if (ok) ok = sink->end(sink, u->made);
    if (!ok && !d->error[0]) snprintf(d->error, sizeof(d->error), d->io_failed ? "Read error" : "Damaged program data");
    free(u);
    return ok;
}
