// Sound modes: the voice of older machines, on the resampler's Q29 output
// after the equalizer. Integer one-pole filters, no tables, no allocation.
#ifndef TONE_H__
#define TONE_H__

#include <stdbool.h>
#include <stdint.h>

enum { TONE_OFF, TONE_RADIO, TONE_TAPE, TONE_GAME, TONE_KARAOKE, TONE_COUNT };

#define TONE_BLOCK 64
#define TONE_FADE 512       // frames from the plain signal to the full effect

typedef struct {
    uint8_t want, mode;     // requested and running, equal once settled
    int16_t wet;            // 0..TONE_FADE
    int32_t st[2][3];
    int32_t held[2];
    uint32_t hold, noise;
    int32_t mix[2 * TONE_BLOCK];
} tone_t;

void tone_init(tone_t *t);
// Fades to the plain signal and from there to the new mode.
void tone_set(tone_t *t, unsigned mode);
// True while the mode changes the signal, also during the last fade.
bool tone_active(const tone_t *t);
// Clears the history and finishes any fade (seek, flush or new stream).
void tone_reset(tone_t *t);
// In place, interleaved stereo Q29 frames. channels == 1: only the left
// samples are processed (the right ones are ignored).
void tone_process(tone_t *t, int32_t *buf, int frames, int channels);

#endif // TONE_H__
