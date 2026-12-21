// Ten-band graphic equalizer on the resampler's Q29 output (before the
// headroom gain, dither and rounding to 16 bits).
//
// Each band is a peaking biquad (tools/gen_eq_tables.py), direct form I with
// a 64-bit accumulator and first-order error feedback (the truncated bits
// of each output are added to the next one). The preamp accounts for
// overlapping boosts. Live edits crossfade two independent filter banks.
// A flat, settled chain bypasses this module and remains bit-exact.
#ifndef EQ_H__
#define EQ_H__

#include <stdbool.h>
#include <stdint.h>

#define EQ_BANDS 10
#define EQ_MIN_DB (-12)
#define EQ_MAX_DB 12
#define EQ_STEPS (EQ_MAX_DB - EQ_MIN_DB + 1)

#define EQ_INTERVALS 72
#define EQ_BLOCK 64

typedef struct {
    int8_t gain[EQ_BANDS];
    int32_t pre;
    int32_t st[EQ_BANDS][2][5];
} eq_bank_t;

typedef struct {
    int8_t gain[EQ_BANDS];              // Latest request, coalesced during a fade
    int32_t pre_target;                 // Q30
    eq_bank_t bank[2];
    unsigned current, fade;
    bool pending;
    int32_t mix[2 * EQ_BLOCK];
} eq_t;

typedef struct {
    const char *name;
    int8_t gain[EQ_BANDS];
} eq_preset_t;

extern const int32_t eq_coef[EQ_BANDS][EQ_STEPS][5];
extern const uint8_t eq_envelope[EQ_BANDS][EQ_MAX_DB][EQ_INTERVALS];
extern const uint16_t eq_preamp_q15[481];

// Built-in presets; the first is flat.
extern const eq_preset_t eq_presets[];
extern const int eq_preset_count;
// Short band labels ("31", "63", ... "16k").
extern const char *const eq_band_label[EQ_BANDS];

void eq_init(eq_t *eq);
// New gains (clamped to EQ_MIN_DB..EQ_MAX_DB); smooth while playing.
void eq_set(eq_t *eq, const int8_t gain[EQ_BANDS]);
// True while the EQ changes the signal (a band on or settling, preamp not 1).
bool eq_active(const eq_t *eq);
// Clears the history (after a seek, a flush or a new stream) and finishes
// any settling or ramp at once.
void eq_reset(eq_t *eq);
// In place, interleaved stereo Q29 frames. channels == 1: only the left
// samples are processed (the right ones are ignored).
void eq_process(eq_t *eq, int32_t *buf, int frames, int channels);

#endif // EQ_H__
