// SoundFont style synthesizer in fixed point. Internal header of formats.twl/midi.
#ifndef MIDI_SYNTH_H__
#define MIDI_SYNTH_H__

#include <stdbool.h>
#include <stdint.h>
#include "decoder.h"
#include "resampler.h"

// Units. Levels and frequencies are logarithms to base 2, Q16: 65536 is an
// octave, or 6.02 dB of attenuation.
#define CENTS(c) ((int32_t)(c) * 55924 >> 10)       // 65536 / 1200
#define CENTIBELS(c) ((int32_t)(c) * 34832 >> 5)    // 65536 / 60.206

enum {
    BLOCK = 64,             // Frames per control step
    CHANNELS = 32,
    DELAY = 12,             // Frames of latency of the half rate path
#ifdef MUSIC_NTR
    VOICES = 40, BUDGET = 1024 * 1024,
    CYCLES = 67027964 / SYNTH_RATE * BLOCK,
#else
    VOICES = 64, BUDGET = 6 * 1024 * 1024,
    CYCLES = 134055928 / SYNTH_RATE * BLOCK,
#endif
    SPARE = 12,             // Voices that only fade out
    GUARD = 40,             // Samples after the end or the loop of each sample
    LEAD = 4,               // Samples before the start
    VOLUME = 11,            // Shift from the sums to 16 bits
    TAPS4 = 128, TAPS8 = 240,       // Words of the interpolation tables
};

// Tables (tools/gen_tables.py)
extern const uint32_t midi_tap4[TAPS4], midi_tap8[TAPS8], midi_exp2[257];
extern const uint16_t midi_concave[128], midi_sine[129];
extern const int16_t midi_half[6];

uint32_t midi_log2(uint32_t v);                     // Q16
uint32_t midi_gain(uint32_t attenuation);           // 2^-x, Q31

// --- Banks -------------------------------------------------------------------

// Parameters of a region: generators of the SoundFont standard that a voice
// reads, with preset and instrument already added up. The order is part of
// the file format of the built-in bank.
enum {
    P_ROOT,                 // Key
    P_TUNE,                 // Cents
    P_SCALE,                // Cents per key
    P_ATTENUATION,          // cB
    P_PAN,                  // -500..500
    P_CUTOFF, P_Q,          // Cents, cB
    P_VDELAY, P_VATTACK, P_VHOLD, P_VDECAY, P_VSUSTAIN, P_VRELEASE,     // Timecents, sustain in cB
    P_VSLOPE,               // Decay time below the sustain level, 32767: none
    P_VKEYHOLD, P_VKEYDECAY,
    P_MDELAY, P_MATTACK, P_MHOLD, P_MDECAY, P_MSUSTAIN, P_MRELEASE,     // sustain in 0.1%
    P_MKEYHOLD, P_MKEYDECAY,
    P_MPITCH, P_MCUTOFF,    // Depths of the modulation envelope
    P_LDELAY, P_LRATE, P_LPITCH, P_LCUTOFF, P_LVOLUME,                  // Modulation LFO
    P_BDELAY, P_BRATE, P_BPITCH,                                        // Vibrato LFO
    P_REVERB, P_CHORUS,     // 0.1%
    P_VELOCITY, P_VELCUTOFF,        // Amounts of the default modulators
    P_WHEEL, P_TOUCH,
    P_START,                // First sample, in 1/1000 of the data
    PARAMS
};
extern const int16_t midi_defaults[PARAMS];

typedef struct {
    uint16_t source, amount_source;
    int16_t amount;
    uint8_t to;             // P_*
    uint8_t absolute;
} modulator_t;

typedef struct {
    const int16_t *data;    // NULL: could not be loaded
    uint32_t end, loop;     // Samples. A loop runs from end - loop to end
    uint32_t full;          // With more data after the loop: all samples, else 0
    int32_t rate;           // log2(sampling rate / SYNTH_RATE), Q16
} sample_t;

