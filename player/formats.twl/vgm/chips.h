// Sound chips of the VGM player. Step chips draw into the mix at any time,
// stream chips make samples at their own rate.
#ifndef CHIPS_H__
#define CHIPS_H__

#include "decoder.h"
#include "step.h"

// The instruction cache has 8 KB: what is rarely used stays out of the way of the loops.
#define APART __attribute__((noinline))

// Sample memory: the data blocks of a file, used where they lie.
typedef struct { uint32_t start, size; const uint8_t *data; uint8_t type, second; } block_t;
typedef struct {
    const block_t *blocks;
    const uint16_t *count;      // Blocks the song has reached. Later ones win
    uint8_t type, second;
    uint8_t *ram;               // Instead of blocks, or NULL
    const uint8_t *const *pages;        // Instead of both: 32 of 2 KB
    uint32_t mask;              // Of an address
} rom_t;

// The byte at an address, and how many follow it. NULL: nothing there for
// *left bytes.
const uint8_t *rom_at(const rom_t *r, uint32_t address, uint32_t *left);

typedef struct {
    uint32_t clock, rate;       // Of the chip and of the output
    uint32_t gain;              // 65536: a voice swings by 8192, see vgm.c
    uint8_t type, flags;        // As in the header of the file
    bool special;               // Bit 31 of the clock there
    uint32_t extra;
    const rom_t *rom, *rom2;
    void *tables;
} setup_t;

enum { BUSES = 6, MAX_VOICES = 24, SIDE_CHUNK = STREAM_CHUNK / 2 };

typedef struct {
    uint32_t size;
    void (*init)(void *s, const setup_t *u);
    void (*write)(void *s, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data);
    // Step chips: from one time to another. Without a mix only time passes, for
    // all but the noise.
    void (*run)(void *s, mix_t *m, uint32_t from, uint32_t to);
    // Stream chips: adds n <= STREAM_CHUNK samples, returns the buses used. The
    // buses from the fourth to BUSES are for its own use.
    unsigned (*render)(void *s, int32_t *const *bus, int n);
    void (*skip)(void *s, uint32_t n);
    uint32_t (*native)(const setup_t *u);       // Sample rate of a stream
    uint32_t (*tables)(const setup_t *u);       // Bytes for init to fill, shared by both chips
    // How loud each voice is now, see decoder_ops_t. Returns their number, at most MAX_VOICES.
    unsigned (*levels)(const void *s, uint8_t *out);
    uint8_t stereo;
    uint8_t sides;              // Voices are rarely in the middle. n is at most SIDE_CHUNK
    uint8_t lazy;               // A step chip that lets time pass by itself before a write
} chip_ops_t;

extern const chip_ops_t sn76489_ops, ay8910_ops, scc_ops, saa1099_ops;
extern const chip_ops_t nes_ops, dmg_ops, huc6280_ops, wswan_ops, pokey_ops, pwm_ops;
extern const chip_ops_t segapcm_ops, rf5c68_ops, c140_ops, k054539_ops, k053260_ops;
extern const chip_ops_t okim6295_ops, okim6258_ops, upd7759_ops, qsound_ops, adpcma_ops;
// FM chips by setup_t.type (fm.h) with ADPCM-B, and the DAC of the YM2612.
extern const chip_ops_t fm_ops, fm_mono_ops, dac_ops;
// The next sample of that DAC, 8 bits.
void dac_sample(void *state, mix_t *m, uint32_t t, unsigned data);
// Up to count data bytes for the OKIM6258, every step-th from data on, one per
// period from time t to end. at is the time it has reached. Returns their number.
uint32_t okim6258_feed(void *state, mix_t *m, uint32_t *at, const uint8_t *data, unsigned step, uint32_t count, uint32_t t, uint32_t period, uint32_t end);
// For a stop later on: what comes until then need not be decoded.
void okim6258_stop(void *state);

// Registers that programs read.
unsigned nes_status(const void *state);                 // $4015
unsigned nes_fds_read(const void *state, unsigned reg); // $4040 to $4092
unsigned dmg_status(const void *state);                 // NR52
unsigned y8950_status(const void *state);               // The bits of the ADPCM voice

// ADPCM of OKI. The value has 12 bits.
typedef struct { int16_t value; int8_t index; } oki_t;
int oki_next(oki_t *a, unsigned n);

// The drums of the YM2608 for adpcma_ops, DRUM_SAMPLES of 16 bits.
enum { DRUM_SAMPLES = 21400 };
void drums_make(int16_t *out);

// Output frames for some clocks, STEP_TIME fraction bits.
static inline uint32_t chip_time(const setup_t *u, uint32_t clocks)
{
    return (((uint64_t)clocks * u->rate << STEP_TIME) + u->clock / 2) / u->clock;
}

// voice_set also when only time passes.
static inline void chip_set(mix_t *m, voice_t *v, uint32_t t, int level)
{
    if (m) voice_set(m, v, t, level);
    else v->level = level;
}

static inline void chip_pan(mix_t *m, voice_t *v, uint32_t t, unsigned pan)
{
    if (m) voice_pan(m, v, t, pan);
    else v->pan = pan;
}

// A source for both sides, made of what they have in common and the rest.
typedef struct { voice_t v[3]; } pair_t;

static inline void pair_init(pair_t *p)
{
    for (int i = 0; i < 3; i++) p->v[i] = (voice_t){0, (uint8_t)i};
}

static inline void pair_set(mix_t *m, pair_t *p, uint32_t t, int l, int r)
{
    int both = l == r ? l : (l ^ r) < 0 ? 0 : (l < 0 ? l > r : l < r) ? l : r;
    chip_set(m, &p->v[0], t, both);
    chip_set(m, &p->v[1], t, l - both);
    chip_set(m, &p->v[2], t, r - both);
}

// Samples of a wave to take at once so that steps stay slower than twice the
// output rate.
static inline unsigned wave_stride(uint32_t *step, unsigned length)
{
    unsigned stride = 1;
    while (*step < 1 << (STEP_TIME - 1) && stride < length) *step *= 2, stride *= 2;
    return stride;
}

// Without sound: a generator with a step every step units of time passes over
// time. Returns the steps.
static inline uint32_t chip_pass(uint32_t *next, uint32_t step, uint32_t time)
{
    uint32_t n = 0;
    if (*next < time && step) n = (time - *next + step - 1) / step, *next += n * step;
    *next = *next > time ? *next - time : 0;
    return n;
}

// Noise faster than the output: fewer changes of less height carry the same
// power per Hz. Returns the high level of 256, the low one is 256 less it.
static inline unsigned noise_stride(uint32_t *step)
{
    unsigned high = 256;
    while (*step < 3 << (STEP_TIME - 2)) *step *= 2, high = 128 + ((high - 128) * 181 >> 8);
    return high;
}

// A level of 0..65536 in the units of the setup.
static inline int chip_level(const setup_t *u, uint32_t level)
{
    int v = ((uint64_t)level * u->gain >> 19);
    return v > 32767 ? 32767 : v;
}

// The same for a full level and chips that clip themselves.
static inline int32_t chip_scale(const setup_t *u) { return u->gain >> 3 > 131071 ? 131071 : u->gain >> 3; }
static inline int chip_clip(int32_t v) { return v > 32767 ? 32767 : v < -32767 ? -32767 : v; }

#endif
