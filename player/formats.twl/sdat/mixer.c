// Mixes the voices of driver.c: windowed sinc interpolation for waves,
// band-limited steps for squares and noise, gains that glide between updates.
//
// Levels: a sample at full scale is 2^28 after the filter (s16 times 8192) and
// 2^26 in the mix, so that sixteen of them fit.
#include "nds.h"
#include <string.h>

// Samples in the largest word, and source samples to take at a time.
enum { UNIT = 8, FRESH = 256, HALF = 65534 };
// Voices with the long filter, and the frames of a stair in a slow fade.
enum { CROWD = 6, STAIR = NDS_BLOCK / 4 };

extern const int16_t stream_ima_step[89];
extern const int8_t stream_ima_move[16];

#ifndef __arm__
void nds_filter(const int16_t *src, int32_t *out, int n, uint32_t position, uint32_t step, const int16_t *kernel)
{
    for (; n > 0; n--, position += step)
    {
        const int16_t *s = src + (position >> 23), *k = kernel + (position >> 16 & 127) * 8;
        int32_t sum = 0;
        for (int i = 0; i < 8; i++) sum += k[i] * s[i];
        *out++ = sum;
    }
}

void nds_pan(const int32_t *in, int32_t *mix, int n, int32_t gain[4])
{
    int32_t left = gain[0], right = gain[1];
    for (; n > 0; n--, mix += 2)
    {
        int32_t v = *in++;
        mix[0] += (int32_t)((int64_t)v * (left >> 16) >> 16);
        mix[1] += (int32_t)((int64_t)v * (right >> 16) >> 16);
        left += gain[2];
        right += gain[3];
    }
    gain[0] = left;
    gain[1] = right;
}

static int32_t voice(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains, int taps)
{
    int32_t sum = 0;
    for (; n > 0; n--, mix += 2, position += step)
    {
        const int16_t *s = src + (position >> 23) + 4 - taps / 2, *k = kernel + (position >> 16 & 127) * taps;
        sum = 0;
        for (int i = 0; i < taps; i++) sum += k[i] * s[i];
        mix[0] += (int32_t)((int64_t)sum * (int16_t)gains >> 16);
        mix[1] += (int32_t)((int64_t)sum * ((int32_t)gains >> 16) >> 16);
    }
    return sum;
}

int32_t nds_voice8(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains)
{
    return voice(src, mix, n, position, step, kernel, gains, 8);
}

int32_t nds_voice4(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains)
{
    return voice(src, mix, n, position, step, kernel, gains, 4);
}

int nds_round(const int32_t *mix, int16_t *out, int n)
{
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        for (int k = 0; k < 4; k++) if ((uint32_t)mix[i + k] + 1024 + (24576 << 11) >= 49152u << 11) return i;
        for (int k = 0; k < 4; k++) out[i + k] = (mix[i + k] + 1024) >> 11;
    }
    return i;
}

void nds_adpcm(const uint8_t *src, int16_t *out, int n, const uint32_t (*rows)[8], int32_t state[2])
{
    int32_t v = state[0];
    unsigned row = state[1];
    for (int i = 0; i < n; i++)
    {
        unsigned nibble = src[i >> 1] >> (i & 1) * 4;
        uint32_t e = rows[row][nibble & 7];
        v += nibble & 8 ? -(int)(e & 0xffff) : (int)(e & 0xffff);
        v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
        row = e >> 21;
        *out++ = v;
    }
    state[0] = v;
    state[1] = row;
}
#endif

void nds_mixer_init(nds_mixer_t *m)
{
    memset(m, 0, sizeof(*m));
    m->volume = 4096;
    for (int i = 0; i < 89; i++)
        for (int k = 0; k < 8; k++)
        {
            int step = stream_ima_step[i], next = i + stream_ima_move[k];
            next = next < 0 ? 0 : next > 88 ? 88 : next;
            m->rows[i][k] = ((step >> 3) + (k & 4 ? step : 0) + (k & 2 ? step >> 1 : 0) + (k & 1 ? step >> 2 : 0)) |
                            (uint32_t)(next * 32) << 16;
        }
    nds_mixer_stale(m);
}

