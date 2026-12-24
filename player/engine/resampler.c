// Rational polyphase resampler. See resampler.h and tools/gen_src_tables.py.
//
// Per output frame: taps multiply-accumulates per channel, an optional
// headroom gain, then TPDF dither of +/-1 LSB and rounding to 16 bits with
// saturation. Two accumulation paths give the same Q29 result:
//
// - 16-bit sources (MP3, 16-bit FLAC): frames are stored packed (L | R << 16)
//   and each tap adds (c * s) >> 16 with the ARMv5TE SMLAWB/SMLAWT
//   instructions (src_dot16_arm.s, one cycle each). Coefficients keep their
//   full Q30 precision; the per-tap truncation totals < 0.01 output LSB.
// - Deeper sources: Q31 samples x Q30 coefficients into a 64-bit accumulator
//   (SMLAL), high word.
//
// Tables store phases 0..L/2 only; phase L-p is phase p reversed (the
// prototype filter is symmetric). The active table is copied into ITCM when
// it fits (all common rates), so the inner loop never misses the cache:
// reading coefficients from main RAM made resampling cost 40-47% of the ARM9
// on hardware. Only one resampler may be active at a time (they share that
// buffer).

#include <stddef.h>
#include <string.h>

#include "engine_platform.h"
#include "resampler.h"

static int32_t fast_coef[FAST_COEF_BYTES / 4] ENGINE_FAST_DATA;
static const int32_t *active_coef;

// State for one src_run_arm() call; the field offsets are used by
// src_dot16_arm.s.
typedef struct {
    const int32_t *coef;    // 0   stored phases (Q30)
    const void *x;          // 4   packed s16 (L | R << 16) or Q31 left
    int32_t taps;           // 8
    int32_t L;              // 12
    int32_t M;              // 16
    int32_t phase;          // 20  in/out
    int32_t pos;            // 24  in/out
    int32_t last_pos;       // 28  produce while pos <= last_pos
    void *out;              // 32  s16 frames, or Q29 int32 frames (raw)
    int32_t count;          // 36  frames wanted
    uint32_t rng;           // 40  in/out
    int32_t headroom;       // 44  Q15, 32768 = unity
    uint32_t clipped;       // 48  in/out
    uint32_t flags;         // 52  mono=1, no dither=2, raw=4, Q31=8
    const int32_t *right;   // 56  Q31 right
} src_run_t;

#if defined(__arm__)   // 32-bit pointers: the layout the assembly uses
_Static_assert(offsetof(src_run_t, x) == 4, "src_run_t layout");
_Static_assert(offsetof(src_run_t, phase) == 20, "src_run_t layout");
_Static_assert(offsetof(src_run_t, out) == 32, "src_run_t layout");
_Static_assert(offsetof(src_run_t, rng) == 40, "src_run_t layout");
_Static_assert(offsetof(src_run_t, flags) == 52, "src_run_t layout");
_Static_assert(offsetof(src_run_t, right) == 56, "src_run_t layout");
#endif

static inline uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

// Q29 accumulator -> headroom gain, TPDF dither (+/-1 LSB), rounding to s16
// with saturation. Shared by both paths (and mirrored in the assembly).
static inline int16_t quant(int32_t hi, int32_t headroom, uint32_t *rng, bool dither,
                            uint32_t *clipped)
{
    int64_t scaled = headroom == 32768 ? hi : ((int64_t)hi * headroom) >> 15;

    int32_t tpdf = 0;
    if (dither)
    {
        uint32_t r = xorshift32(rng);
        // Triangular PDF spanning +/-1 output LSB (1 LSB = 2^14 in Q29).
        tpdf = (int32_t)(r & 0x3FFF) - (int32_t)((r >> 16) & 0x3FFF);
    }
    // Boosted EQ can reach either Q29 rail. Round before narrowing so that
    // adding dither cannot turn a positive overload into a negative sample.
    int32_t v = (int32_t)((scaled + tpdf + (1 << 13)) >> 14);

    if (v > 32767)
    {
        (*clipped)++;
        return 32767;
    }
    if (v < -32768)
    {
        (*clipped)++;
        return -32768;
    }
    return (int16_t)v;
}

