// The ARM9 routines of the AAC decoder against the same steps in C, bit for bit.
#include <stdint.h>
#include <string.h>
#include "../formats.twl/aac/bands.h"
#include "../formats.twl/aac/qmf.h"

void ref_qmf_analyse(const qmf_t *q, const int32_t *t, cpx_t *w);
void ref_qmf_transform(const qmf_t *q, const cpx_t *bands, cpx_t *row);
void ref_qmf_window(const qmf_t *q, const cpx_t *row, unsigned count, int32_t *out, unsigned stride);
void ref_bands_predict(cpx_t *y, const cpx_t *x, const uint32_t (*f)[2], unsigned count);
void ref_bands_energy(uint64_t *sum, const cpx_t *x, unsigned count);
void ref_bands_level(cpx_t *y, const cpx_t *x, const int32_t *gain, const int32_t *hiss, const int16_t (*noise)[2], unsigned count);

static long os(long call, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = call;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}

static void fail(const char *text)
{
    long n = 0;
    while (text[n]) n++;
    os(4, 2, (long)text, n);
    os(248, 1, 0, 0);
}

static uint32_t seed = 1;
static int32_t noise(unsigned down)
{
    seed = seed * 1664525 + 1013904223;
    return (int32_t)(seed ^ seed >> 15) >> down;
}

static qmf_t q;
enum { SLOTS = 32 };
static union { int32_t w[QMF_PAST + 32]; cpx_t c[(QMF_ROWS + SLOTS) * QMF_WIDTH]; } in;
static union { cpx_t c[QMF_WIDTH]; int32_t w[2 * 64 * SLOTS + 1]; } out[2];

static void same(const char *text) { if (memcmp(&out[0], &out[1], sizeof(out[0]))) fail(text); }

static void check(void)
{
    qmf_open(&q);
    for (int round = 0; round < 400; round++)
    {
        unsigned down = round % 32;
        for (unsigned i = 0; i < sizeof(in) / 4; i++) in.w[i] = noise(down);
        qmf_analyse(&q, in.w, out[0].c);
        ref_qmf_analyse(&q, in.w, out[1].c);
        same("analysis differs\n");
        qmf_transform(&q, in.c, out[0].c);
        ref_qmf_transform(&q, in.c, out[1].c);
        same("synthesis differs\n");
        unsigned count = 1 + round % SLOTS, stride = 1 + (round >> 5 & 1);
        qmf_window(&q, in.c, count, out[0].w, stride);
        ref_qmf_window(&q, in.c, count, out[1].w, stride);
        same("window differs\n");
        const cpx_t *x = in.c + 2 * BANDS_LOW;
        static uint32_t f[64][2];
        static int32_t gain[64], hiss[64];
        for (unsigned i = 0; i < 64; i++)
        {
            f[i][0] = noise(0); f[i][1] = noise(0); hiss[i] = noise(round % 7);
            gain[i] = (noise(1) & 0x7fffff00) | (noise(27) & 15);
        }
        count = round % 49;
        bands_predict(out[0].c, x, f, count);
        ref_bands_predict(out[1].c, x, f, count);
        same("prediction differs\n");
        bands_level(out[0].c, x, gain, hiss, (const int16_t (*)[2])f, count);
        ref_bands_level(out[1].c, x, gain, hiss, (const int16_t (*)[2])f, count);
        same("levels differ\n");
        bands_energy((uint64_t *)out[0].w, x, count);
        ref_bands_energy((uint64_t *)out[1].w, x, count);
        same("energy differs\n");
    }
}

__attribute__((used, noreturn)) void begin(void)
{
    check();
    for (;;) os(248, 0, 0, 0);
}

void __attribute__((naked, noreturn)) _start(void) { __asm__ volatile("bic sp, sp, #7\nbl begin\n"); }
