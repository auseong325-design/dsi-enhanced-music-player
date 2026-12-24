// One Opus stream on the libopus of the movie player. Several can be open.
#ifndef OPUS_STATE_H__
#define OPUS_STATE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct opus_state opus_state_t;

#ifdef MUSIC_NTR
// On the DS it is only in the codec file "opus". Elsewhere these are NULL.
#define HAVE_OPUS (opus_state_open != NULL)
#define OPUS_PART __attribute__((weak))
#else
#define HAVE_OPUS 1
#define OPUS_PART
#endif
OPUS_PART opus_state_t *opus_state_open(unsigned channels);
OPUS_PART void opus_state_close(opus_state_t *s);
OPUS_PART void opus_state_restart(opus_state_t *s);
OPUS_PART void opus_state_gain(opus_state_t *s, int q8);        // dB / 256, stays set
OPUS_PART unsigned opus_state_frames(const uint8_t *packet, int bytes);   // 48 kHz, 0 if damaged
// Returns the frames, or -1.
OPUS_PART int opus_state_decode(opus_state_t *s, const uint8_t *packet, int bytes, int16_t *out, int max);

#endif