#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
int src_run_arm(src_run_t *r);
void src_quant_arm(src_run_t *r);
#else
// SMLAW<y>: bits 47..16 of the 48-bit product, added modulo 2^32.
static inline int32_t smlaw(int32_t acc, int32_t c, int16_t s)
{
    return (int32_t)((uint32_t)acc + (uint32_t)(int32_t)(((int64_t)c * s) >> 16));
}

// 64-bit path, one channel. rev: walk the stored phase backwards.
static inline int32_t dot32(const int32_t *c, bool rev, const int32_t *x, int taps)
{
    int64_t a = 0;
    for (int k = 0; k < taps; k++)
        a += (int64_t)x[k] * (rev ? c[taps - 1 - k] : c[k]);
    return (int32_t)(a >> 32);
}

// Portable reference for both paths in src_dot16_arm.s.
static int src_run_c(src_run_t *r)
{
    int n = 0;
    while (n < r->count && r->pos <= r->last_pos)
    {
        bool rev = r->phase > r->L / 2;
        const int32_t *c = r->coef + (rev ? r->L - r->phase : r->phase) * r->taps;
        int32_t al = 0, ar = 0;
        if (r->flags & 8)
        {
            al = dot32(c, rev, (const int32_t *)r->x + r->pos, r->taps);
            if (!(r->flags & 1))
                ar = dot32(c, rev, r->right + r->pos, r->taps);
        }
        else
        {
            const uint32_t *x = (const uint32_t *)r->x + r->pos;
            for (int k = 0; k < r->taps; k++)
            {
                int32_t ck = rev ? c[r->taps - 1 - k] : c[k];
                al = smlaw(al, ck, (int16_t)x[k]);
                ar = smlaw(ar, ck, (int16_t)(x[k] >> 16));
            }
        }
        if (r->flags & 4)
        {
            int32_t *o = r->out;
            o[2 * n] = al;
            o[2 * n + 1] = (r->flags & 1) ? al : ar;
        }
        else
        {
            bool dither = !(r->flags & 2);
            int16_t l = quant(al, r->headroom, &r->rng, dither, &r->clipped);
            int16_t rr = (r->flags & 1) ? l : quant(ar, r->headroom, &r->rng, dither, &r->clipped);
            int16_t *o = r->out;
            o[2 * n] = l;
            o[2 * n + 1] = rr;
        }
        n++;
        r->phase += r->M;
        while (r->phase >= r->L)
        {
            r->phase -= r->L;
            r->pos++;
        }
    }
    return n;
}

#endif

const src_table_t *resampler_find(int rate)
{
    for (int i = 0; i < src_table_count; i++)
    {
        if (src_tables[i].rate == rate)
            return &src_tables[i];
    }
    return resampler_design(rate, active_coef);
}

bool resampler_init(resampler_t *rs, int rate, int channels, int bits, int32_t headroom_q15)
{
    const src_table_t *t = resampler_find(rate);
    if (t == NULL || channels < 1 || channels > 2)
        return false;

    memset(rs, 0, sizeof(*rs));
    rs->table = t;
    size_t bytes = (size_t)(t->L / 2 + 1) * t->taps * sizeof(int32_t);
    if (bytes <= FAST_COEF_BYTES)
    {
        memcpy(fast_coef, t->coef, bytes);
        rs->coef = fast_coef;
    }
    else
    {
        rs->coef = t->coef;
    }
    active_coef = t->coef;
    rs->taps = t->taps;
    rs->L = t->L;
    rs->M = t->M;
    rs->channels = channels;
    rs->s16 = bits <= 16;
    rs->headroom = rs->gain_target = headroom_q15;
    rs->gain_remaining = 0;
    rs->rng = 0x9E3779B9u;
    resampler_reset(rs);
    return true;
}