void nds_mixer_stale(nds_mixer_t *m)
{
    for (int i = 0; i < NDS_VOICES; i++) m->sound[i].stale = true;
    m->click[0] = m->click[1] = 0;
}

static int32_t gain_of(int level, int volume)
{
    if (level <= -723) return 0;
    int64_t v = (int64_t)nds_coarse[-level >> 6] * nds_fine[-level & 63] >> 30;
    v = v * volume >> 12;
    return v > INT32_MAX ? INT32_MAX : (int32_t)v;
}

void nds_mixer_update(nds_mixer_t *m, nds_player_t *p)
{
    // 1 / frames in Q32: 248 on the DSi. 170 or 171 on the DS, the rest snaps.
    const int32_t part = (int32_t)((1ll << 32) / ((NDS_SPAN + 1) / 2));
    int waves = 0;
    for (int i = 0; i < NDS_VOICES; i++)
    {
        nds_voice_t *v = &p->s.voice[i];
        nds_sound_t *s = &m->sound[i];
        s->gain[0] = s->target[0];
        s->gain[1] = s->target[1];
        s->gain[2] = s->gain[3] = 0;
        bool begins = v->active && v->begins;
        if ((!v->active || begins) && (s->gain[0] || s->gain[1]))
        {
            // The old sound was cut off: let its last level sink.
            if (!s->stale)
                for (int c = 0; c < 2; c++) m->click[c] += (int32_t)((int64_t)s->last * (s->gain[c] >> 16) >> 16);
            s->target[0] = s->target[1] = 0;
        }
        if (!v->active) { s->gain[0] = s->gain[1] = 0; s->last = 0; s->stale = true; continue; }
        int32_t gain = gain_of(v->level, m->volume);
        s->target[0] = (int32_t)((int64_t)gain * (128 - v->pan) >> 7);
        s->target[1] = (int32_t)((int64_t)gain * v->pan >> 7);
        if (begins)
        {
            memset(s, 0, offsetof(nds_sound_t, target));
            memset(&s->last, 0, sizeof(*s) - offsetof(nds_sound_t, last));
            v->begins = false;
        }
        if (begins || s->stale)
        {
            s->gain[0] = s->target[0];
            s->gain[1] = s->target[1];
            s->stale = true;
        }
        else for (int c = 0; c < 2; c++) s->gain[2 + c] = (int32_t)((int64_t)(s->target[c] - s->gain[c]) * part >> 32);
        waves += v->kind == NDS_WAVE;
    }
    m->crowd = waves > CROWD;
    if (!m->crowd) return;
    // The quietest of a crowd get by with a shorter filter.
    int loudest[CROWD], full = 0;
    for (int i = 0; i < NDS_VOICES; i++)
    {
        if (!p->s.voice[i].active) continue;
        int k = full, own = p->s.voice[i].level * 16 + 15 - i;
        if (full < CROWD) full++;
        else if (own < loudest[--k]) continue;
        for (; k && loudest[k - 1] < own; k--) loudest[k] = loudest[k - 1];
        loudest[k] = own;
    }
    for (int i = 0; i < NDS_VOICES; i++)
        m->sound[i].brief = p->s.voice[i].active && p->s.voice[i].level * 16 + 15 - i < loudest[CROWD - 1];
}

// --- Waves -------------------------------------------------------------------

