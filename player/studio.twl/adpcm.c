#include <math.h>
#include <string.h>
#include "adpcm.h"

static const int16_t steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const int8_t turns[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static inline int clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static inline void ima_step(ima_t *s, int code)
{
    const int step = steps[s->index];
    int d = step >> 3;
    if (code & 4) d += step;
    if (code & 2) d += step >> 1;
    if (code & 1) d += step >> 2;
    s->value = clip16(code & 8 ? s->value - d : s->value + d);
    s->index += turns[code & 7];
    if (s->index < 0) s->index = 0;
    if (s->index > 88) s->index = 88;
}

static inline int ima_code(ima_t *s, int sample)
{
    int d = sample - s->value, step = steps[s->index], code = 0;
    if (d < 0) { code = 8; d = -d; }
    if (d >= step) { code |= 4; d -= step; }
    step >>= 1;
    if (d >= step) { code |= 2; d -= step; }
    step >>= 1;
    if (d >= step) code |= 1;
    ima_step(s, code);
    return code;
}

void ima_encode(ima_t *s, const int16_t in[IMA_FRAMES], uint8_t out[IMA_BLOCK])
{
    s->value = in[0];
    out[0] = s->value;
    out[1] = s->value >> 8;
    out[2] = s->index;
    out[3] = 0;
    for (int i = 1, o = 4; o < IMA_BLOCK; i += 2, o++)
    {
        int low = ima_code(s, in[i]);
        out[o] = low | ima_code(s, in[i + 1]) << 4;
    }
}

int ima_decode(const uint8_t *p, int bytes, int16_t *out)
{
    ima_t s = {(int16_t)(p[0] | p[1] << 8), p[2] > 88 ? 88 : p[2]};
    const int groups = (bytes - 4) / 4;
    *out++ = s.value;
    p += 4;
    for (int i = 0; i < groups * 4; i++, p++)
    {
        ima_step(&s, *p & 15);
        *out++ = s.value;
        ima_step(&s, *p >> 4);
        *out++ = s.value;
    }
    return 1 + groups * 8;
}

// ---------------------------------------------------------------------------

static void put16(uint8_t *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
static unsigned get16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

uint32_t wav_bytes(bool pcm, uint32_t frames)
{
    return pcm ? frames * 2 : (frames + IMA_FRAMES - 1) / IMA_FRAMES * IMA_BLOCK;
}

void wav_head(uint8_t out[WAV_HEAD], bool pcm, uint32_t frames)
{
    const uint32_t bytes = wav_bytes(pcm, frames);
    memset(out, 0, WAV_HEAD);
    memcpy(out, "RIFF", 4);
    put32(out + 4, WAV_HEAD - 8 + bytes);
    memcpy(out + 8, "WAVEfmt ", 8);
    uint8_t *f = out + 20, *next;
    put16(f, pcm ? 1 : 0x11);
    put16(f + 2, 1);
    put32(f + 4, VOICE_RATE);
    put32(f + 8, pcm ? VOICE_RATE * 2 : VOICE_RATE * IMA_BLOCK / IMA_FRAMES);
    put16(f + 12, pcm ? 2 : IMA_BLOCK);
    put16(f + 14, pcm ? 16 : 4);
    if (pcm) { put32(out + 16, 16); next = f + 16; }
    else
    {
        put32(out + 16, 20);
        put16(f + 16, 2);
        put16(f + 18, IMA_FRAMES);
        next = f + 20;
        memcpy(next, "fact", 4);
        put32(next + 4, 4);
        put32(next + 8, frames);
        next += 12;
    }
    // A filler chunk up to the last eight bytes of the sector.
    memcpy(next, "JUNK", 4);
    put32(next + 4, out + WAV_HEAD - 8 - (next + 8));
    memcpy(out + WAV_HEAD - 8, "data", 4);
    put32(out + WAV_HEAD - 4, bytes);
}

bool wav_read(const uint8_t *p, size_t n, uint32_t file, wav_t *w)
{
    memset(w, 0, sizeof(*w));
    if (n > file) n = file;
    if (n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return false;
    uint32_t fact = 0;
    bool form = false;
    for (size_t at = 12; at + 8 <= n; )
    {
        const uint32_t size = get32(p + at + 4);
        const uint8_t *b = p + at + 8;
        const size_t room = n - at - 8;
        if (!memcmp(p + at, "data", 4))
        {
            if (!form) return false;
            w->start = at + 8;
            w->bytes = file - w->start;
            if (size && size < w->bytes) w->bytes = size;
            if (w->pcm) { w->bytes &= ~1u; w->frames = w->bytes / 2; return true; }
            const uint32_t rest = w->bytes % w->block;
            w->frames = w->bytes / w->block * w->per_block;
            if (rest >= 4) w->frames += 1 + (rest - 4) / 4 * 8;
            if (fact && fact < w->frames) w->frames = fact;
            return true;
        }
        if (!memcmp(p + at, "fmt ", 4))
        {
            if (size < 16 || room < 16 || get16(b + 2) != 1) return false;
            const unsigned tag = get16(b), bits = get16(b + 14);
            w->rate = get32(b + 4);
            w->block = get16(b + 12);
            w->pcm = tag == 1;
            if (w->rate < 4000 || w->rate > 48000) return false;
            if (w->pcm ? bits != 16 || w->block != 2 : tag != 0x11 || bits != 4) return false;
            if (!w->pcm)
            {
                if (w->block < 8 || w->block > 2048 || w->block % 4) return false;
                w->per_block = (w->block - 4) * 2 + 1;
            }
            else w->per_block = 1;
            form = true;
        }
        if (!memcmp(p + at, "fact", 4) && size >= 4 && room >= 4) fact = get32(b);
        if (size > room || size + (size & 1) > room) return false;
        at += 8 + size + (size & 1);
    }
    return false;
}

// ---------------------------------------------------------------------------

void conv_open(conv_t *c, uint32_t from, uint32_t to)
{
    memset(c, 0, sizeof(*c));
    c->step = (uint32_t)((((uint64_t)from << 20) + to / 2) / to);
    // 18 taps of the lower rate, an even number.
    const double ratio = from > to ? (double)from / to : 1.0;
    c->taps = (int)(ratio * 9 + 0.999) * 2;
    if (c->taps > CONV_TAPS) c->taps = CONV_TAPS;
    const double cut = 0.90 / ratio, half = c->taps / 2, pi = 3.14159265358979323846;
    // Sine and window run as rotations: four calls of sin and cos in all.
    const double w = pi * cut, v = pi / half, d = 1.0 / CONV_PHASES;
    const double sw = sin(w), cw = cos(w), sv = sin(v), cv = cos(v);
    const double swd = sin(w * d), cwd = cos(w * d), svd = sin(v * d), cvd = cos(v * d);
    // Phase p, tap k: the distance is k - (half - 1) - p / PHASES.
    double s0 = sin(-w * (half - 1)), c0 = cos(-w * (half - 1)), s1 = sin(-v * (half - 1)), c1 = cos(-v * (half - 1));
    for (int p = 0; p < CONV_PHASES; p++)
    {
        double s = s0, o = c0, a = s1, b = c1, sum = 0, tap[CONV_TAPS];
        for (int k = 0; k < c->taps; k++)
        {
            const double x = k - (half - 1) - p * d;
            // Blackman: 0.42 + 0.5 cos + 0.08 cos 2v
            const double window = 0.42 + 0.5 * b + 0.08 * (2 * b * b - 1);
            tap[k] = (x > -1e-6 && x < 1e-6 ? w : s / x) * window;
            sum += tap[k];
            const double ns = s * cw + o * sw, nb = b * cv - a * sv;
            o = o * cw - s * sw; s = ns;
            a = a * cv + b * sv; b = nb;
        }
        int total = 0, big = 0;
        int16_t *t = c->table + p * c->taps;
        for (int k = 0; k < c->taps; k++)
        {
            const double x = tap[k] / sum * 16384;
            t[k] = (int)(x < 0 ? x - 0.5 : x + 0.5);
            total += t[k];
            if (t[k] > t[big]) big = k;
        }
        t[big] += 16384 - total;
        // One phase on: x becomes smaller by d.
        const double ns = s0 * cwd - c0 * swd, na = s1 * cvd - c1 * svd;
        c0 = c0 * cwd + s0 * swd; s0 = ns;
        c1 = c1 * cvd + s1 * svd; s1 = na;
    }
    c->fill = c->taps / 2 - 1;
}

int conv_room(const conv_t *c) { return (int)(sizeof(c->in) / sizeof(*c->in)) - c->fill; }

void conv_put(conv_t *c, const int16_t *in, int n)
{
    memcpy(c->in + c->fill, in, n * 2);
    c->fill += n;
}

void conv_flush(conv_t *c)
{
    int n = c->taps / 2, room = conv_room(c);
    if (n > room) n = room;
    memset(c->in + c->fill, 0, n * 2);
    c->fill += n;
}

int conv_get(conv_t *c, int16_t *out, int max)
{
    int n = 0;
    uint32_t at = c->at;
    const int taps = c->taps;
    while (n < max)
    {
        const int i = at >> 20;
        if (i + taps > c->fill) break;
        const int16_t *x = c->in + i, *t = c->table + ((at >> 14) & (CONV_PHASES - 1)) * taps, *end = t + taps;
        int32_t sum = 8192;
        do
        {
            sum += x[0] * t[0];
            sum += x[1] * t[1];
            x += 2;
            t += 2;
        } while (t != end);
        out[n++] = clip16(sum >> 14);
        at += c->step;
    }
    int used = at >> 20;
    if (used > c->fill) used = c->fill;     // the next output lies ahead
    if (used && (n < max || used >= CONV_CHUNK / 2))
    {
        memmove(c->in, c->in + used, (c->fill - used) * 2);
        c->fill -= used;
        at -= (uint32_t)used << 20;
    }
    c->at = at;
    return n;
}

// ---------------------------------------------------------------------------

int effect_speed(int fx) { return fx == FX_FAST ? 384 : fx == FX_SLOW ? 184 : 256; }

// sin(2 pi i / 64) in Q14, first quarter
static const int16_t quarter[17] = {0, 1606, 3196, 4756, 6270, 7723, 9102, 10394, 11585, 12665, 13623, 14449, 15137, 15679,
                                    16069, 16305, 16384};
static int wave(uint32_t phase)     // 32 bits around
{
    const int i = phase >> 26, k = i & 31, q = quarter[k > 16 ? 32 - k : k];
    return i & 32 ? -q : q;
}

void robot_open(robot_t *r) { memset(r, 0, sizeof(*r)); }

// A comb gives every sound the same 125 Hz pitch, a slow ring modulator the
// rattle. The comb has a gain of one at most.
void robot_run(robot_t *r, int16_t *s, int n)
{
    for (int i = 0; i < n; i++)
    {
        int16_t *old = &r->comb[r->at];
        const int y = (s[i] * 90 + *old * 166) >> 8;
        *old = y;
        r->at = (r->at + 1) & 127;
        const int m = 10240 + (wave(r->phase) >> 1);        // 0.125 .. 1.125
        r->phase += (uint32_t)(62.5 / VOICE_RATE * 4294967296.0);
        s[i] = clip16(((y * m) >> 2) * 3 >> 12);             // the comb took 6 dB
    }
}

int voice_gain(int peak)
{
    if (peak < 1) return 256;
    const int g = 26000 * 256 / peak;
    return g < 256 ? 256 : g > 6 * 256 ? 6 * 256 : g;
}

void voice_scale(int16_t *s, int n, int gain)
{
    if (gain == 256) return;
    for (int i = 0; i < n; i++) s[i] = clip16((s[i] * gain) >> 8);
}

void hum_run(hum_t *h, int16_t *s, int n)
{
    int32_t low = h->low;
    for (int i = 0; i < n; i++)
    {
        const int32_t x = s[i] * 256;
        low += (x - low) >> 5;          // 16000 / 2 pi / 32 = 80 Hz
        s[i] = clip16((x - low) >> 8);
    }
    h->low = low;
}

// ---------------------------------------------------------------------------

void peaks_open(peaks_t *p, uint32_t per)
{
    memset(p, 0, sizeof(*p));
    p->per = p->left = per ? per : 1;
}

void peaks_run(peaks_t *p, const int16_t *s, int n)
{
    int now = p->now;
    uint32_t left = p->left;
    for (int i = 0; i < n; i++)
    {
        const int v = s[i] < 0 ? -(s[i] + 1) : s[i];
        if (v > now) now = v;
        if (--left) continue;
        if (p->count == PEAKS)
        {
            for (int k = 0; k < PEAKS / 2; k++) p->top[k] = p->top[2 * k] > p->top[2 * k + 1] ? p->top[2 * k] : p->top[2 * k + 1];
            p->count = PEAKS / 2;
            // This column is only half done now.
            left = p->per;
            p->per *= 2;
            continue;
        }
        p->top[p->count++] = now >> 8;
        now = 0;
        left = p->per;
    }
    p->now = now;
    p->left = left;
}

int peaks_all(const peaks_t *p)
{
    int m = p->now >> 8;
    for (int i = 0; i < p->count; i++) if (p->top[i] > m) m = p->top[i];
    return m;
}
