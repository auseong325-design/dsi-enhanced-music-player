// Host test: equalizer and the resampler's split (Q29 + quantize) output.
//
// 1. resampler_pull_q29() + resampler_quantize() == resampler_pull(), bit
//    for bit, on both accumulation paths, mono and stereo, with dither.
// 2. Each band's gain at its centre matches the design within 0.05 dB, and
//    a single boosted band is compensated by the preamp.
// 3. The fixed-point filters stay within 0.02 LSB (16-bit) RMS of a double
//    precision reference, for all presets (quiet and loud signals).
// 4. Switching a band on or off while playing leaves no step.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eq.h"
#include "resampler.h"

#define FS (33513982.0 / 704.0)
#define ONE_Q29 536870912.0

static int fails;

static void check(int ok, const char *what)
{
    if (!ok)
    {
        printf("FAIL %s\n", what);
        fails++;
    }
}

// --- 1 ----------------------------------------------------------------------

static void split_matches(int rate, int ch, int bits)
{
    resampler_t *a = malloc(sizeof(*a)), *b = malloc(sizeof(*b));
    resampler_init(a, rate, ch, bits, 29205);
    resampler_init(b, rate, ch, bits, 29205);
    static int32_t in[1000 * 2];
    static int16_t oa[4096 * 2], ob[4096 * 2];
    static int32_t q[4096 * 2];
    uint32_t lcg = 777;
    long diff = 0, total = 0;
    for (int blk = 0; blk < 60; blk++)
    {
        for (int i = 0; i < 1000 * ch; i++)
        {
            lcg = lcg * 1664525u + 1013904223u;
            int32_t v = (int32_t)(lcg & 0xFFFFFF00u);   // full scale noise: clips too
            if (bits <= 16)
                v &= (int32_t)0xFFFF0000;
            in[i] = v;
        }
        resampler_push(a, in, 1000);
        resampler_push(b, in, 1000);
        int na = resampler_pull(a, oa, 4096);
        int nb = resampler_pull_q29(b, q, 4096);
        resampler_quantize(b, q, ob, nb);
        if (na != nb)
            diff++;
        for (int i = 0; i < na * 2 && i < nb * 2; i++)
            diff += oa[i] != ob[i];
        total += na * 2;
    }
    char what[80];
    snprintf(what, sizeof(what), "split output %d Hz %d ch %d bit (%ld of %ld differ)", rate, ch, bits,
             diff, total);
    check(diff == 0 && a->clipped == b->clipped && a->clipped > 0, what);
    free(a);
    free(b);
}

// --- reference ----------------------------------------------------------------