// n samples from s->next on, both multiples of what a word holds.
static void feed(nds_mixer_t *m, nds_sound_t *s, nds_wave_t *w, int16_t *out, int n)
{
    while (n > 0)
    {
        if (s->next >= w->end)
        {
            if (!w->loops) { memset(out, 0, 2 * n); return; }
            s->next = w->start;
            s->value = w->loop_value;
            s->index = w->loop_index;
        }
        if (w->type == 2 && !w->known && s->next == w->start)
        {
            w->loop_value = s->value;
            w->loop_index = s->index;
            w->known = true;
        }
        uint32_t room = (s->next < w->start ? w->start : w->end) - s->next;
        int run = room < (uint32_t)n ? (int)room : n;
        if (w->type == 0)
        {
            const int8_t *p = (const int8_t *)w->data + s->next;
            for (int i = 0; i < run; i++) out[i] = (int16_t)(p[i] * 256);
        }
        else if (w->type == 1) memcpy(out, w->data + 2 * s->next, 2 * run);
        else
        {
            int32_t state[2] = {s->value, s->index};
            nds_adpcm(w->data + s->next / 2, out, run, (const uint32_t (*)[8])m->rows, state);
            s->value = state[0];
            s->index = state[1];
        }
        s->next += run;
        out += run;
        n -= run;
    }
}

// Fills the history around the current sample of a voice that starts or moved.
static void find(nds_mixer_t *m, nds_sound_t *s, const nds_voice_t *v, int16_t *scratch)
{
    nds_wave_t *w = (nds_wave_t *)v->wave;
    int unit = w->type == 0 ? 4 : w->type == 1 ? 2 : 8;
    memset(s->history, 0, sizeof(s->history));
    // One more round if the samples before this one are at the end of the loop.
    uint32_t at = v->at, size = w->end - w->start;
    if (v->wrapped) while (at < w->start + 16) at += size;
    uint32_t begin = at > 7 ? (at - 7) & -unit : 0;
    uint32_t first = begin >= w->end && w->loops ? w->start + (begin - w->start) % size : begin;
    s->next = first;
    s->value = w->value;
    s->index = w->index;
    if (w->type == 2 && first)
    {
        // ADPCM has to run up to here.
        s->next = 0;
        if (w->known && first >= w->start) s->next = w->start, s->value = w->loop_value, s->index = w->loop_index;
        while (s->next < first && s->next < w->end)
        {
            uint32_t n = first - s->next;
            if (n > w->end - s->next) n = w->end - s->next;
            feed(m, s, w, scratch, n < FRESH ? n : FRESH);
        }
    }
    // Samples at - 7 .. at, and what else their words hold.
    int n = ((int)(at - begin) & -unit) + unit, from = 7 - (int)(at - begin);
    if (first >= w->end) memset(scratch, 0, 2 * n);
    else feed(m, s, w, scratch, n);
    for (int i = 0; i < n; i++) if (from + i >= 0 && from + i < 16) s->history[from + i] = scratch[i];
    s->ahead = from + n - 8;
}

// Slow fades can go in stairs: with 0.14 dB per update they are 60 dB below the
// voice. In a crowd 0.5 dB will do.
static bool slow(int32_t gain, int32_t target, bool crowd)
{
    int32_t far = target > gain ? target - gain : gain - target;
    return far <= gain >> (crowd ? 4 : 6);
}

