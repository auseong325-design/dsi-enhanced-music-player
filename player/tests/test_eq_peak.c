// Bounded automatic gain and live preset changes at the DSi output rate.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "eq.h"

#define FS (33513982.0 / 704)
#define ONE 536870912.0
#define BLOCK 237
static eq_t eq;
static int32_t x[2 * BLOCK];
static const int8_t boost[10] = {12,12,12,12,12,12,12,12,12,12};
static const int8_t cut[10] = {-12,-12,-12,-12,-12,-12,-12,-12,-12,-12};
static const int8_t flat[10];
static int failures;

// Check the complete cascade including the preamp against a dense frequency sweep.
static double sweep(const int8_t *g)
{
    eq_init(&eq);
    eq_set(&eq, g);
    eq_reset(&eq);
    double max = 0;
    for (int n = 0; n <= 4096; n++)
    {
        double f = 10 * pow(2380.0, n / 4096.0);
        double w = 2 * M_PI * f / FS;
        double c = cos(w), s = sin(w);
        double h = eq.pre_target / 1073741824.0;
        h *= h;
        for (int b = 0; b < EQ_BANDS; b++)
        {
            const int32_t *a = eq_coef[b][g[b] - EQ_MIN_DB];
            double nr = (a[0] + (double)a[2]) * c + a[1], ni = (a[0] - (double)a[2]) * s;
            double dr = (268435456.0 - a[4]) * c - a[3], di = (268435456.0 + a[4]) * s;
            h *= (nr*nr + ni*ni) / (dr*dr + di*di);
        }
        if (h > max) max = h;
    }
    if (max > 1.001) failures++;
    return 10 * log10(max);
}

static void live(int channels, int which)
{
    eq_init(&eq);
    static const int ids[] = {9,8,11,0,1,4};
    double peak = 0, prev = 0, step = 0;
    int clips = 0;
    for (int b = 0; b < 960; b++)
    {
        if (b < 800 && b % 7 == 0)
        {
            int k = (b/7) % 8;
            eq_set(&eq, k == 6 ? boost : k == 7 ? cut : eq_presets[ids[k]].gain);
        }
        if (b == 800)
            eq_set(&eq, flat);
        for (int i = 0; i < BLOCK; i++)
        {
            double t = 2 * M_PI * (b * BLOCK + i) / FS;
            double val = which == 0 ? 0 : which == 1 ? .9 * sin(t * 63) :
                .32 * sin(t * 31.5) + .26 * sin(t * 2000) + .24 * sin(t * 8000);
            x[2*i] = (int32_t)lrint(val * ONE);
            x[2*i+1] = channels == 2 ? -x[2*i] : 0;
        }
        eq_process(&eq, x, BLOCK, channels);
        for (int i = 0; i < BLOCK; i++)
        {
            double v = x[2*i] / ONE;
            if (fabs(v) > peak) peak = fabs(v);
            if (fabs(v - prev) > step) step = fabs(v - prev);
            prev = v;
            if (fabs(v) * (29205.0 / 32768) >= 1) clips++;
            if (channels == 1) assert(x[2*i+1] == 0);
        }
    }
    if (clips || eq_active(&eq) || (!which && peak) || (which == 1 && step > 0.03)) failures++;
    printf("EQ live ch=%d signal=%d peak=%.5f step=%.5f clips=%d\n",channels,which,peak,step,clips);
}

int main(void)
{
    for (int i = 0; i < eq_preset_count; i++)
        printf("preset %2d peak %+6.3f dB\n", i, sweep(eq_presets[i].gain));
    printf("all +12 dB peak %+.3f dB\n",sweep(boost));
    unsigned state = 17;
    for (int n = 0; n < 150; n++)
    {
        int8_t g[10];
        for (int b = 0; b < 10; b++)
        {
            state = state * 1664525u + 1013904223u;
            g[b] = (int)((state >> 16) % 25) - 12;
        }
        sweep(g);
    }
    for (int c = 1; c <= 2; c++)
        for (int s = 0; s < 3; s++) live(c, s);
    printf("EQ composite and transitions: %d failures\n", failures);
    return failures != 0;
}