void resampler_set_gain(resampler_t *rs, int32_t q15)
{
    if (q15 == rs->gain_target) return;
    rs->gain_from = rs->headroom;
    rs->gain_target = q15;
    // Reduce immediately before louder material. Fade in increases over 21 ms.
    rs->gain_remaining = q15 > rs->headroom ? 1024 : 0;
    if (!rs->gain_remaining)
        rs->headroom = q15;
}

void resampler_free(resampler_t *rs)
{
    rs->table = NULL;
}

void resampler_reset(resampler_t *rs)
{
    // Start with taps/2-1 frames of silence so the first output sample is
    // centred on the first input sample (constant, known group delay).
    memset(&rs->u, 0, sizeof(rs->u));
    rs->phase = 0;
    rs->pos = 0;
    rs->fill = rs->taps / 2 - 1;
}

static void compact(resampler_t *rs)
{
    if (rs->pos == 0)
        return;
    int keep = rs->fill - rs->pos;
    if (rs->s16)
        memmove(&rs->u.x16[0], &rs->u.x16[rs->pos], keep * sizeof(uint32_t));
    else
    {
        for (int c = 0; c < rs->channels; c++)
            memmove(&rs->u.x32[c][0], &rs->u.x32[c][rs->pos], keep * sizeof(int32_t));
    }
    rs->fill = keep;
    rs->pos = 0;
}

int resampler_input_space(const resampler_t *rs)
{
    return SRC_BLOCK + SRC_MAX_TAPS - (rs->fill - rs->pos);
}

// To 16 bits in the high half, rounded. Exact when the source has no more.
static inline uint32_t round16(int32_t v)
{
#if defined(__arm__) && defined(__ARM_FEATURE_DSP) && !defined(__thumb__)
    int32_t r;
    __asm__("qadd %0, %1, %2" : "=r"(r) : "r"(v), "r"(0x8000));
    return r;
#else
    return v > INT32_MAX - 0x8000 ? INT32_MAX : v + 0x8000;
#endif
}

void resampler_push(resampler_t *rs, const int32_t *in, int count)
{
    if (rs->fill + count > SRC_BLOCK + SRC_MAX_TAPS)
        compact(rs);

    if (rs->s16)
    {
        uint32_t *x = &rs->u.x16[rs->fill];
        if (rs->channels == 2)
        {
            for (int i = 0; i < count; i++)
                x[i] = round16(in[2 * i]) >> 16 | (round16(in[2 * i + 1]) & 0xFFFF0000u);
        }
        else
        {
            for (int i = 0; i < count; i++)
            {
                uint32_t v = round16(in[i]);
                x[i] = v >> 16 | (v & 0xFFFF0000u);
            }
        }
    }
    else
    {
        int32_t *l = &rs->u.x32[0][rs->fill];
        if (rs->channels == 2)
        {
            int32_t *r = &rs->u.x32[1][rs->fill];
            for (int i = 0; i < count; i++)
            {
                l[i] = in[2 * i];
                r[i] = in[2 * i + 1];
            }
        }
        else
        {
            memcpy(l, in, count * sizeof(int32_t));
        }
    }
    rs->fill += count;
}

void resampler_push16(resampler_t *rs, const int16_t *in, int count)
{
    if (rs->fill + count > SRC_BLOCK + SRC_MAX_TAPS)
        compact(rs);

    uint32_t *x = &rs->u.x16[rs->fill];
    if (rs->channels == 2)
    {
        // Interleaved s16 in memory (little endian) is already L | R << 16.
        memcpy(x, in, count * sizeof(uint32_t));
    }
    else
    {
        for (int i = 0; i < count; i++)
            x[i] = (uint16_t)in[i] | ((uint32_t)(uint16_t)in[i] << 16);
    }
    rs->fill += count;
}

int resampler_boundary(const resampler_t *rs, uint16_t *phase)
{
    int left = rs->fill - rs->pos - (rs->taps / 2 - 1);
    int num = left * rs->L - rs->phase;
    int pending = num > 0 ? (num + rs->M - 1) / rs->M : 0;
    // Rounding up to the next output centre advances past this input
    // boundary by [0, M) phase units. Preserve it across gapless joins.
    if (phase) *phase = pending * rs->M - num;
    return pending;
}

