// Length and fade policy shared by sequenced, emulated and looped music.
#ifndef SYNTH_H__
#define SYNTH_H__

#include <stdbool.h>
#include <stdint.h>
#include "resampler.h"

enum {
    SYNTH_LOOPS = 2,        // Times a looped section plays before the fade
    SYNTH_FADE = 8,         // Seconds of fade after the last loop
    SYNTH_SECONDS = 150,    // Songs without a length or a detectable loop
};

typedef struct {
    uint64_t pos, end;      // Frames. end includes the fade
    uint32_t fade;          // Length of the fade in frames, 0 for a natural end
} synth_clock_t;

// Plays body frames, then fades. fade is 0 for music that ends by itself.
static inline void synth_length(synth_clock_t *c, uint64_t body, uint32_t fade)
{
    c->end = body + fade;
    c->fade = fade;
}

// Frames left, at most n.
static inline int synth_want(const synth_clock_t *c, int n)
{
    uint64_t left = c->pos < c->end ? c->end - c->pos : 0;
    return left < (uint64_t)n ? (int)left : n;
}

// Applies the fade to frames just rendered at c->pos, then advances.
static inline void synth_advance(synth_clock_t *c, int16_t *pcm, int frames, int channels)
{
    uint64_t start = c->end - c->fade;
    if (c->fade && c->pos + frames > start)
    {
        for (int i = 0; i < frames; i++)
        {
            if (c->pos + i < start) continue;
            // Squared ramp: close to an even fade in dB until it is inaudible.
            uint32_t left = (uint32_t)(((c->end - c->pos - i) << 15) / c->fade);
            int32_t gain = (int32_t)((uint64_t)left * left >> 15);
            for (int k = 0; k < channels; k++)
                pcm[i * channels + k] = (int16_t)(pcm[i * channels + k] * gain >> 15);
        }
    }
    c->pos += frames;
}

#endif
