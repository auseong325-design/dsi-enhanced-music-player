// Inverse MDCT in 32-bit fixed point for sine windows of 64 to 8192 samples.
#ifndef WMA_MDCT_H__
#define WMA_MDCT_H__

#include <stdbool.h>
#include <stdint.h>

enum { MDCT_MIN = 6, MDCT_MAX = 13 };

typedef struct {
    int32_t *window[MDCT_MAX + 1];  // cos, sin of (2i+1)/4n pi
    int32_t *rotate[MDCT_MAX + 1];  // cos, sin of (8i+1)/8n pi and (8i+7)/8n pi
    int32_t *twiddle[2];            // Radix-4 passes of FFT sizes 4^k and 2 * 4^k
    uint16_t *reverse;
    int reverse_bits;
    void *memory;
} mdct_t;

// Tables for blocks of 1 << low to 1 << high samples.
bool mdct_open(mdct_t *m, int low, int high);
void mdct_close(mdct_t *m);

// Cosine and sine in Q31. A full turn is 2^32.
void mdct_turn(uint32_t angle, int32_t *cosine, int32_t *sine);

// The middle half of the inverse transform of n = 1 << bits coefficients:
//   out[n-1-j] = -sum(in[k] * cos(pi / n * (j + 1/2) * (k + 1/2))) / 4
// Both arrays hold n values, word aligned, and do not overlap.
void mdct_half(const mdct_t *m, int bits, const int32_t *in, int32_t *out);
// Joins two blocks. at points to n = 1 << bits samples around their border,
// the overlap of the smaller block.
void mdct_window(const mdct_t *m, int bits, int32_t *at);

// 32-bit samples to full scale with saturation.
void mdct_store1(int32_t *out, const int32_t *a, int n);
void mdct_store2(int32_t *out, const int32_t *a, const int32_t *b, int n);
// The low halves next to each other. out is word aligned.
void wma_pack16(int16_t *out, const int32_t *a, const int32_t *b, int n);
enum { MDCT_SHIFT = 4 };    // Bits of headroom in out[] and in mdct_store

#endif
