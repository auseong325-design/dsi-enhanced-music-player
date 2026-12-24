// Positive numbers with a wide range for the gain calculations: m * 2^e, the top bit
// of m is set, or m is 0.
#ifndef AAC_NUM_H__
#define AAC_NUM_H__

#include <stdint.h>

typedef struct { uint32_t m; int32_t e; } num_t;

typedef struct { uint16_t inverse[128], root[128]; } num_tables_t;

void num_open(num_tables_t *t);

static inline num_t num_make(uint64_t v, int e)
{
    uint32_t hi = v >> 32;
    if (!hi)
    {
        if (!(hi = (uint32_t)v)) return (num_t){0, -4096};
        int z = __builtin_clz(hi);
        return (num_t){hi << z, e - z};
    }
    int z = __builtin_clz(hi);
    return (num_t){z ? hi << z | (uint32_t)v >> (32 - z) : hi, e + 32 - z};
}

static inline num_t num_mul(num_t a, num_t b)
{
    uint64_t p = (uint64_t)a.m * b.m;
    uint32_t m = p >> 32;
    int e = a.e + b.e + 32;
    if (!(m >> 31)) m = p >> 31, e--;
    return (num_t){m, m ? e : -4096};
}

static inline num_t num_add(num_t a, num_t b)
{
    if (a.e < b.e) { num_t t = a; a = b; b = t; }
    unsigned d = a.e - b.e;
    if (d > 31) return a;
    uint32_t s = a.m + (b.m >> d);
    if (s < a.m) return (num_t){s >> 1 | 0x80000000u, a.e + 1};
    return (num_t){s, a.e};
}

static inline int num_less(num_t a, num_t b) { return a.e != b.e ? a.e < b.e : a.m < b.m; }

// 2^63 / m for a normalized m, at most 0xffffffff
static inline uint32_t num_inverse32(const num_tables_t *t, uint32_t m)
{
    uint32_t x = (uint32_t)t->inverse[m >> 24 & 127] << 16;             // 1 / m, Q31
    for (int i = 0; i < 2; i++)
    {
        uint32_t r = 0u - (uint32_t)((uint64_t)m * x >> 32);            // 2 - m x, Q31
        uint64_t y = (uint64_t)x * r >> 31;
        x = y >> 32 ? 0xffffffffu : (uint32_t)y;
    }
    return x;
}

static inline num_t num_inverse(const num_tables_t *t, num_t a)
{
    return (num_t){num_inverse32(t, a.m), -63 - a.e};
}

static inline num_t num_root(const num_tables_t *t, num_t a)
{
    if (!a.m) return a;
    int e = a.e + 32;
    uint32_t f = a.m;
    if (e & 1) f >>= 1, e++;
    uint32_t y = (uint32_t)t->root[f >> 25] << 15;                      // 1 / sqrt(f), Q30
    for (int i = 0; i < 2; i++)
    {
        uint32_t p = (uint32_t)((uint64_t)y * y >> 32);
        uint32_t r = (3u << 28) - (uint32_t)((uint64_t)f * p >> 32);
        y = (uint32_t)((uint64_t)y * r >> 29);
    }
    return num_make((uint64_t)f * y >> 30, e / 2 - 32);
}

#endif
