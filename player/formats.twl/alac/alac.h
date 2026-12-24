// Apple Lossless packets to samples. No container: see m4a and caf.
#ifndef ALAC_H__
#define ALAC_H__

#ifndef __ASSEMBLER__
#include <stdint.h>

typedef struct alac alac_t;

// cookie: the ALACSpecificConfig, 24 bytes or more, also inside 'frma' and
// 'alac' atoms. NULL if it makes no sense or memory is short.
// *channels: what alac_decode writes, 1 or 2. *bits: significant bits of that,
// 24 for a mix of 16 bit channels. *rate can be 0, then only the container
// knows it.
alac_t *alac_open(const uint8_t *cookie, uint32_t bytes, uint32_t *rate, unsigned *channels, unsigned *bits, unsigned *frame_length);
// One packet to interleaved Q31, at most frame_length frames. More than two
// channels are mixed to stereo. The packet needs 8 readable bytes behind it,
// their value does not matter. Returns the frames, or < 0 for a corrupt packet.
int alac_decode(alac_t *a, const uint8_t *packet, uint32_t bytes, int32_t *out);
void alac_close(alac_t *a);

// --- Between alac.c and alac_arm.s, which relies on the offsets ---------------

typedef struct { const uint8_t *data; uint32_t pos, end; } alac_bits_t;     // In bits
typedef struct { uint32_t mb, pb, kb, width; } alac_rice_t;

// count residuals. < 0: a zero run is longer than that. Data behind the end
// reads as anything, so compare pos with end afterwards.
int alac_rice(alac_bits_t *b, int32_t *out, int count, const alac_rice_t *r);
// Adaptive prediction in place. x: the order + 1 samples before the first
// residual, up to end. coef: oldest first, changed in place. order: 4..8.
void alac_lpc(int32_t *x, const int32_t *end, int32_t *coef, int order, int up, int shift);
#endif

#endif