static const double freqs[EQ_BANDS] = { 31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

// Double precision chain, same order, same preamp.
typedef struct {
    int n;
    double c[EQ_BANDS][5];
    double st[EQ_BANDS][4];
    double pre;
} ref_t;

// The integer coefficients the EQ uses (so only its arithmetic is tested).
static void ref_set(ref_t *r, const eq_t *eq)
{
    r->pre = eq->pre_target / 1073741824.0;
    r->n = 0;
    memset(r->st, 0, sizeof(r->st));
    for (int b = 0; b < EQ_BANDS; b++)
        if (eq->gain[b])
        {
            for (int k = 0; k < 5; k++)
                r->c[r->n][k] = eq_coef[b][eq->gain[b] - EQ_MIN_DB][k] / 268435456.0;
            r->n++;
        }
}

static double ref_run(ref_t *r, double x)
{
    if (r->n)
        x *= r->pre;
    for (int k = 0; k < r->n; k++)
    {
        double *s = r->st[k], *c = r->c[k];
        double y = c[0] * x + c[1] * s[0] + c[2] * s[1] + c[3] * s[2] + c[4] * s[3];
        s[1] = s[0];
        s[0] = x;
        s[3] = s[2];
        s[2] = y;
        x = y;
    }
    return x;
}

// --- 2 ----------------------------------------------------------------------

static double sine_gain_db(eq_t *eq, double f)
{
    enum { N = 4096 };
    static int32_t buf[N * 2];
    double amp = 0.25 * ONE_Q29, ph = 0, w = 2 * M_PI * f / FS;
    eq_reset(eq);
    double pin = 0, pout = 0;
    // Settle for 1.5 s (31 Hz bands ring for a while), then measure 1 s.
    for (int blk = 0; blk < 30; blk++)
    {
        for (int i = 0; i < N; i++)
        {
            int32_t v = (int32_t)lrint(amp * sin(ph));
            ph += w;
            buf[2 * i] = buf[2 * i + 1] = v;
            if (blk >= 18)
                pin += (double)v * v;
        }
        eq_process(eq, buf, N, 2);
        if (blk >= 18)
            for (int i = 0; i < N; i++)
                pout += (double)buf[2 * i] * buf[2 * i];
    }
    return 10 * log10(pout / pin);
}

static void band_gains(void)
{
    eq_t *eq = malloc(sizeof(*eq));
    for (int b = 0; b < EQ_BANDS; b++)
    {
        for (int db = -12; db <= 12; db += 6)
        {
            if (!db)
                continue;
            int8_t g[EQ_BANDS] = { 0 };
            g[b] = (int8_t)db;
            eq_init(eq);
            eq_set(eq, g);
            double want = db - (db > 0 ? db : 0);   // auto preamp
            double got = sine_gain_db(eq, freqs[b]);
            char what[80];
            snprintf(what, sizeof(what), "band %s at %+d dB: %.3f dB, want %.3f", eq_band_label[b], db, got,
                     want);
            check(fabs(got - want) < 0.05, what);
        }
    }
    int8_t flat[EQ_BANDS] = { 0 };
    eq_init(eq);
    eq_set(eq, flat);
    check(!eq_active(eq), "flat is bypass");
    free(eq);
}

// --- 3 ----------------------------------------------------------------------

static void accuracy(void)
{
    enum { N = 2048 };
    static int32_t buf[N * 2];
    eq_t *eq = malloc(sizeof(*eq));
    ref_t *ref = malloc(sizeof(*ref));
    double worst = 0;
    for (int p = 1; p < eq_preset_count; p++)
    {
        for (int level = 0; level < 2; level++)
        {
            eq_init(eq);
            eq_set(eq, eq_presets[p].gain);
            eq_reset(eq);
            ref_set(ref, eq);
            // Pink-ish noise (sum of a slow and a fast random walk), -40 dBFS or -6 dBFS peak.
            double amp = (level ? 0.5 : 0.01) * ONE_Q29;
            uint32_t lcg = 99 + p;
            double slow = 0, err2 = 0;
            long n = 0;
            for (int blk = 0; blk < 24; blk++)
            {
                for (int i = 0; i < N; i++)
                {
                    lcg = lcg * 1664525u + 1013904223u;
                    double r = ((lcg >> 8) / 8388608.0) - 1.0;
                    slow = slow * 0.995 + r * 0.05;
                    int32_t v = (int32_t)lrint(amp * (0.6 * slow + 0.4 * r));
                    buf[2 * i] = buf[2 * i + 1] = v;
                }
                double want[N];
                for (int i = 0; i < N; i++)
                    want[i] = ref_run(ref, buf[2 * i]);
                eq_process(eq, buf, N, 2);
                for (int i = 0; i < N; i++)
                {
                    double e = (buf[2 * i] - want[i]) / 16384.0;   // in 16-bit LSB
                    err2 += e * e;
                    n++;
                    if (buf[2 * i] != buf[2 * i + 1])
                        err2 += 1e9;
                }
            }
            double rms = sqrt(err2 / n);
            if (rms > worst)
                worst = rms;
            char what[96];
            snprintf(what, sizeof(what), "preset %d level %d: error %.5f LSB rms", p, level, rms);
            check(rms < 0.02, what);
        }
    }
    printf("EQ accuracy: worst %.5f LSB rms (16-bit)\n", worst);
    free(eq);
    free(ref);
}

// --- 4 ----------------------------------------------------------------------

static void switching(void)
{
    enum { N = 256 };
    static int32_t buf[N * 2];
    eq_t *eq = malloc(sizeof(*eq));
    eq_init(eq);
    double ph = 0, w = 2 * M_PI * 80 / FS, amp = 0.5 * ONE_Q29;
    int32_t prev = 0;
    double worst = 0;
    int8_t g[EQ_BANDS] = { 0 };
    for (int blk = 0; blk < 400; blk++)
    {
        // Every 40 blocks: toggle the 63 Hz band, and move the 1 kHz band.
        if (blk % 40 == 20)
        {
            g[1] = g[1] ? 0 : 3;
            g[5] = (int8_t)((blk / 40) % 5 - 2);
            eq_set(eq, g);
        }
        for (int i = 0; i < N; i++)
        {
            buf[2 * i] = buf[2 * i + 1] = (int32_t)lrint(amp * sin(ph));
            ph += w;
        }
        eq_process(eq, buf, N, 2);
        for (int i = 0; i < N; i++)
        {
            double d = fabs((double)buf[2 * i] - prev) / ONE_Q29;
            if (blk > 0 && d > worst)
                worst = d;
            prev = buf[2 * i];
        }
    }
    // An 80 Hz sine at 0.5 FS moves at most 0.0053 FS per sample; a click
    // would be far larger.
    char what[80];
    snprintf(what, sizeof(what), "switching: largest step %.4f FS", worst);
    check(worst < 0.012, what);
    free(eq);
}

// The filters rely on b1 = a1 (peaking): -a1 * (y1 - x1).
static void table_shape(void)
{
    int bad = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        for (int g = 0; g < EQ_STEPS; g++)
            bad += eq_coef[b][g][1] != -eq_coef[b][g][3];
    check(bad == 0, "table: b1 == a1");
}

int main(void)
{
    table_shape();
    split_matches(44100, 2, 16);
    split_matches(48000, 1, 16);
    split_matches(44100, 2, 24);
    split_matches(96000, 2, 24);
    split_matches(22050, 1, 24);
    band_gains();
    accuracy();
    switching();
    printf(fails ? "EQ TEST: %d FAILED\n" : "EQ TEST PASS\n", fails);
    return fails != 0;
}