enum { LOOP = 1, UNTIL_RELEASE = 2 };
typedef struct {
    uint8_t key_low, key_high, vel_low, vel_high;
    uint8_t mode, exclusive;
    uint8_t key, velocity;  // Fixed values, 0xff: as played
    uint16_t sample;
    uint16_t mods, first_mod;
    int16_t p[PARAMS];
} region_t;

typedef struct {
    uint8_t bank, program;  // bank 128: drums
    uint16_t first, count;
} preset_t;

// What a song plays. Collected in a dry run before the bank is loaded.
typedef struct {
    uint8_t bank, program;
    uint16_t velocities;    // One bit for 8 steps
    uint32_t keys[4];
} want_t;

typedef struct {
    preset_t *preset;
    region_t *region;
    modulator_t *mod;
    sample_t *sample;
    unsigned presets, regions, mods, samples;
    int16_t **block;        // Allocations of sample data
    unsigned blocks;
    uint32_t bytes;         // Sample data held
} bank_t;

// Both loaders add what the song wants. Presets the SoundFont has are taken
// out of the list, the rest comes from the built-in bank.
bool bank_built_in(bank_t *b, want_t *want, unsigned wants);
bool bank_soundfont(bank_t *b, const char *path, want_t *want, unsigned *wants);
void bank_free(bank_t *b);
// With the usual fallbacks: the capital tone, the standard drum kit.
const preset_t *bank_pick(const bank_t *b, unsigned bank, unsigned program);

// Shared by the loaders. The next preset, bank and program, in the order of
// the fallbacks. step counts from 0, false after the last.
bool bank_fallback(unsigned step, unsigned *bank, unsigned *program);
// Turns an entry of the want list into one for a preset that exists. The list
// may get shorter. Returns false if the entry was merged into an earlier one.
bool want_change(want_t *want, unsigned *wants, unsigned i, unsigned bank, unsigned program);
static inline bool want_region(const want_t *w, unsigned key_low, unsigned key_high, unsigned vel_low, unsigned vel_high)
{
    if (vel_low > vel_high || !(w->velocities >> (vel_low >> 3) << (vel_low >> 3) & (0xffff >> (15 - (vel_high >> 3))))) return false;
    for (unsigned k = key_low; k <= key_high && k < 128; k++) if (w->keys[k >> 5] >> (k & 31) & 1) return true;
    return false;
}
// New entries at the end of the lists. NULL: no memory.
preset_t *bank_preset(bank_t *b, unsigned bank, unsigned program);
region_t *bank_region(bank_t *b);
modulator_t *bank_modulator(bank_t *b);
sample_t *bank_sample(bank_t *b);

// A sample to load: end samples, the last loop of them repeat. With full more
// follow after the loop. halvings: octaves to take off its rate.
typedef struct {
    uint32_t end, loop, full, rate;         // rate in Hz
    uint32_t start;                         // For the reader
    uint8_t halvings;
    bool cut;                               // Shortened. The reader has more after the end
    uint32_t size;                          // For bank_fit: bytes now
} pcm_t;
typedef bool pcm_read_t(void *from, uint32_t at, int16_t *out, unsigned n);
uint32_t bank_size(const pcm_t *p);         // Bytes in memory
// Takes rate and length away until all of them fit into bytes.
void bank_fit(pcm_t *p, unsigned count, uint32_t bytes);
bool bank_load(bank_t *b, sample_t *s, const pcm_t *p, pcm_read_t *read, void *from);

// --- Voices ------------------------------------------------------------------

