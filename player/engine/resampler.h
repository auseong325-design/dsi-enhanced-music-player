// Rational polyphase resampler: any supported input rate -> 47.605 kHz,
// stereo, with TPDF-dithered 16-bit output.
#ifndef RESAMPLER_H__
#define RESAMPLER_H__

#include <stdbool.h>
#include <stdint.h>

#include "src_tables.h"

// Output rate: the DSi I2S interface in 47 kHz mode, or the DS mixer.
#define OUT_RATE_NUM 33513982
#ifdef MUSIC_NTR
#define OUT_RATE_DEN 1024
#else
#define OUT_RATE_DEN 704
#endif
// Whole-number rate at which synthesizers render. Passes the resampler as is.
#define SYNTH_RATE ((OUT_RATE_NUM + OUT_RATE_DEN / 2) / OUT_RATE_DEN)

// Input frames buffered internally (per channel), excluding filter history.
// The DSi takes a whole packet of HE-AAC at once.
#ifdef MUSIC_NTR
#define SRC_BLOCK 1024
#else
#define SRC_BLOCK 2048
#endif
#define SRC_MAX_TAPS 96

typedef struct {
    const src_table_t *table;
    const int32_t *coef;    // Active coefficients, Q30 (ITCM copy when it fits)
    int32_t headroom;       // Q15 gain applied before quantization
    int32_t gain_from, gain_target;  // Q15, use the split path during a ramp
    unsigned gain_remaining;
    int taps, L, M;
    int phase;              // 0..L-1
    int pos;                // Index of the first tap for the next output
    int fill;               // Frames currently in buf
    int channels;           // 1 or 2 (input); output is always stereo
    bool s16;               // Source has <= 16 bits: packed 16-bit path
    union {
        int32_t x32[2][SRC_BLOCK + SRC_MAX_TAPS];   // Q31 per channel
        uint32_t x16[SRC_BLOCK + SRC_MAX_TAPS];     // L | R << 16 (mono: L = R)
    } u;
    uint32_t rng;
    uint32_t clipped;       // Output samples that hit the int16 limits
    bool no_dither;         // Tests only: plain rounding
} resampler_t;

// Returns the table for a rate, or NULL if unsupported.
const src_table_t *resampler_find(int rate);
// A table outside src_tables.c, made on first use (src_design.twl.c). active
// is the coefficient set the running filter reads.
const src_table_t *resampler_design(int rate, const int32_t *active);
#define FAST_COEF_BYTES 12288   // Must match TABLE_BYTES in gen_src_tables.py

// bits: source bit depth. <= 16 selects the packed 16-bit path, which rounds
// Q31 input to 16 bits. headroom_q15: linear gain applied inside
// the filter (32768 = 0 dB). Returns false if the rate is unsupported.
bool resampler_init(resampler_t *rs, int rate, int channels, int bits, int32_t headroom_q15);
void resampler_set_gain(resampler_t *rs, int32_t q15);
void resampler_free(resampler_t *rs);

// Clears the filter history (after a seek or a discontinuity).
void resampler_reset(resampler_t *rs);

// Space for new input frames right now.
int resampler_input_space(const resampler_t *rs);

// Appends input frames. Samples are Q31 (full scale = 2^31), interleaved if
// stereo. count must be <= resampler_input_space(). Only one resampler may be
// active at a time (the fast coefficient buffer is shared).
void resampler_push(resampler_t *rs, const int32_t *in, int count);

// Same for s16 input (interleaved if stereo); only when rs->s16. Gives the
// same result as resampler_push() with the samples shifted left by 16.
void resampler_push16(resampler_t *rs, const int16_t *in, int count);

// Number of output frames centred on buffered input and not pulled yet.
int resampler_pending(const resampler_t *rs);
// Also return the first centre in the next segment, in units of 1/L
// source frame. It may be more than a whole frame when downsampling.
int resampler_boundary(const resampler_t *rs, uint16_t *phase);
// Appends 'count' frames of digital silence (used to flush the tail).
void resampler_push_silence(resampler_t *rs, int count);

// Produces up to max_frames interleaved stereo s16 frames. Returns the count.
int resampler_pull(resampler_t *rs, int16_t *out, int max_frames);

// The same frames in two steps, to process them in between (eq.h): the
// filter output as Q29 (s16 full scale = 2^29) interleaved stereo int32
// (mono: left copied), then headroom, dither and rounding. Pulling Q29 and
// quantizing it unchanged gives exactly what resampler_pull() gives.
int resampler_pull_q29(resampler_t *rs, int32_t *out, int max_frames);
void resampler_quantize(resampler_t *rs, const int32_t *in, int16_t *out, int frames);

// Number of output frames per input frame, as a double (for info/UI).
double resampler_ratio(const resampler_t *rs);

#endif // RESAMPLER_H__
