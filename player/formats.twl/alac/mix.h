// Stereo mix for lossless files with more than two channels. Included by the
// four lossless decoders, no object file of its own.
#ifndef LOSSLESS_MIX_H__
#define LOSSLESS_MIX_H__

#include <stdint.h>

enum { MIX_MAX = 8 };

typedef struct { int32_t gain[2][MIX_MAX]; } mix_t;     // Q30, one side sums to at most 1

// Speaker bits in WAVE order: FL FR FC LFE BL BR FLC FRC BC SL SR. mask 0, or
// one that does not name every channel: the usual layout for this count.
// Front pair at full level, centre and surrounds at -3 dB, LFE dropped, then
// scaled so that no input can clip. The same weights as pcm.c.
static inline void mix_setup(mix_t *m, unsigned channels, uint32_t mask)
{
    static const uint16_t guess[9] = {0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x13f, 0x63f};
    static const int16_t side[2][11] = {
        {1000, 0, 707, 0, 707, 0, 707, 0, 500, 707, 0}, {0, 1000, 707, 0, 0, 707, 0, 707, 500, 0, 707} };
    int weight[2][MIX_MAX] = {{0}}, sum[2] = {0, 0};
    if (channels > MIX_MAX) channels = MIX_MAX;
    if ((unsigned)__builtin_popcount(mask & 0x7ff) != channels) mask = guess[channels];
    unsigned k = 0;
    for (int b = 0; b < 11 && k < channels; b++)
        if (mask >> b & 1)
        {
            for (int c = 0; c < 2; c++) sum[c] += weight[c][k] = side[c][b];
            k++;
        }
    int top = sum[0] > sum[1] ? sum[0] : sum[1];
    for (int c = 0; c < 2; c++)
        for (k = 0; k < MIX_MAX; k++)
            m->gain[c][k] = top ? (int32_t)((int64_t)weight[c][k] * (1 << 30) / top) : 0;
}

// One frame of Q31 samples to a stereo pair.
static inline void mix_frame(const mix_t *m, const int32_t *in, unsigned channels, int32_t *out)
{
    for (int c = 0; c < 2; c++)
    {
        int64_t sum = 1 << 29;
        for (unsigned k = 0; k < channels; k++) sum += (int64_t)in[k] * m->gain[c][k];
        out[c] = (int32_t)(sum >> 30);
    }
}

#endif
