#include <stdlib.h>
#include <string.h>
#include "bits.h"

void bits_swap(uint32_t *w, uint32_t bytes)
{
    memset((uint8_t *)w + bytes, 0, BITS_PAD * 4 - (bytes & 3));
    for (uint32_t n = (bytes + 3) / 4; n; n--, w++) *w = __builtin_bswap32(*w);
}

void bits_copy(uint32_t *dst, uint32_t at, bits_t *from, uint32_t n)
{
    uint32_t *w = dst + (at >> 5), used = at & 31, keep = used ? *w & ~(~0u >> used) : 0;
    uint32_t total = used + n;
    // Read ahead of the source position so that the words of dst are whole.
    bits_t b = *from;
    if (n)
    {
        uint32_t first = bits_show(&b) >> used;
        b.pos += 32 - used;
        *w++ = keep | first;
        for (uint32_t left = total > 32 ? (total - 1) / 32 : 0; left; left--, b.pos += 32) *w++ = bits_show(&b);
    }
    else if (used) *w++ = keep;
    from->pos += n;
    if (total & 31) w[-1] &= ~(~0u >> (total & 31));
    memset(w, 0, BITS_PAD * 4);
}

enum { SUB = 8 };

typedef struct {
    const uint8_t *lens;
    uint32_t (*value)(const void *, unsigned);
    const void *arg;
    vlc_t *table;       // NULL while counting
    uint32_t used;
} build_t;

// The table for codes from i on that share their first prefix bits.
static uint32_t fill(build_t *b, unsigned *i, unsigned prefix, unsigned bits)
{
    uint32_t at = b->used, slots = 1u << bits;
    b->used += slots;
    for (uint32_t s = 0; s < slots;)
    {
        unsigned len = b->lens[*i] - prefix;
        if (len <= bits)
        {
            uint32_t same = 1u << (bits - len);
            if (b->table)
            {
                vlc_t e = b->value(b->arg, *i) << 8 | b->lens[*i];
                for (uint32_t k = 0; k < same; k++) b->table[at + s + k] = e;
            }
            s += same;
            ++*i;
            continue;
        }
        unsigned longest = 0;
        uint32_t share = 0;
        for (unsigned j = *i; share < 1u << 24; j++)
        {
            unsigned rest = b->lens[j] - prefix - bits;
            share += 1u << (24 - rest);
            if (rest > longest) longest = rest;
        }
        if (longest > SUB) longest = SUB;
        uint32_t link = fill(b, i, prefix + bits, longest);
        if (b->table) b->table[at + s] = link << 8 | 32 | longest;
        s++;
    }
    return at;
}

vlc_t *vlc_build(const uint8_t *lens, unsigned n, uint32_t (*value)(const void *, unsigned), const void *arg)
{
    build_t b = {.lens = lens, .value = value, .arg = arg};
    unsigned i = 0;
    fill(&b, &i, 0, VLC_ROOT);
    b.table = malloc(b.used * sizeof(vlc_t));
    if (!b.table || i != n)
    {
        free(b.table);
        return NULL;
    }
    b.used = i = 0;
    fill(&b, &i, 0, VLC_ROOT);
    return b.table;
}
