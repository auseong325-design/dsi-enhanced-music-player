// Yamaha FM synthesis: OPN, OPM, OPL and OPLL families on one operator engine.
// Output is that of the chip at its own sample rate, or two thirds, before the DAC.
#ifndef FM_H__
#define FM_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "step.h"

typedef enum {
    FM_OPN,         // YM2203: 3 channels, mono
    FM_OPNA,        // YM2608, YM2610: 6 channels, stereo, LFO
    FM_OPN2,        // YM2612: as OPNA, a channel clips at 14 bits
    FM_OPM,         // YM2151: 8 channels, stereo, LFO, noise
    FM_OPL,         // YM3526, Y8950: 9 channels of 2 operators, mono
    FM_OPL2,        // YM3812: 4 waveforms
    FM_OPL3,        // YMF262: 18 channels, 8 waveforms, stereo
    FM_OPLL,        // YM2413: 9 channels, built-in patches, mono
    FM_VRC7,        // DS1001: 6 channels, its own patches
} fm_kind_t;

// The DS has time for two frames per three samples of the chip. All numbers of
// frames are even then. Envelopes, LFO and pitch stay as they are; what the
// chip has above half the new rate folds back. Strong feedback oscillates at a
// third of the chip's rate. Its last two outputs count 3:1 instead of 1:1 for
// that to happen at the same pitch.
#ifndef FM_THIN
#ifdef MUSIC_NTR
#define FM_THIN 1
#else
#define FM_THIN 0
#endif
#endif
static inline uint32_t fm_samples(uint32_t frames) { return FM_THIN ? frames + (frames >> 1) : frames; }
static inline uint32_t fm_frames(uint32_t samples) { return FM_THIN ? samples * 2 / 3 : samples; }

enum { FM_CHUNK = STREAM_CHUNK, FM_WORK = FM_CHUNK * (FM_THIN ? 5 : 4) / 2 + 1 };

typedef struct fm fm_t;

size_t fm_size(fm_kind_t kind);
// Waveforms, for any number of chips of a kind.
size_t fm_waves_size(fm_kind_t kind);
void fm_waves_init(void *waves, fm_kind_t kind);
// mem has fm_size() bytes, aligned to 4. Copies of it are complete states.
fm_t *fm_init(void *mem, fm_kind_t kind, const void *waves);
// Registers 0x100 and up are the second port of OPNA, OPN2 and OPL3.
void fm_write(fm_t *f, unsigned reg, unsigned data);
// Channels that never sound, bit 0 is the first one (YM2610, YM2612 DAC).
void fm_mute(fm_t *f, uint32_t channels);
// Adds n <= FM_CHUNK frames to three buses: both sides, left, right. An
// operator has 14 bits. Returns the buses that were written. work has FM_WORK
// words for the time of the call.
unsigned fm_render(fm_t *f, int32_t *const *bus, int32_t *work, int n);
// The loudest carrier of each channel, 127 is full scale, a step 0.38 dB.
// Returns the number of channels.
unsigned fm_levels(const fm_t *f, uint8_t *out);
// Lets n frames pass without sound. Takes no time for idle channels.
void fm_skip(fm_t *f, uint32_t n);

#endif