typedef struct {
    // Read by mix_arm.s
    uint32_t part;          // Fraction of the position
    uint32_t step;          // Fraction of the step
    uint32_t skip;          // Whole samples of the step, in bytes
    int32_t gain;           // Q31
    const int16_t *at;      // Sample at the integer position
    int32_t low, band;      // Filter
    int32_t coef;           // Q14: -damping, half the frequency squared << 16
    int32_t slope;          // Of the gain, per 4 frames
    // The rest of what most blocks need
    uint32_t bus;           // Voices with equal values share a bus. Low byte: pan
    uint8_t ahead;          // Blocks the envelopes and the gain are worked out for, and EASY
    bool filter;

    const int16_t *end;     // Loop end, or the end of the data
    uint32_t loop;          // Samples, 0 for none
    const region_t *region;
    uint32_t age;           // Frames
    uint32_t note, serial;  // Of the note on, of the channel at the last update
    uint8_t channel, key, velocity;
    uint8_t state;          // V_*
    bool down, held;        // Key held, sustain or sostenuto pedal
    bool pending;           // Release as soon as the shortest time is over
    bool half, soft, fresh, moving;
    uint8_t waves;          // Blocks between two looks at the LFOs, 0: none in use
    bool swept;             // The modulation envelope moves
    bool listed;            // In synth_t.order
    bool last;              // Too quiet from here on
    uint8_t pan;            // Moves to pan_to, 64 is the centre
    uint8_t pan_to;
    uint8_t start;          // Frames of the first block without sound
    uint8_t stage;          // Volume envelope: linear attack, then attenuation in units, Q10
    uint32_t left, keep;    // Frames of the stage, and of the hold stage
    uint32_t level, level_step;
    uint32_t drop, drop_step, sustain, slope_step, release_step;
    uint8_t mstage;         // Modulation envelope, Q30
    uint32_t mleft, mkeep;
    uint32_t mvalue, mattack, mdecay, msustain, mrelease;
    uint32_t brate, bdelay, lrate, ldelay;  // LFOs: phase per frame, frames before the start
    int32_t fixed_level, fixed_pitch;   // Attenuation and pitch without the moving parts
    int32_t cutoff, resonance, ring;    // log2(cutoff / rate), 1 / 2Q and sqrt(1 - 1 / 4Q^2) in Q16
    int32_t cutoff_now;
    int32_t bpitch, lpitch, mpitch, lcutoff, mcutoff, lvolume;  // Depths in units
    int32_t glide, glide_step;          // Portamento, in units and units per block
} voice_t;

enum { V_FREE, V_ON, V_FADING };
enum { EASY = 128 };        // In ahead: neither the end of the sample nor of the voice comes before

typedef struct {
    uint8_t cc[128];
    uint8_t program, pressure;
    uint8_t drums;          // 0: melodic, 1 or 2: drum map
    uint8_t mono, last_key;
    bool rpn_on, nrpn_on;
    bool sweeps;            // Has moved the filter
    int16_t bend;           // -8192..8191
    int16_t bend_range;     // Cents
    int16_t coarse, fine;   // Tuning in semitones and cents
    int8_t scale[12];       // Cents
    int8_t vib_rate, vib_depth, vib_delay, cutoff, resonance, attack, decay, release;   // -64..63
    const preset_t *preset;
    uint32_t serial;        // Counts changes that reach sounding voices
    int32_t gain;           // Q15, moves to the value of volume and expression
    int32_t gain_to;
    uint8_t view, view_drop;        // 0..127 in steps of 0.38 dB
} chan_t;

typedef struct {
    int8_t pitch;           // Semitones
    uint8_t level, pan, reverb, chorus;     // 0..127
} drum_t;

typedef struct {
    uint32_t at;            // Frame of the note
    uint8_t channel, key, velocity;
    bool pedal;             // Released, but the pedal is down
} held_t;

