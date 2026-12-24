// Bit reader over a packet that was turned into native words. Reads as zero behind
// the end, up to AAC_PAD bytes.
#ifndef AAC_BITS_H__
#define AAC_BITS_H__

#include <stdint.h>

typedef struct { const uint32_t *word; uint32_t at, end; } bits_t;

static inline uint32_t bits_peek(const bits_t *b)
{
    const uint32_t *w = b->word + (b->at >> 5);
    unsigned s = b->at & 31;
    return w[0] << s | w[1] >> 1 >> (31 - s);
}

static inline uint32_t bits_get(bits_t *b, unsigned n)          // n <= 32
{
    if (b->at >= b->end || !n) return 0;
    uint32_t v = bits_peek(b) >> (32 - n);
    b->at += n;
    return v;
}

static inline int32_t bits_signed(bits_t *b, unsigned n)
{
    return n ? (int32_t)(bits_get(b, n) << (32 - n)) >> (32 - n) : 0;
}

#endif
