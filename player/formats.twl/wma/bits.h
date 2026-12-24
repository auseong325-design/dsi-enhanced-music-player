// Bit reader over big-endian words in host order, and prefix code tables.
#ifndef WMA_BITS_H__
#define WMA_BITS_H__

#include <stdbool.h>
#include <stdint.h>

enum { BITS_PAD = 4 };      // Words behind the data that must be readable

typedef struct {
    const uint32_t *w;
    uint32_t pos, end;      // Bits. pos may pass end: check bits_over()
} bits_t;

// The next 32 bits.
static inline uint32_t bits_show(const bits_t *b)
{
    const uint32_t *w = b->w + (b->pos >> 5);
    uint32_t s = b->pos & 31;
    return w[0] << s | w[1] >> 1 >> (31 - s);
}
static inline void bits_skip(bits_t *b, uint32_t n) { b->pos += n; }
// n: 1 to 32
static inline uint32_t bits_get(bits_t *b, unsigned n)
{
    uint32_t v = bits_show(b) >> (32 - n);
    b->pos += n;
    return v;
}
static inline uint32_t bits_get0(bits_t *b, unsigned n) { return n ? bits_get(b, n) : 0; }
static inline int32_t bits_signed(bits_t *b, unsigned n)
{
    int32_t v = (int32_t)bits_show(b) >> (32 - n);
    b->pos += n;
    return v;
}
static inline uint32_t bits_one(bits_t *b)
{
    uint32_t v = b->w[b->pos >> 5] << (b->pos & 31) >> 31;
    b->pos++;
    return v;
}
static inline bool bits_over(const bits_t *b) { return b->pos > b->end; }
static inline uint32_t bits_left(const bits_t *b) { return b->pos < b->end ? b->end - b->pos : 0; }

// Turns n bytes from the file into words. The buffer has room for BITS_PAD more.
void bits_swap(uint32_t *w, uint32_t bytes);
// Moves n bits to bit position at of dst. Everything behind them up to
// BITS_PAD words is cleared.
void bits_copy(uint32_t *dst, uint32_t at, bits_t *from, uint32_t n);

// Prefix codes. An entry is value << 8 | length of the whole code, or with
// bit 5 a link: offset of the next table << 8 | 32 | its index bits.
typedef uint32_t vlc_t;
enum { VLC_ROOT = 7 };

// Lengths in the order of the codes (a complete tree). value(arg, i) gives the
// 24-bit value of code i. NULL without memory.
vlc_t *vlc_build(const uint8_t *lens, unsigned n, uint32_t (*value)(const void *, unsigned), const void *arg);

static inline uint32_t vlc_find(const vlc_t *t, uint32_t show)
{
    uint32_t e = t[show >> (32 - VLC_ROOT)];
    if (__builtin_expect(e & 32, 0))
    {
        unsigned n = VLC_ROOT;
        do
        {
            show <<= n;
            n = e & 31;
            e = t[(e >> 8) + (show >> (32 - n))];
        } while (e & 32);
    }
    return e;
}
static inline uint32_t vlc_get(const vlc_t *t, bits_t *b)
{
    uint32_t e = vlc_find(t, bits_show(b));
    b->pos += e & 31;
    return e >> 8;
}

#endif
