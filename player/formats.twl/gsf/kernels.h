#ifndef GSF_KERNELS_H__
#define GSF_KERNELS_H__

#include <stdint.h>

// Impulse at a phase of 1/64 output frame, 7 frames early. Q14.
extern const int16_t gba_step_kernel[64][16];
// Weights of 8 samples, three before the position. Q14.
extern const int16_t gba_sample_kernel[64][8];

#endif
