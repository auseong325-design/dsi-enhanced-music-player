#ifndef TRIG_H__
#define TRIG_H__

#include <stdint.h>

void sincos31(uint32_t phase, int32_t *sine, int32_t *cosine);

// a * b for Q31 factors
static inline int32_t mul31(int32_t a, int32_t b) { return (int32_t)((int64_t)a * b >> 32) << 1; }

#endif
