// Positive numbers with 32 significant bits for gains.
#ifndef WMA_NUM_H__
#define WMA_NUM_H__

#include <stdint.h>

typedef struct { uint32_t m; int32_t x; } num_t;    // m 2^(x-32), m from 2^31 on, or 0

num_t num_of(uint64_t v);
num_t num_mul(num_t a, num_t b);
num_t num_div(num_t a, num_t b);    // 0 for a division by zero
num_t num_sqrt(num_t a);
num_t num_db(int db);               // 10^(db/20)
uint32_t num_fixed(num_t a, int bits);  // With this many fraction bits, below 2^32
static inline num_t num_scale(num_t a, int bits) { return (num_t){a.m, a.x + bits}; }

#endif
