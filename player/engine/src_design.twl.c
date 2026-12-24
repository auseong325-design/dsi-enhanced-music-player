#include <math.h>
#include <stdlib.h>
#include "resampler.h"

// Tables for rates outside src_tables.c, designed on first use with the rules
// of tools/gen_src_tables.py. Console streams and old samples use rates such
// as 13379, 32728 or 37800 Hz. The ring keeps L and M valid for a segment that
// is still audible while the next track already decodes at another rate.
#ifdef MUSIC_NTR
#define DESIGN_DB 60.0
#define TAPS_FOR(r) ((r) < 32000 ? 64 : (r) <= 48000 ? 32 : 48)
#else
#define DESIGN_DB 90.0
#define TAPS_FOR(r) ((r) < 40000 ? 96 : (r) <= 48000 ? 48 : 76)
#endif
#define MAX_PHASES 320
static src_table_t designed[8];
static unsigned design_next;

static double bessel_i0(double x)
{
    double s = 1, t = 1;
    for (int k = 1; k < 60 && t > 1e-12 * s; k++)
    {
        t *= (x / (2 * k)) * (x / (2 * k));
        s += t;
    }
    return s;
}

static double best_ratio(double step, int max_l, int *l, int *m)
{
    double best = 1;
    for (int L = 1; L <= max_l; L++)
    {
        int M = (int)(L * step + 0.5);
        if (M < 1 || M > 3 * L) continue;
        double err = fabs(L * step / M - 1);
        if (err < best - 1e-9)
        {
            best = err;
            *l = L;
            *m = M;
        }
    }
    return best;
}

static bool design(src_table_t *t, int rate)
{
    const double out = (double)OUT_RATE_NUM / OUT_RATE_DEN, pi = 3.14159265358979323846;
    int taps = TAPS_FOR(rate), L = 0, M = 0;
    int fit = 2 * (FAST_COEF_BYTES / (taps * 4)) - 1;
    if (best_ratio(rate / out, fit, &L, &M) > 300e-6)
        best_ratio(rate / out, MAX_PHASES, &L, &M);
    if (!L) return false;

    double trans = (DESIGN_DB - 7.95) * rate / (14.36 * (taps - 1)), pass, stop;
#ifdef MUSIC_NTR
    if (rate > out) { pass = (out - trans) / 2; stop = pass + trans; }
#else
    if (rate >= 40000) { pass = 20000; stop = pass + trans; }
#endif
    else { stop = rate / 2.0; pass = stop - trans; }

    // The window as a table over the distance from the centre. Linear
    // interpolation over 512 steps stays below the coefficient rounding that
    // matters at this attenuation, and replaces a Bessel series per tap.
    enum { STEPS = 512 };
    int32_t *coef = malloc((size_t)(L / 2 + 1) * taps * sizeof(int32_t));
    float *window = malloc((STEPS + 2) * sizeof(float));
    double *row = malloc(taps * sizeof(double));
    bool ok = coef && window && row;
    if (ok)
    {
        double beta = 0.1102 * (DESIGN_DB - 8.7), scale = 1 / bessel_i0(beta);
        for (int i = 0; i <= STEPS; i++)
        {
            double u = (double)i / STEPS;
            window[i] = (float)(bessel_i0(beta * sqrt(1 - u * u)) * scale);
        }
        window[STEPS + 1] = window[STEPS];
        double wc = (pass + stop) / rate;       // cutoff over the input Nyquist
        double turn = 2 * cos(pi * wc);
        for (int p = 0; p <= L / 2; p++)
        {
            double at = 1 - taps / 2 - (double)p / L, sum = 0;
            // sin(pi wc d) for d = at, at+1, ... by the two-term recurrence.
            double s0 = sin(pi * wc * (at - 1)), s1 = sin(pi * wc * at);
            for (int k = 0; k < taps; k++, at += 1)
            {
                double u = fabs(at) * (STEPS / (taps / 2.0));
                int i = (int)u;
                double w = i >= STEPS ? window[STEPS] : window[i] + (u - i) * (window[i+1] - window[i]);
                row[k] = (fabs(at) < 1e-9 ? wc : s1 / (pi * at)) * w;
                sum += row[k];
                double s2 = turn * s1 - s0;
                s0 = s1;
                s1 = s2;
            }
            int32_t *c = coef + p * taps, rest = 1 << 30;
            for (int k = 0; k < taps; k++)
            {
                c[k] = (int32_t)floor(row[k] / sum * (1 << 30) + 0.5);
                rest -= c[k];
            }
            c[taps / 2 - 1] += rest;
        }
    }
    free(window);
    free(row);
    if (!ok) { free(coef); return false; }
    *t = (src_table_t){rate, L, M, taps, (int)pass, (int)stop, coef};
    return true;
}

// Synthesizers render at the output rate. One input frame is one output frame.
static const int32_t unity[4] = {0, 1 << 30, 0, 0};
static const src_table_t passthrough = {
    SYNTH_RATE, 1, 1, 4, 20000, 24000, unity
};

const src_table_t *resampler_design(int rate, const int32_t *active)
{
    if (rate == passthrough.rate) return &passthrough;
    for (int i = 0; i < 8; i++)
        if (designed[i].rate == rate) return &designed[i];
    if (rate < 2000 || rate > 100000) return NULL;
    // Never drop the table the filter may be running on.
    src_table_t *t = &designed[design_next];
    if (t->coef && t->coef == active) t = &designed[design_next = (design_next + 1) % 8];
    src_table_t made;
    if (!design(&made, rate)) return NULL;
    free((void *)t->coef);
    *t = made;
    design_next = (design_next + 1) % 8;
    return t;
}
