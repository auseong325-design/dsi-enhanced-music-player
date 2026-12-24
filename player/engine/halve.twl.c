// 2:1 decimation in front of the resampler, for 176.4 and 192 kHz sources.
//
// The resampler removes everything above 27 kHz. The only job left here is to
// keep content that would fold below 20 kHz out: at 192 kHz that is 76 kHz and
// up. The wide transition makes a 19-tap half-band filter enough: 98 dB of
// rejection and matching passband error, with five multiplies per output.
#include <stdlib.h>
#include <string.h>
#include "decoder.h"

enum { TAPS = 19, BLOCK = 512 };

struct halve {
    int32_t buf[(TAPS + BLOCK) * 2];
    int fill;           // Frames in buf
    bool ended;
};

// Q30, for the mean of each pair at distance 1, 3, 5, 7 and 9. The centre tap
// is 0.5. Even distances are zero.
static const int32_t C[5] = {659095343, -163274021, 52391993, -13197764, 1855361};

bool halve_open(decoder_t *d, track_info_t *info)
{
    d->halve = calloc(1, sizeof(*d->halve));
    if (!d->halve) return false;
    d->halve->fill = TAPS / 2;
    info->rate /= 2;
    info->total_frames = (info->total_frames + 1) / 2;
    if (info->bits < 24) info->bits = 24;
    return true;
}

int halve_read(decoder_t *d, int32_t *out, int frames, int (*source)(decoder_t *, int32_t *, int))
{
    halve_t *h = d->halve;
    int ch = d->channels, done = 0;
    while (done < frames)
    {
        while (h->fill < TAPS && !h->ended)
        {
            int n = source(d, h->buf + h->fill * ch, BLOCK);
            if (n < 0) return n;
            if (n == 0)
            {
                // Half the filter length of silence completes the last frame.
                memset(h->buf + h->fill * ch, 0, TAPS / 2 * ch * sizeof(int32_t));
                h->fill += TAPS / 2;
                h->ended = true;
            }
            else h->fill += n;
        }
        int ready = (h->fill - TAPS) / 2 + 1;
        if (h->fill < TAPS) break;
        if (ready > frames - done) ready = frames - done;
        const int32_t *x = h->buf;
        for (int i = 0; i < ready; i++, x += 2 * ch)
            for (int c = 0; c < ch; c++)
            {
                const int32_t *m = x + 9 * ch + c;
                int64_t v = (int64_t)m[0] << 29;
                for (int k = 0; k < 5; k++)
                {
                    int at = (2 * k + 1) * ch;
                    v += (int64_t)(int32_t)(((int64_t)m[-at] + m[at]) >> 1) * C[k];
                }
                v = (v + (1 << 29)) >> 30;
                *out++ = v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int32_t)v;
            }
        done += ready;
        h->fill -= ready * 2;
        memmove(h->buf, x, h->fill * ch * sizeof(int32_t));
    }
    return done;
}

uint64_t halve_seek(decoder_t *d, uint64_t frame)
{
    halve_t *h = d->halve;
    uint64_t got = d->ops->seek(d, frame * 2);
    memset(h->buf, 0, sizeof(h->buf));
    h->fill = TAPS / 2;
    h->ended = false;
    return got / 2;
}
