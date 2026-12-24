// The pinwheel: it gains nothing from nowhere, comes to rest with a wobble, turns with the wind and catches the finger;
// and the ear hears blowing, but not a voice or the console's own music. A file as an argument (48 kHz, 16 bit mono,
// raw) is judged as well: "blow" or "other" in front of it says what it has to be.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phys_pinwheel.c"

#define DT (1 / 240.f)
static float energy(const wheel_t *s) { return .5f * s->w * s->w + HEAVY * (1 - cosf(s->a - .521f)); }

static float spin_up(float wind)
{
    wheel_t s = {0};
    for (int i = 0; i < 240 * 4; i++) wheel_step(&s, wind, 0, -1, DT);
    return s.w;
}

static float rnd(void) { return rand() * 2.f / RAND_MAX - 1; }
static float hear(const int16_t *x, int n, float *most)     // the part of the time with wind in it
{
    blow_t b = {0};
    int on = 0, all = 0;
    *most = 0;
    for (int i = 0; i + 256 <= n; i += 256, all++) { blow_feed(&b, x + i, 256); on += b.wind > .3f; if (b.wind > *most) *most = b.wind; }
    return (float)on / all;
}

int main(int argc, char **argv)
{
    int swings = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    // Left alone: never more than it had, and at rest in the end after swinging back.
    for (int k = 0; k < 40; k++)
    {
        wheel_t s = {.a = k * .157f, .w = (k - 20) * 4.f};
        float before = energy(&s), back = 0, first = 0;
        int i = 0, still = 0;
        for (; i < 240 * 40 && still < 240; i++)
        {
            wheel_step(&s, 0, 0, -1, DT);
            const float e = energy(&s);
            assert(e < before + .09f + before * .002f);     // the pull is worked out at every fourth step
            if (e < before) before = e;
            if (!first && s.w) first = s.w;
            if (s.w * first < 0 && fabsf(s.w) > back) back = fabsf(s.w);
            still = s.w == 0 ? still + 1 : 0;
        }
        if (k % 13 == 0) printf("from %5.0f rad/s: rest after %.1f s, swung back at %.2f rad/s, stands %.2f\n", (k - 20) * 4.f, i / 240.f - 1, back, s.a);
        assert(i < 240 * 30);
        swings += back > .4f;
        assert(cosf(s.a - .521f) > .9f);                // the heavier side is down
    }
    printf("%d of 40 swung back before they stood\n", swings);
    assert(swings > 25);
    float last = 0;
    for (float u = .25f; u < 5.1f; u *= 2) { const float w = spin_up(u), r = spin_up(-u); printf("wind %.2f m/s: %5.1f turns/s, from behind %5.1f\n", u, w / 6.283f, r / 6.283f); assert(w >= last && w < 130 && r <= 0 && -r <= w); last = w; }
    assert(last > 40);
    // A finger in the running wheel: some slaps, then it is held; led round and let go it runs on.
    wheel_t s = {.w = 60};
    int slaps = 0;
    wheel_touch(&s, 1);
    for (int i = 0; i < 240; i++) slaps += wheel_step(&s, 0, 0, -1, DT).slap > 0;
    assert(slaps >= 2 && slaps < 8 && s.caught && fabsf(s.w) < .5f);
    for (int i = 0; i < 48; i++) { wheel_drag(&s, fmodf(1 + i * .09f, 6.2831853f)); wheel_step(&s, 0, 0, -1, DT); }
    for (int i = 0; i < 6; i++) wheel_step(&s, 0, 0, -1, DT);
    wheel_lift(&s);
    printf("%d slaps, flicked away at %.1f rad/s (the finger went at 21.6)\n", slaps, s.w);
    assert(s.w > 14 && s.w < 32);
    // Ten minutes of nonsense.
    srand(7);
    float u = 0;
    for (int i = 0; i < 240 * 600; i++)
    {
        if (!(rand() % 500)) u = rnd() * 9;
        if (!(rand() % 300)) { if (s.held) wheel_lift(&s); else wheel_touch(&s, rnd() * 3.1f); }
        if (s.held && rand() % 2) wheel_drag(&s, rnd() * 3.14f);
        const wheel_hit_t h = wheel_step(&s, u, rnd() * 3, rnd() * 3, DT);
        assert(isfinite(s.a) && isfinite(s.w) && s.a >= 0 && s.a < 6.2832f && fabsf(s.w) <= 130 && h.stick >= 0 && h.stick < 3);
    }

    // The ear.
    enum { N = 47605 * 5 };
    static int16_t x[N];
    float most, part;
    float slow = 0, slower = 0;
    for (int i = 0; i < N; i++) { slow += (rnd() * 32000 - slow) * .02f; slower += (slow - slower) * .05f; const float v = slower * 9 + slow * .3f + rnd() * 60; x[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
    part = hear(x, N, &most); printf("breath from numbers: %.2f of the time, %.1f m/s\n", part, most); assert(part > .9f);
    {
        // The same through a microphone that hears little below 200 Hz, from soft to far beyond its numbers.
        static float dull[N];
        float l1 = 0, l2 = 0;
        for (int i = 0; i < N; i++) { const float v = slow = slow + (rnd() * 32000 - slow) * .05f; l1 += (v - l1) * .026f; l2 += (v - l1 - l2) * .026f; dull[i] = v - l1 - l2; }
        float power = 0;
        for (int i = 0; i < N; i++) power += dull[i] * dull[i] / N;
        for (int i = 0; i < N; i++) dull[i] /= sqrtf(power);
        for (float gain = 3000; gain < 200000; gain *= 4)
        {
            for (int i = 0; i < N; i++) { const float v = dull[i] * gain; x[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
            part = hear(x, N, &most); printf("dull microphone, %6.0f: %.2f of the time, %.1f m/s\n", gain, part, most); assert(part > .9f);
        }
        for (int i = 0; i < N; i++) x[i] = rnd() * 60;
        part = hear(x, N, &most); printf("nothing: %.2f\n", part); assert(part == 0);
        // Steps of how soon: from silence to the first wind, and from the last breath to none.
        blow_t b = {0};
        int first = -1, last = 0;
        for (int i = 0; i + 256 <= N; i += 256)
        {
            for (int k = 0; k < 256; k++) { const float v = i > N / 4 && i < N / 2 ? dull[i + k] * 6000 : rnd() * 60; x[k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
            blow_feed(&b, x, 256);
            if (first < 0 && b.wind > .3f) first = i;
            if (b.wind > .3f) last = i;
        }
        printf("it starts after %d ms and ends %d ms after the breath\n", (first - N / 4) * 1000 / 47605, (last - N / 2) * 1000 / 47605);
        assert(first > N / 4 && first < N / 4 + 6200 && last < N / 2 + 20000);
    }
    for (float f0 = 85; f0 < 260; f0 *= 1.35f)              // a voice: pulses through three throats
    {
        static const float form[3][2] = {{620, 90}, {1200, 110}, {2500, 160}};
        float y[3][2] = {{0}}, ph = 0, peak = 0;
        static float v[N];
        for (int i = 0; i < N; i++)
        {
            ph += f0 * (1 + .1f * sinf(i * .0002f)) / 47605;
            float p = 0, out = 0;
            if (ph >= 1) { ph -= 1; p = 1; }
            for (int k = 0; k < 3; k++)
            {
                const float r = expf(-3.14159f * form[k][1] / 47605), c = 2 * r * cosf(6.28319f * form[k][0] / 47605), z = p + c * y[k][0] - r * r * y[k][1];
                y[k][1] = y[k][0]; y[k][0] = z; out += z;
            }
            v[i] = out;
            if (fabsf(out) > peak) peak = fabsf(out);
        }
        for (int i = 0; i < N; i++) x[i] = v[i] / peak * 30000 * (.5f + .5f * sinf(i * .0004f));
        part = hear(x, N, &most); printf("voice at %.0f Hz: %.2f\n", f0, part); assert(part < .02f);
    }
    for (int i = 1; i + 1 < argc; i += 2)
    {
        FILE *f = fopen(argv[i + 1], "rb");
        assert(f);
        static int16_t y[47605 * 60];
        const int n = fread(y, 2, 47605 * 60, f);
        fclose(f);
        part = hear(y, n, &most);
        printf("%s %s: %.2f of the time, up to %.1f m/s\n", argv[i], argv[i + 1], part, most);
        assert(strcmp(argv[i], "blow") ? part < .02f : part > .25f);          // a recording has its pauses
    }
    puts("pinwheel ok");
    return 0;
}
