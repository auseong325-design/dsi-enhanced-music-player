// The inner loops of spectral band replication over the bands of a slot
#ifndef BANDS_H__
#define BANDS_H__

#define BANDS_LOW 36            // Distance of the slots of the low bands

#ifndef __ASSEMBLER__
#include "../common/cpx.h"

// y = x + f0 * (x of the slot before) + f1 * (the one before that). f: pairs of real and
// imaginary part in Q13.
void bands_predict(cpx_t *y, const cpx_t *x, const uint32_t (*f)[2], unsigned count);
// Adds the energy of each band.
void bands_energy(uint64_t *sum, const cpx_t *x, unsigned count);
// y = x * gain + hiss * noise. gain: factor in the upper half, shift to the left in the low byte.
void bands_level(cpx_t *y, const cpx_t *x, const int32_t *gain, const int32_t *hiss, const int16_t (*noise)[2], unsigned count);
#endif

#endif