int resampler_pending(const resampler_t *rs)
{
    return resampler_boundary(rs, NULL);
}

void resampler_push_silence(resampler_t *rs, int count)
{
    if (rs->fill + count > SRC_BLOCK + SRC_MAX_TAPS)
        compact(rs);
    if (rs->s16)
        memset(&rs->u.x16[rs->fill], 0, count * sizeof(uint32_t));
    else
    {
        for (int c = 0; c < rs->channels; c++)
            memset(&rs->u.x32[c][rs->fill], 0, count * sizeof(int32_t));
    }
    rs->fill += count;
}

// raw: Q29 accumulators into int32 frames instead of the output stage.
static ENGINE_HOT int pull(resampler_t *rs, void *out, int max_frames, bool raw)
{
    src_run_t r = {
        .coef = rs->coef, .x = &rs->u, .taps = rs->taps, .L = rs->L, .M = rs->M,
        .right = rs->s16 ? NULL : rs->u.x32[1],
        .phase = rs->phase, .pos = rs->pos, .last_pos = rs->fill - rs->taps,
        .out = out, .count = max_frames, .rng = rs->rng, .headroom = rs->headroom,
        .clipped = rs->clipped,
        .flags = (rs->channels == 1 ? 1u : 0u) | (rs->no_dither ? 2u : 0u) |
                 (raw ? 4u : 0u) | (rs->s16 ? 0u : 8u),
    };
#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
    int n = src_run_arm(&r);
#else
    int n = src_run_c(&r);
#endif
    rs->phase = r.phase;
    rs->pos = r.pos;
    rs->rng = r.rng;
    rs->clipped = r.clipped;
    return n;
}

// The fused output stage can use a 32-bit post-gain value for unity or
// attenuation (see the generator's L1 bound). Keep larger gains and live
// ramps on the wide quantizer even for callers outside player.c.
static __attribute__((noinline)) int pull_wide(resampler_t *rs, int16_t *out, int max_frames)
{
    int32_t buf[2 * 32];
    int n = 0;
    while (n < max_frames)
    {
        int request = max_frames - n < 32 ? max_frames - n : 32;
        int got = pull(rs, buf, request, true);
        resampler_quantize(rs, buf, out + 2 * n, got);
        n += got;
        if (got < request)
            break;
    }
    return n;
}

int resampler_pull(resampler_t *rs, int16_t *out, int max_frames)
{
    if (rs->gain_remaining || (uint32_t)rs->headroom > 32768)
        return pull_wide(rs, out, max_frames);
    return pull(rs, out, max_frames, false);
}

int resampler_pull_q29(resampler_t *rs, int32_t *out, int max_frames)
{
    return pull(rs, out, max_frames, true);
}

void resampler_quantize(resampler_t *rs, const int32_t *in, int16_t *out, int frames)
{
#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
    if (frames > 0 && !rs->gain_remaining && (uint32_t)rs->headroom <= 32768)
    {
        src_run_t r = {
            .x = in, .out = out, .count = frames, .rng = rs->rng,
            .headroom = rs->headroom, .clipped = rs->clipped,
            .flags = (rs->channels == 1 ? 1u : 0u) | (rs->no_dither ? 2u : 0u),
        };
        src_quant_arm(&r);
        rs->rng = r.rng;
        rs->clipped = r.clipped;
        return;
    }
#endif
    const bool dither = !rs->no_dither;
    int32_t h = rs->headroom;
    for (int i = 0; i < frames; i++)
    {
        if (rs->gain_remaining)
        {
            int remaining = --rs->gain_remaining;
            h = rs->gain_target - ((rs->gain_target - rs->gain_from) * remaining >> 10);
            rs->headroom = h;
        }
        int16_t l = quant(in[2 * i], h, &rs->rng, dither, &rs->clipped);
        out[2 * i] = l;
        out[2 * i + 1] = rs->channels == 2 ? quant(in[2 * i + 1], h, &rs->rng, dither, &rs->clipped) : l;
    }
}

double resampler_ratio(const resampler_t *rs)
{
    return (double)rs->L / (double)rs->M;
}
