// Host test: the sound modes on Q29 frames. Frequency response of each mode,
// removal of the centre, fades without a step, bit-exact return to the plain
// signal, any input range, any block split.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tone.h"

#define FS (33513982.0 / 704.0)
#define ONE 536870912.0
enum { N = 16384 };
static int32_t buf[2 * N], ref[2 * N];
static int fails;

static void check(int ok, const char *what)
{
    if (ok) return;
    printf("FAIL %s\n", what);
    fails++;
}

static void sine(double hz, double left, double right)
{
    for (int i = 0; i < N; i++)
    {
        double v = sin(2 * M_PI * hz * i / FS) * ONE;
        buf[2 * i] = (int32_t)(v * left);
        buf[2 * i + 1] = (int32_t)(v * right);
    }
}

// Level of one frequency in the settled half, in dB of full scale.
static double level(double hz, int ch)
{
    double a = 0, b = 0;
    for (int i = N / 2; i < N; i++)
    {
        double t = 2 * M_PI * hz * i / FS, w = 1 - cos(2 * M_PI * (i - N / 2) / (N / 2));
        a += buf[2 * i + ch] / ONE * cos(t) * w;
        b += buf[2 * i + ch] / ONE * sin(t) * w;
    }
    return 20 * log10(sqrt(a * a + b * b) * 4 / N + 1e-9);
}

static double gain(unsigned mode, double hz, double left, double right, int channels, int ch)
{
    static tone_t t;
    tone_init(&t);
    tone_set(&t, mode);
    tone_reset(&t);
    sine(hz, left, right);
    tone_process(&t, buf, N, channels);
    return level(hz, ch);
}

static void responses(void)
{
    // A quarter of full scale: -12 dB in.
    double mid = gain(TONE_RADIO, 1000, .25, .25, 2, 0);
    printf("radio     60 Hz %6.1f   1 kHz %6.1f   10 kHz %6.1f dB\n", gain(TONE_RADIO, 60, .25, .25, 2, 0) - mid,
           mid + 12, gain(TONE_RADIO, 10000, .25, .25, 2, 0) - mid);
    check(fabs(mid + 12) < 4, "radio level");
    check(gain(TONE_RADIO, 60, .25, .25, 2, 0) < mid - 22, "radio bass");
    check(gain(TONE_RADIO, 10000, .25, .25, 2, 0) < mid - 14, "radio treble");
    check(fabs(gain(TONE_RADIO, 1000, .25, 0, 2, 1) - mid + 6) < .5, "radio is mono");
    check(fabs(gain(TONE_RADIO, 1000, .25, 0, 1, 0) - mid) < .5, "radio, mono track");

    mid = gain(TONE_TAPE, 1000, .25, .25, 2, 0);
    double low = gain(TONE_TAPE, 60, .25, .25, 2, 0) - mid, high = gain(TONE_TAPE, 13000, .25, .25, 2, 0) - mid;
    printf("cassette  60 Hz %6.1f   1 kHz %6.1f   13 kHz %6.1f dB\n", low, mid + 12, high);
    check(fabs(mid + 12) < 2, "cassette level");
    check(low > 1 && low < 4 && high < -5 && high > -16, "cassette curve");
    double leak = gain(TONE_TAPE, 1000, .25, 0, 2, 1) - gain(TONE_TAPE, 1000, .25, 0, 2, 0);
    check(leak > -20 && leak < -14, "cassette channels");

    mid = gain(TONE_GAME, 440, .25, .25, 2, 0);
    printf("8-bit    440 Hz %6.1f dB\n", mid + 12);
    check(fabs(mid + 12) < 1, "8-bit level");
    for (int i = 0; i < N; i++)
        if (buf[2 * i] & ((1 << 24) - 1) || buf[2 * i] != buf[2 * (i & ~3)]) { check(0, "8-bit grid"); break; }

    double centre = gain(TONE_KARAOKE, 1000, .25, .25, 2, 0), side = gain(TONE_KARAOKE, 1000, .25, -.25, 2, 0);
    double bass = gain(TONE_KARAOKE, 50, .25, .25, 2, 0), one = gain(TONE_KARAOKE, 1000, .25, 0, 2, 1);
    printf("karaoke  centre %6.1f   one side %6.1f   opposite %6.1f   50 Hz %6.1f dB\n", centre + 12, one + 12, side + 12, bass + 12);
    check(centre + 12 < -25, "karaoke centre");
    check(side + 12 > 0 && one + 12 > -6, "karaoke sides");
    check(bass + 12 > -4, "karaoke bass");
    sine(1000, .25, .25);
    memcpy(ref, buf, sizeof(buf));
    static tone_t t;
    tone_init(&t);
    tone_set(&t, TONE_KARAOKE);
    tone_reset(&t);
    tone_process(&t, buf, N, 1);
    check(!memcmp(buf, ref, sizeof(buf)), "karaoke leaves a mono track alone");
}

