// Mixing without aliases for the sound chips. Two kinds of sources: steps at
// any point in time, and streams of samples at the rate of a chip. Both end in
// 32-bit sums of a 16-bit sample << STEP_GAIN.
#ifndef CHIP_STEP_H__
#define CHIP_STEP_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The longest block, and the most samples a chip makes at once: on the DS a
// block of any FM chip.
#ifdef MUSIC_NTR
enum { MIX_FRAMES = 168, STREAM_CHUNK = 216 };
#else
enum { MIX_FRAMES = 256, STREAM_CHUNK = 176 };
#endif

enum {
    STEP_GAIN = 14, STEP_PHASES = 128, STEP_TAPS = 16,
    STEP_TIME = 20,                 // Fraction bits of a time in output frames
    MIX_STRIDE = MIX_FRAMES + STEP_TAPS,
    MIX_PART = 64,                  // Frames that streams add to at once
};

extern const int16_t step_kernel[STEP_PHASES][STEP_TAPS];

typedef struct {
    int32_t bus[3][MIX_STRIDE];     // Slopes of both sides, left, right
    int32_t sum[2], dc[2];
    uint8_t used, tail;             // Buses with steps in this block and the one before. Bit 0: both sides, 1: others
} mix_t;

// out[k] += kernel[k] * delta for 16 taps. delta has 16 bits.
void step_add(int32_t *out, const int16_t *kernel, int32_t delta);
// Sums n <= MIX_PART frames from at on and the streams in lr, removes DC, clips. n is even.
void mix_sum(mix_t *m, const int32_t (*lr)[2], int16_t *out, int at, int n);
// Goes to the next block after n frames.
void mix_next(mix_t *m, int n);

static inline void mix_step(mix_t *m, unsigned bus, uint32_t t, int32_t delta)
{
    m->used |= bus ? 2 : 1;
    step_add(&m->bus[bus][t >> STEP_TIME], step_kernel[t >> (STEP_TIME - 7) & 127], delta);
}

// One source with a level that jumps. pan: 0 both sides, 1 left, 2 right, 3 off.
typedef struct { int16_t level; uint8_t pan; } voice_t;

static inline void voice_set(mix_t *m, voice_t *v, uint32_t t, int level)
{
    int delta = level - v->level;
    if (!delta) return;
    v->level = level;
    if (v->pan < 3) mix_step(m, v->pan, t, delta);
}

static inline void voice_pan(mix_t *m, voice_t *v, uint32_t t, unsigned pan)
{
    if (v->pan == pan) return;
    if (v->level && v->pan < 3) mix_step(m, v->pan, t, -v->level);
    v->pan = pan;
    if (v->level && pan < 3) mix_step(m, pan, t, v->level);
}

// Pan code of a left and a right switch.
static inline unsigned pan_code(bool left, bool right) { return left ? right ? 0 : 1 : right ? 2 : 3; }

// A chip that makes samples at its own rate. Two filters for the ratio down/up
// in one polyphase table, whose rows carry the volume.
enum { STREAM_UP = 256, STREAM_TAPS = 48 };

typedef struct {
    uint8_t taps, stereo, lift, shift;  // Chip samples to 16 bits: up or down
    uint16_t up, down, phase, have, room;
    uint16_t made, grid;                // Samples made so far; register writes wait for a multiple of grid + 1
    uint16_t live;                      // Samples up to the last that may not be silent
    uint16_t from;                      // Samples used up in this block
    uint32_t step, unit;                // down / up and 1 / up, 16 fraction bits
    uint32_t rows, in;                  // Offsets from this struct
} stream_t;

// Bytes for the state, the filter and the input. The ratio is approximated
// within 0.05 %.
size_t stream_size(uint32_t rate, uint32_t out_rate, bool stereo);
// gain: 65536 is 1. Nothing clips below the full output level.
void stream_init(stream_t *s, uint32_t rate, uint32_t out_rate, bool stereo, uint32_t gain);
// Samples to make before a register write at time t, and for n output frames.
// Programs spread their writes over a few ms, and chips work better in larger
// pieces: a write may come up to a third of a ms late, on the DS one ms.
int stream_until(const stream_t *s, uint32_t t);
int stream_need(const stream_t *s, int n);
// Appends n <= STREAM_CHUNK samples of the buses used (bit 0: both sides...).
void stream_put(stream_t *s, int32_t *const *bus, unsigned used, int n);
// Adds the next n <= MIX_PART output frames to the sums. stream_end follows after a block.
void stream_mix(stream_t *s, int32_t (*lr)[2], int n);
void stream_end(stream_t *s);
// The same without sound, for up to 2048 frames: the samples to pass over
// before time t, and the end of n frames. Call stream_clear before the next sound.
int stream_skip(stream_t *s, uint32_t t);
void stream_pass(stream_t *s, int n);
void stream_clear(stream_t *s);
// Voices of sample chips. left, right += in * l, r >> 16.
void pcm_mix(int32_t *left, int32_t *right, const int16_t *in, int32_t l, int32_t r, int n);
// Reads 8-bit samples at a pitch: out = (in ^ flip) << 8. Both have 16 fraction bits.
void pcm_fetch(int16_t *out, const uint8_t *in, uint32_t at, uint32_t step, unsigned flip, int n);
// Goes to an output frame, where the chip was have samples ahead.
void stream_seek(stream_t *s, uint64_t frame, unsigned have);

#endif
