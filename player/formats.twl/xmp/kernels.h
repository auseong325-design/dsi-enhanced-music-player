// Inner loops of the mixer: kernels.s on the consoles, kernels.c elsewhere.
#ifndef XMP_KERNELS_H
#define XMP_KERNELS_H

#include <stdint.h>

typedef struct {
    uint32_t frac, step_frac;   // Position and step below the binary point
    int32_t step;               // Whole samples per frame, negative for reverse
    const int16_t *table;       // Interpolation coefficients
} mix_run_t;

typedef struct {
    int32_t l, r;               // Volume, 16.16
    int32_t inc_l, inc_r;       // Per frame
} mix_ramp_t;

typedef struct {
    int32_t y[2];               // The last two outputs
    int32_t a0, b1;             // -a0 and b1 in Q31
} mix_filter_t;

// Interpolation: n frames from p on, at most 511. A 16-bit full scale sample becomes 2^29.
typedef void mix_fetch_t(int32_t *out, const void *p, const mix_run_t *run, int n);
mix_fetch_t xmp_linear8, xmp_linear16, xmp_spline8, xmp_spline16, xmp_sinc8, xmp_sinc16;

// The same, added to interleaved stereo at once. volume: left in the low half,
// right in the high half. Returns the last sample before the volume.
typedef int32_t mix_direct_t(int32_t *out, const void *p, const mix_run_t *run, int n, uint32_t volume);
mix_direct_t xmp_linear8_mix, xmp_linear16_mix, xmp_spline8_mix, xmp_spline16_mix;

// Two pole resonant filter in place, or added to stereo like above.
void xmp_filter(int32_t *buf, int n, mix_filter_t *f);
int32_t xmp_filter_mix(int32_t *out, const int32_t *in, int n, uint32_t volume, mix_filter_t *f);

// Adds a mono run to interleaved stereo.
void xmp_mix(int32_t *out, const int32_t *in, int n, uint32_t volume);
void xmp_mix_ramp(int32_t *out, const int32_t *in, int n, mix_ramp_t *v);

extern const int16_t xmp_spline[], xmp_sinc_full[], xmp_sinc_mid[], xmp_sinc_low[];

#endif
