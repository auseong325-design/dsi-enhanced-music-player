// Rational polyphase resampler tables (generated, see tools/gen_src_tables.py).
#ifndef SRC_TABLES_H__
#define SRC_TABLES_H__

#include <stdint.h>

typedef struct {
    int32_t rate;       // Input sample rate (Hz)
    int16_t L;          // Output phases: out/in = L/M
    int16_t M;          // Input advance per output sample, in 1/L units
    int16_t taps;       // Taps per phase
    int32_t fpass;      // Passband edge (Hz), informational
    int32_t fstop;      // Stopband edge (Hz), informational
    const int32_t *coef; // (L/2 + 1) * taps coefficients, Q30, phase-major:
                         // phases 0..L/2; phase L-p is phase p reversed
} src_table_t;

extern const src_table_t src_tables[];
extern const int src_table_count;

#endif // SRC_TABLES_H__