static void fades(void)
{
    static tone_t t;
    tone_init(&t);
    check(!tone_active(&t), "off at start");
    static const uint8_t order[] = { TONE_RADIO, TONE_TAPE, TONE_KARAOKE, TONE_RADIO, TONE_OFF };
    double worst = 0;
    int32_t last = 0;
    long frame = 0;
    for (unsigned m = 0; m < sizeof(order); m++)
    {
        tone_set(&t, order[m]);
        for (int block = 0; block < 40; block++)
        {
            int32_t x[2 * 100];
            for (int i = 0; i < 100; i++, frame++)
            {
                x[2 * i] = (int32_t)(sin(2 * M_PI * 440 * frame / FS) * ONE / 2);
                x[2 * i + 1] = (int32_t)(sin(2 * M_PI * 660 * frame / FS) * ONE / 2);
            }
            int32_t plain[200];
            memcpy(plain, x, sizeof(x));
            tone_process(&t, x, 100, 2);
            for (int i = 0; i < 100; i++)
            {
                worst = fmax(worst, fabs((double)x[2 * i] - last) / ONE);
                last = x[2 * i];
            }
            if (order[m] == TONE_OFF && block > 20) check(!memcmp(plain, x, sizeof(x)), "plain signal after off");
        }
        check(tone_active(&t) == (order[m] != TONE_OFF), "active");
    }
    printf("largest step across four changes: %.3f of full scale\n", worst);
    check(worst < .07, "no step while changing");
}

static void ranges(void)
{
    static const int32_t edge[] = { INT32_MIN, INT32_MAX, -(1 << 29), (1 << 29) - 1, 0, -1 };
    uint32_t seed = 7;
    for (unsigned mode = 0; mode < TONE_COUNT + 1; mode++)
        for (int channels = 1; channels <= 2; channels++)
            for (int kind = 0; kind < 3; kind++)
            {
                for (int i = 0; i < 2 * N; i++)
                {
                    seed = seed * 1664525u + 1013904223u;
                    buf[i] = kind == 0 ? (int32_t)seed : edge[(seed >> 16) % (kind == 1 ? 2 : 6)];
                }
                memcpy(ref, buf, sizeof(buf));
                static tone_t a, b;
                tone_init(&a);
                tone_set(&a, mode);
                tone_reset(&a);
                b = a;
                tone_process(&a, buf, N, channels);
                for (int at = 0; at < N;)
                {
                    int n = 1 + (seed = seed * 1664525u + 1013904223u) % 200;
                    if (n > N - at) n = N - at;
                    tone_process(&b, ref + 2 * at, n, channels);
                    at += n;
                }
                check(!memcmp(buf, ref, sizeof(buf)), "independent of the block size");
                // Fades with the same wild data: only the sanitizers look.
                tone_set(&a, (mode + 1) % TONE_COUNT);
                tone_process(&a, ref, N, channels);
            }
}

int main(void)
{
    responses();
    fades();
    ranges();
    puts(fails ? "Sound modes FAIL" : "Sound modes PASS: response, centre removal, fades, full range, block splits");
    return fails != 0;
}
