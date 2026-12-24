// Inverse MDCT for the transform codecs, 32-bit fixed point.
#ifndef IMDCT_H__
#define IMDCT_H__

#include <stdint.h>

typedef struct imdct imdct_t;

// n: length of the full output window, a power of two from 32 to 8192 or 15 times one
// from 16 to 256. free() it.
imdct_t *imdct_open(unsigned n);
// out[i] = sum of in[k] * cos(2 pi / n * (i + n/2 + 1/2) * (k + 1/2)), k < n/2,
// for the middle half of the window, i < n/2. The outer quarters mirror it:
// x[n/4-1-i] = -x[n/4+i] and x[n-1-i] = x[n/2+i]. Values keep their format and
// need 5 bits of headroom above the largest output. in and out differ.
void imdct(imdct_t *t, const int32_t *in, int32_t *out);
// Moves the factors, or for 15 times a power of two the work area, to faster memory of this
// size that outlives the transform. Returns the bytes in use, 0 if they do not fit.
unsigned imdct_move(imdct_t *t, void *to, unsigned bytes);
// Only for 15 times a power of two. Takes every stride-th value and works with shift
// more bits: the sum of all |in| << shift must stay below 2^29.
void imdct_part(imdct_t *t, const int32_t *in, unsigned stride, unsigned shift, int32_t *out);

#endif