struct fx;
typedef struct {
    bank_t bank;
    chan_t chan[CHANNELS];
    voice_t voice[VOICES + SPARE];
    uint8_t order[VOICES + SPARE];
    unsigned sounding;      // Entries of order
    bool reorder;
    bool touched;           // Something happened to the voices since the last look at all of them
    uint32_t moves;         // Channels whose gain has a new value to go to
    uint8_t mode;           // GM, GS, XG, MT-32
    uint8_t master;         // 0..127
    int16_t transpose;      // Cents
    drum_t drum[2][128];
    struct fx *fx;
    int32_t limit;          // Gain of the limiter, Q15
    want_t *want;           // Not NULL: dry run
    unsigned wants, wants_room;
    bool silent;            // Fast forward: voices move on without sound
    held_t *held;           // Not NULL: only note which keys are down
    unsigned holds;
    uint32_t now;           // First frame of the block
    int32_t tail[2 * DELAY], half_tail[2 * DELAY];
    int quality;            // Taps of the interpolator now: 4 or 8
    bool warm;              // The half rate path has signal
    uint8_t sends;          // Effect inputs with signal in this block
    uint32_t note;          // Counts note on events
    unsigned most;          // Voices at the same time
    uint8_t reverb_type, reverb_time, reverb_level, chorus_type, chorus_level;
    bool effects;           // Settings changed
} synth_t;

enum { M_GM, M_GS, M_XG, M_MT32 };
enum { HOLDS = 128 };

void synth_reset(synth_t *s, unsigned mode);
void synth_event(synth_t *s, unsigned kind, unsigned channel, unsigned a, unsigned b, unsigned offset);
void synth_exclusive(synth_t *s, unsigned port, const uint8_t *p, unsigned n);
void synth_release_all(synth_t *s);
void synth_stop(synth_t *s);
// Starts the notes of the held list with the age they have now.
void synth_restart(synth_t *s);
// One block of stereo sound, nothing while s->silent. taps: midi_tap4 in fast memory.
void synth_block(synth_t *s, int16_t *out, const uint32_t *taps);
unsigned synth_active(const synth_t *s);

// --- Mixing (mix.c, mix_arm.s) -------------------------------------------------

typedef void mix_t(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps);
mix_t midi_mix4, midi_mix4f, midi_mix8, midi_mix8f;
// frames is a multiple of 4 in all of these.
// Adds a bus to a stereo sum. gain: left, right, and their steps per 4 frames, Q31.
void midi_pan(const int32_t *bus, int32_t *sum, unsigned frames, const int32_t gain[4]);
// Adds a bus to an effect input at half the rate, from full or half rate. gain: Q15.
void midi_send2(const int32_t *bus, int32_t *out, unsigned frames, int gain);
void midi_send1(const int32_t *bus, int32_t *out, unsigned frames, int gain);
// Adds a stereo signal at half the rate. The 12 frames before x are the last ones.
void midi_double(const int32_t *x, int32_t *sum, unsigned frames);

// The reverb. frames is a multiple of 8, the lines are at even addresses of 32 bits.
// Signals of 32 bits are saturated, the lines have the upper half.
// An allpass filter with a coefficient of 5/8, in place.
void midi_diffuse(int16_t *line, int32_t *x, unsigned frames);
// Adds a line to one side, or takes it away.
void midi_side(const int16_t *line, int32_t *side, unsigned frames, int sign);
// Adds both sides to the sum. mid: an eighth of what the lines have together, Q31.
void midi_wet(const int32_t *side, int32_t *sum, int32_t *mid, unsigned frames);
// The way back into a line: less the common part, low-passed, turned down, with the input.
// state: the low-pass. coef: its coefficient and the feedback << 16, both Q15.
int32_t midi_feed(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef);
int32_t midi_feed_minus(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef);

struct fx *fx_open(void);
void fx_reset(struct fx *f);
void fx_setup(struct fx *f, int reverb_type, int reverb_time, int reverb_level, int chorus_type, int chorus_level);
// Half a block at half the rate: mono inputs, adds to a stereo sum.
void fx_run(struct fx *f, const int32_t *reverb, const int32_t *chorus, int32_t *sum);
bool fx_silent(const struct fx *f);

#endif
