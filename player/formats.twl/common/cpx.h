// Complex numbers of 32 bits
#ifndef CPX_H__
#define CPX_H__

#include <stdint.h>

typedef struct { int32_t re, im; } cpx_t;

// The high word doubled, plus one half of the lost bits. Without the added one the
// roundings of a transform add up in its first output.
#ifdef __arm__
#define CMUL(re_, im_, a_, b_, c_, s_) do { \
    int32_t lo_, x_ = (a_), y_ = (b_), r_, i_; \
    __asm__("smull %[lo], %[r], %[x], %[c]\n\trsb %[r2], %[y], #0\n\tsmlal %[lo], %[r], %[r2], %[s]\n\t" \
            "smull %[lo], %[i], %[x], %[s]\n\tsmlal %[lo], %[i], %[y], %[c]" \
            : [lo] "=&r" (lo_), [r] "=&r" (r_), [i] "=&r" (i_), [r2] "=&r" (tmp_) \
            : [x] "r" (x_), [y] "r" (y_), [c] "r" (c_), [s] "r" (s_)); \
    (re_) = r_ << 1 | 1; (im_) = i_ << 1 | 1; } while (0)
#define CMUL_TEMP int32_t tmp_
#else
#define CMUL(re_, im_, a_, b_, c_, s_) do { \
    int64_t x_ = (a_), y_ = (b_); \
    int32_t r_ = (int32_t)((x_ * (c_) - y_ * (s_)) >> 32) << 1 | 1, i_ = (int32_t)((x_ * (s_) + y_ * (c_)) >> 32) << 1 | 1; \
    (re_) = r_; (im_) = i_; } while (0)
#define CMUL_TEMP (void)0
#endif

#endif