static __attribute__((noinline)) void wave_block(nds_mixer_t *m, nds_sound_t *s, nds_voice_t *v, int32_t *mix, int32_t *mono, int frames)
{
    nds_wave_t *w = (nds_wave_t *)v->wave;
    int16_t scratch[16 + FRESH] __attribute__((aligned(4)));
    if (s->stale) find(m, s, v, scratch);
    int unit = w->type == 0 ? 4 : w->type == 1 ? 2 : 8;
    const int16_t *kernel = nds_kernel[v->step <= NDS_ONE ? 0 : v->step <= NDS_ONE * 3 / 2 ? 1 : v->step <= NDS_ONE * 9 / 4 ? 2 : 3][0];
    int32_t *const gain = s->gain;
    const bool stairs = slow(gain[0], s->target[0], m->crowd) && slow(gain[1], s->target[1], m->crowd), brief = m->crowd && s->brief && v->step <= NDS_ONE;
    const uint32_t room = (uint32_t)(FRESH - UNIT - 1) << 23;
    int most = (uint64_t)v->step * frames <= room ? frames : (int)(room / v->step);
    while (frames > 0)
    {
        int n = frames < most ? frames : most;
        uint32_t end = v->fraction + v->step * n;
        int fresh = end >> 23, more = fresh > s->ahead ? (fresh - s->ahead + unit - 1) & -unit : 0, have = 8 + s->ahead;
        memcpy(scratch, s->history, sizeof(s->history));
        if (more) feed(m, s, w, scratch + have, more);
        if (stairs)
        {
            const int whole = gain[2] | gain[3] ? STAIR : n;
            uint32_t at = v->fraction;
            for (int done = 0, k; done < n; done += k, at += v->step * k)
            {
                k = n - done < whole ? n - done : whole;
                uint32_t gains = (uint32_t)(gain[0] + gain[2] * (k / 2)) >> 16 | ((uint32_t)(gain[1] + gain[3] * (k / 2)) & 0xffff0000);
                s->last = brief ? nds_voice4(scratch, mix + 2 * done, k, at, v->step, nds_short[0], gains)
                                : nds_voice8(scratch, mix + 2 * done, k, at, v->step, kernel, gains);
                gain[0] += gain[2] * k;
                gain[1] += gain[3] * k;
            }
        }
        else
        {
            nds_filter(scratch, mono, n, v->fraction, v->step, kernel);
            s->last = mono[n - 1];
            nds_pan(mono, mix, n, gain);
        }
        memcpy(s->history, scratch + fresh, sizeof(s->history));
        s->ahead = have + more - fresh - 8;
        nds_voice_move(v, n);
        mix += 2 * n;
        frames -= n;
    }
}

// --- Squares and noise ---------------------------------------------------------

// A step of the given height at time t (Q16 frames).
static inline void edge(int32_t *mono, uint32_t t, int32_t height)
{
    const int16_t *k = nds_kernel[0][t >> 9 & 127];
    mono += t >> 16;
    for (int i = 0; i < 8; i++) mono[i] += k[i] * height;
}

static int32_t square_level(unsigned at, unsigned duty)
{
    // Low for 7 - duty eighths, then high. Without the constant part.
    if (duty == 7) return 0;
    return at >= 7 - duty ? HALF - HALF * (int)(duty + 1) / 8 : -HALF * (int)(duty + 1) / 8;
}

static __attribute__((noinline)) void step_block(nds_sound_t *s, nds_voice_t *v, int32_t *mono, int frames)
{
    memcpy(mono, s->tail, sizeof(s->tail));
    memset(mono + 8, 0, 4 * frames);
    bool square = v->kind == NDS_SQUARE;
    if (s->stale)
    {
        memset(mono, 0, sizeof(s->tail));
        s->noise = 0x7fff;
        if (!square) for (uint32_t i = 0; i < v->at; i++) s->noise = s->noise >> 1 ^ (s->noise & 1 ? 0x6000 : 0);
        s->amp = square ? square_level(v->at, v->duty) : v->at ? (s->noise & 0x4000 ? -HALF / 2 : HALF / 2) : 0;
        s->sum = v->at || v->fraction ? s->amp * 8192 : 0;
        if (!s->sum) edge(mono, 0, s->amp);
    }
    const uint64_t end = v->fraction + (uint64_t)v->step * frames;
    const uint32_t inverse = (uint32_t)((1ull << 40) / v->step), last = (frames << 16) - 1;
    if (square && v->step < 4 * NDS_ONE)
    {
        int32_t level = square_level(v->at, v->duty);
        if (level != s->amp) edge(mono, 0, level - s->amp), s->amp = level;
        unsigned rise = 7 - v->duty, at = v->at;
        if (rise)
            for (uint64_t next = 0;;)
            {
                unsigned to = at < rise ? rise : 8;
                next += (uint64_t)(to - at) << 23;
                if (next > end) break;
                uint32_t t = (uint32_t)((next - v->fraction) * inverse >> 24);
                at = to & 7;
                level = square_level(at, v->duty);
                edge(mono, t < last ? t : last, level - s->amp);
                s->amp = level;
            }
    }
    else if (square)
    {
        // Far above hearing.
        if (s->amp) edge(mono, 0, -s->amp), s->amp = 0;
    }
    else if (v->step < NDS_ONE)
    {
        for (uint64_t next = NDS_ONE; next <= end; next += NDS_ONE)
        {
            uint32_t t = (uint32_t)((next - v->fraction) * inverse >> 24);
            unsigned carry = s->noise & 1;
            s->noise = s->noise >> 1 ^ (carry ? 0x6000 : 0);
            int32_t level = carry ? -HALF / 2 : HALF / 2;
            if (level != s->amp) edge(mono, t < last ? t : last, level - s->amp), s->amp = level;
        }
    }
    else
    {
        // Faster than the output: take what is there at each frame, as the hardware does.
        uint32_t at = v->fraction;
        unsigned noise = s->noise;
        int32_t level = s->amp;
        for (int i = 0; i < frames; i++)
        {
            for (at += v->step; at >= NDS_ONE; at -= NDS_ONE)
            {
                level = noise & 1 ? -HALF / 2 : HALF / 2;
                noise = noise >> 1 ^ (noise & 1 ? 0x6000 : 0);
            }
            mono[i] = level * 8192;
        }
        s->noise = noise;
        s->amp = level;
        s->sum = level * 8192;
        memset(s->tail, 0, sizeof(s->tail));
        nds_voice_move(v, frames);
        return;
    }
    int32_t sum = s->sum;
    for (int i = 0; i < frames; i++) mono[i] = sum += mono[i];
    s->sum = sum;
    memcpy(s->tail, mono + frames, sizeof(s->tail));
    nds_voice_move(v, frames);
}

