// One SID, 6581 or 8580. The digital half is exact to the clock and cheap to
// run without sound. The sound comes from its events: every jump and bend of a
// waveform is drawn free of aliases at the output rate.
#ifndef SID_CHIP_H__
#define SID_CHIP_H__

#include <stdbool.h>
#include <stdint.h>

enum {
#ifdef MUSIC_NTR
    BLOCK = 128,
#else
    BLOCK = 256,                    // Output frames at once
#endif
    KERNEL = 16, DELAY = KERNEL / 2,
    BUS = BLOCK + KERNEL + 4,
    TIME = 20,                      // Fraction bits of a time in frames
};

// Bits of the control register
enum { GATE = 1, SYNC = 2, RING = 4, TEST = 8, TRI = 16, SAW = 32, PULSE = 64, NOISE = 128 };

typedef struct {
    uint32_t at;                    // Clock of phase, level and lfsr
    uint32_t phase, step;           // The accumulator and its step per clock, << 8
    uint32_t inc, inverse;          // The step per output frame, and 2^(31 + shift) / inc
    uint32_t pw;                    // << 20
    uint32_t lfsr;
    int32_t held;                   // Level that stays when no waveform is on
    uint32_t held_until, test_at;
    uint32_t due;                   // Clock of the next step of the envelope
    uint16_t period;
    uint8_t shift;
    uint8_t control, ad, sr;
    uint8_t env, state, frozen, expo, expo_period, still;  // still: no step will come
    uint8_t flip;                   // Ring modulation turns the triangle over now
    uint8_t route;                  // 0: past the filter, 1: into it, 2: nowhere
} voice_t;

typedef struct {
    voice_t voice[3];
    uint8_t regs[32];
    bool mos8580, linked;           // linked: a voice depends on another
} chip_t;

// Waveforms and curves of a model.
typedef struct { int32_t at, slope, jump, bend; } piece_t;  // slope and bend: per phase, 30 fraction bits
typedef struct {
    piece_t saw[8], tri[16];
    uint8_t saw_shift, tri_shift;   // Of the phase, to the piece
    int32_t low, high;              // Of a pulse
    int16_t noise[256];             // Upper halves of levels
    int16_t gain[256];              // Of the envelope, 14 bits
    int16_t *mixed[3];              // Triangle + saw, pulse + triangle, pulse + saw
    int32_t dc;                     // What the volume register moves without any voice. A voice: 2^26
    int32_t pole;                   // Low-pass behind the chip
    int32_t cutoff[2048];           // tan(pi f / rate), 28 fraction bits
    int32_t damp[16];               // 1 / Q, 28 fraction bits
} model_t;

typedef struct { uint16_t at; uint8_t volume, mode, route; uint16_t cutoff; } change_t;

// The analog half of a chip. Not part of a snapshot, as it settles.
typedef struct {
    int32_t bus[3][BUS];            // Voices past the filter, voices into it, jumps of the volume
    change_t now;                   // Filter and volume at the start of the block
    change_t list[BLOCK + DELAY + 4];
    int changes;
    int32_t band, low, pole, mean;
    int32_t g, k, inverse;
    uint16_t with_cutoff, with_damp;
    bool fed;                       // The filter gets something in this block
} analog_t;

// Time of a block, common to all chips.
typedef struct {
    uint32_t start;                 // Clock
    uint32_t scale;                 // Frames per clock, TIME + 16 fraction bits
    uint32_t offset;                // Time at the start
    uint32_t clocks;                // Clocks per frame, 24 fraction bits
    bool sound;
    struct { uint16_t at; int16_t gain; } env[BLOCK + 4];
} beat_t;

typedef struct { chip_t *chip; analog_t *analog; const model_t *model; beat_t *beat; } sid_t;

void model_init(model_t *m, bool mos8580, uint32_t rate, int16_t *tables);
enum { MODEL_TABLES = 3 * 8200 };   // int16_t, half of them for each octave

void sid_reset(chip_t *c, bool mos8580);
// Forgets all sound. Filter and volume are where the registers have them.
void sid_clear(const sid_t *s);
void sid_write(const sid_t *s, uint32_t clock, unsigned reg, unsigned value);
unsigned sid_read(const sid_t *s, uint32_t clock, unsigned reg);
// Goes to this clock. All chips and all reads need it at the end of a block.
void sid_run(const sid_t *s, uint32_t clock);
// Time of a clock in the block, TIME fraction bits
uint32_t sid_time(const beat_t *b, uint32_t clock);
// After sid_run with sound: adds BLOCK frames, a loud voice with 2^25 from peak to peak.
void sid_output(const sid_t *s, int32_t *out);
// True while nothing can be heard whatever time passes.
bool sid_silent(const chip_t *c);
unsigned sid_levels(const chip_t *c, const model_t *m, uint8_t *level);

#endif
