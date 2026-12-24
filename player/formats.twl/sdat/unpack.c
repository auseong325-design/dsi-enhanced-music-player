// Inflates a zlib stream piece by piece, for archives too large for memory.
#include "nds.h"
#include <stdlib.h>
#include <string.h>

enum { WINDOW = 32768, PIECE = 8192, INPUT = 4096, FAST = 10 };

typedef struct {
    uint16_t fast[1 << FAST];       // Symbol << 4 | bits, or 0
    uint16_t count[16], symbol[288];
} codes_t;

struct nds_unpack {
    uint32_t packed, taken;         // Input
    uint32_t made;                  // Output so far
    uint32_t bits;
    int held, have, at;             // Bits in bits, bytes in input
    enum { HEADER, STORED, CODED, DONE } state;
    bool last;
    uint32_t stored, length, distance;  // Rest of a stored block, or of a copy
    codes_t literal, offset;
    uint8_t input[INPUT];
    uint8_t window[WINDOW];
};

static void start(nds_unpack_t *z)
{
    z->taken = z->made = z->bits = z->stored = z->length = 0;
    z->held = z->have = z->at = 0;
    z->state = HEADER;
    z->last = false;
}

static int next_byte(nds_source_t *s, nds_unpack_t *z)
{
    if (z->at == z->have)
    {
        uint32_t n = z->packed - z->taken;
        z->have = nds_read_raw(s, z->taken, z->input, n < INPUT ? n : INPUT);
        z->taken += z->have;
        z->at = 0;
        if (z->have <= 0) { z->have = 0; return -1; }
    }
    return z->input[z->at++];
}

// Makes sure of n bits, n <= 24. Zeros follow the end of the data; false after some of them.
static bool need(nds_source_t *s, nds_unpack_t *z, int n)
{
    while (z->held < n)
    {
        int b = next_byte(s, z);
        if (b < 0) return false;
        z->bits |= (uint32_t)b << z->held;
        z->held += 8;
    }
    return true;
}

static int take(nds_source_t *s, nds_unpack_t *z, int n)
{
    if (!n) return 0;
    if (!need(s, z, n)) return -1;
    int v = z->bits & ((1u << n) - 1);
    z->bits >>= n;
    z->held -= n;
    return v;
}

static bool build(codes_t *c, const uint8_t *length, int n)
{
    uint16_t start[16];
    memset(c, 0, sizeof(*c));
    for (int i = 0; i < n; i++) c->count[length[i]]++;
    c->count[0] = 0;
    int left = 1;
    start[1] = 0;
    for (int i = 1; i < 16; i++)
    {
        left = left * 2 - c->count[i];
        if (left < 0) return false;
        if (i < 15) start[i + 1] = start[i] + c->count[i];
    }
    for (int i = 0; i < n; i++) if (length[i]) c->symbol[start[length[i]]++] = i;
    unsigned code = 0, at = 0;
    for (int bits = 1; bits <= FAST; bits++, code <<= 1)
        for (int i = 0; i < c->count[bits]; i++, code++, at++)
        {
            unsigned turned = 0;
            for (int k = 0; k < bits; k++) turned |= (code >> k & 1) << (bits - 1 - k);
            for (unsigned k = turned; k < 1 << FAST; k += 1u << bits) c->fast[k] = c->symbol[at] << 4 | bits;
        }
    return true;
}