// --- Mix -----------------------------------------------------------------------

static inline int soft(int v)
{
    // Straight up to 3/4 of full scale, then a curve that ends there.
    enum { KNEE = 24576, ROOM = 32767 - KNEE };
    if (v > KNEE)
    {
        v -= KNEE;
        return v >= 2 * ROOM ? 32767 : KNEE + v - v * v / (4 * ROOM);
    }
    if (v < -KNEE)
    {
        v = -KNEE - v;
        return v >= 2 * ROOM ? -32767 : -KNEE - v + v * v / (4 * ROOM);
    }
    return v;
}

static __attribute__((noinline)) void add_voices(nds_mixer_t *m, nds_player_t *p, int32_t *mix, int frames)
{
    int32_t mono[NDS_BLOCK + 8];
    for (int i = 0; i < NDS_VOICES; i++)
    {
        nds_voice_t *v = &p->s.voice[i];
        nds_sound_t *s = &m->sound[i];
        if (!v->active) continue;
        if (!(s->gain[0] | s->gain[1] | s->target[0] | s->target[1]))
        {
            nds_voice_move(v, frames);
            s->stale = true;
            continue;
        }
        if (v->kind == NDS_WAVE) wave_block(m, s, v, mix, mono, frames);
        else
        {
            step_block(s, v, mono, frames);
            s->last = mono[frames - 1];
            nds_pan(mono, mix, frames, s->gain);
        }
        s->stale = false;
    }
}

static __attribute__((noinline)) void finish(nds_mixer_t *m, int32_t *mix, int16_t *out, int frames)
{
    int32_t left = m->click[0], right = m->click[1];
    if (left | right)
    {
        for (int i = 0; i < frames; i++)
        {
            mix[2 * i] += left;
            mix[2 * i + 1] += right;
            left -= left / 64;
            right -= right / 64;
        }
        // Two steps of the output. Over soon, so that seeks can be exact.
        if (left < 4096 && left > -4096) left = 0;
        if (right < 4096 && right > -4096) right = 0;
        m->click[0] = left;
        m->click[1] = right;
    }
    for (int i = 0; i < 2 * frames;)
    {
        i += nds_round(mix + i, out + i, 2 * frames - i);
        for (int k = 0; k < 4 && i < 2 * frames; k++, i++) out[i] = soft((mix[i] + 1024) >> 11);
    }
}

void nds_mix(nds_mixer_t *m, nds_player_t *p, int16_t *out, int frames)
{
    int32_t mix[2 * NDS_BLOCK];
    memset(mix, 0, 8 * frames);
    add_voices(m, p, mix, frames);
    finish(m, mix, out, frames);
}