static int symbol(nds_source_t *s, nds_unpack_t *z, const codes_t *c)
{
    if (z->held < 15) need(s, z, 15);       // Fewer are fine at the end
    unsigned e = c->fast[z->bits & ((1 << FAST) - 1)];
    if (e && (int)(e & 15) <= z->held)
    {
        z->bits >>= e & 15;
        z->held -= e & 15;
        return e >> 4;
    }
    int code = 0, first = 0, index = 0;
    for (int n = 1; n < 16 && n <= z->held; n++)
    {
        code |= z->bits >> (n - 1) & 1;
        int count = c->count[n];
        if (code - count < first)
        {
            z->bits >>= n;
            z->held -= n;
            return c->symbol[index + code - first];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static bool tables(nds_source_t *s, nds_unpack_t *z, bool fixed)
{
    uint8_t length[320];
    if (fixed)
    {
        for (int i = 0; i < 288; i++) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        memset(length + 288, 5, 32);
        return build(&z->literal, length, 288) && build(&z->offset, length + 288, 30);
    }
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int literals = take(s, z, 5), offsets = take(s, z, 5), n = take(s, z, 4);
    if (literals < 0 || offsets < 0 || n < 0 || literals > 29 || offsets > 29) return false;
    literals += 257;
    offsets += 1;
    memset(length, 0, 19);
    for (int i = 0; i < n + 4; i++)
    {
        int v = take(s, z, 3);
        if (v < 0) return false;
        length[order[i]] = v;
    }
    if (!build(&z->literal, length, 19)) return false;
    for (int i = 0; i < literals + offsets;)
    {
        int v = symbol(s, z, &z->literal);
        if (v < 0) return false;
        if (v < 16) { length[i++] = v; continue; }
        int value = 0, times;
        if (v == 16)
        {
            if (!i) return false;
            value = length[i - 1];
            times = 3 + take(s, z, 2);
        }
        else times = v == 17 ? 3 + take(s, z, 3) : 11 + take(s, z, 7);
        if (times < 3 || i + times > literals + offsets) return false;
        memset(length + i, value, times);
        i += times;
    }
    if (!length[256]) return false;
    return build(&z->offset, length + literals, offsets) && build(&z->literal, length, literals);
}

static const uint16_t length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                         67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t length_bits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t far_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};

// The common case of a coded block: short codes, input at hand, no turn of the
// window. Leaves everything else to more(), at a symbol it has not touched.
static uint32_t coded(nds_unpack_t *z, uint32_t made, uint32_t stop)
{
    const uint8_t *p = z->input + z->at, *end = z->input + z->have - 8;
    uint8_t *const w = z->window, *out = w + made % WINDOW, *const from = out;
    // A copy can go past stop by its length.
    uint32_t room = WINDOW - made % WINDOW;
    if (room > stop - made + 258) room = stop - made + 258;
    uint8_t *const last = out + room - 258;
    uint32_t bits = z->bits;
    int held = z->held;
    const uint16_t *const literal = z->literal.fast, *const offset = z->offset.fast;
    while (p <= end && out < last)
    {
        while (held <= 24) bits |= (uint32_t)*p++ << held, held += 8;
        unsigned e = literal[bits & ((1 << FAST) - 1)];
        if (!e) break;
        if (e < 256 << 4)
        {
            bits >>= e & 15, held -= e & 15;
            *out++ = e >> 4;
            e = literal[bits & ((1 << FAST) - 1)];
            if (!e || e >= 256 << 4) continue;
            bits >>= e & 15, held -= e & 15;
            *out++ = e >> 4;
            continue;
        }
        // A length: 10 bits and 5 more, then an offset of 10 and 13 more.
        unsigned v = (e >> 4) - 257;
        if (v >= 29) break;
        uint32_t ahead = bits >> (e & 15);
        int left = held - (e & 15);
        unsigned length = length_base[v] + (ahead & ((1u << length_bits[v]) - 1));
        ahead >>= length_bits[v];
        left -= length_bits[v];
        const uint8_t *q = p;
        while (left <= 24) ahead |= (uint32_t)*q++ << left, left += 8;
        e = offset[ahead & ((1 << FAST) - 1)];
        v = e >> 4;
        if (!e || v >= 30) break;
        ahead >>= e & 15;
        left -= e & 15;
        unsigned extra = v < 4 ? 0 : (v >> 1) - 1, back = far_base[v] + (ahead & ((1u << extra) - 1));
        if (back > made + (out - from)) break;
        bits = ahead >> extra;
        held = left - extra;
        p = q;
        uint32_t at = out - w;
        if (back <= at)
        {
            const uint8_t *s = out - back;
            do *out++ = *s++; while (--length);
        }
        else
        {
            at = at + WINDOW - back;
            do *out++ = w[at++ % WINDOW]; while (--length);
        }
    }
    z->at = p - z->input;
    z->bits = bits;
    z->held = held;
    return made + (out - from);
}

// Up to PIECE more bytes into the window. False at the end or in damaged data.
static bool more(nds_source_t *s, nds_unpack_t *z)
{
    uint32_t made = z->made, stop = made + PIECE;
    uint8_t *w = z->window;
    while ((int32_t)(stop - made) > 0 && z->state != DONE)
    {
        if (z->length)
        {
            uint32_t n = z->length < stop - made ? z->length : stop - made, back = z->distance;
            z->length -= n;
            for (; n; n--, made++) w[made % WINDOW] = w[(made - back) % WINDOW];
            continue;
        }
        if (z->state == HEADER)
        {
            if (z->last) { z->state = DONE; break; }
            if (!made && !z->held && z->taken == 0)
            {
                int a = take(s, z, 8), b = take(s, z, 8);
                if (a < 0 || b < 0 || (a & 15) != 8 || (a << 8 | b) % 31 || b & 32) { z->state = DONE; break; }
            }
            int head = take(s, z, 3);
            z->last = head & 1;
            if (head < 0 || head >> 1 == 3) z->state = DONE;
            else if (head >> 1)
                z->state = tables(s, z, head >> 1 == 1) ? CODED : DONE;
            else
            {
                take(s, z, z->held & 7);
                int n = take(s, z, 16), inverse = take(s, z, 16);
                z->stored = n;
                z->state = n < 0 || inverse < 0 || (n ^ inverse) != 0xffff ? DONE : STORED;
            }
        }
        else if (z->state == STORED)
        {
            // Whole bytes from the input first.
            uint32_t n = z->have - z->at, turn = WINDOW - made % WINDOW;
            if (n > z->stored) n = z->stored;
            if (n > stop - made) n = stop - made;
            if (n > turn) n = turn;
            if (n && !z->held)
            {
                memcpy(w + made % WINDOW, z->input + z->at, n);
                z->at += n;
                z->stored -= n;
                made += n;
                if (z->stored) continue;
            }
            for (; z->stored && made != stop && (z->held || z->at == z->have); z->stored--)
            {
                int b = take(s, z, 8);
                if (b < 0) { z->state = DONE; break; }
                w[made++ % WINDOW] = b;
            }
            if (!z->stored && z->state == STORED) z->state = HEADER;
        }
        else
        {
            made = coded(z, made, stop);
            if ((int32_t)(stop - made) <= 0) break;
            int v = symbol(s, z, &z->literal);
            if (v < 0) z->state = DONE;
            else if (v < 256) w[made++ % WINDOW] = v;
            else if (v == 256) z->state = HEADER;
            else
            {
                v -= 257;
                int extra = v < 29 ? take(s, z, length_bits[v]) : -1, far = symbol(s, z, &z->offset);
                int more_far = far >= 0 && far < 30 ? take(s, z, far < 4 ? 0 : (far >> 1) - 1) : -1;
                if (extra < 0 || more_far < 0 || (uint32_t)(far_base[far] + more_far) > made) { z->state = DONE; break; }
                z->length = length_base[v] + extra;
                z->distance = far_base[far] + more_far;
            }
        }
    }
    bool moved = made != z->made;
    z->made = made;
    return moved;
}

bool nds_unpack_open(nds_source_t *s, uint32_t packed)
{
    s->unpack = malloc(sizeof(nds_unpack_t));
    if (!s->unpack) return false;
    s->unpack->packed = packed;
    start(s->unpack);
    return true;
}

uint32_t nds_unpack_read(nds_source_t *s, uint32_t at, uint8_t *dst, uint32_t n)
{
    nds_unpack_t *z = s->unpack;
    uint32_t got = 0;
    if (z->made > WINDOW && at < z->made - WINDOW) start(z);
    while (got < n)
    {
        uint32_t from = at + got;
        if (from >= z->made)
        {
            if (!decoder_continue() || !more(s, z)) break;
            continue;
        }
        uint32_t take = z->made - from, place = from % WINDOW;
        if (take > n - got) take = n - got;
        if (take > WINDOW - place) take = WINDOW - place;
        memcpy(dst + got, z->window + place, take);
        got += take;
    }
    return got;
}
