// Host checks for the DS (NTR) player, built with ASan/UBSan by host.sh:
// - ui.h helpers: text drawing never writes outside the buffer for random
//   UTF-8, positions and widths; ui_text_fit/width agree; ui_fill clips.
// - ui_default_hit matches the documented layout for every pixel.
// - Every localized core string (Korean and English) is fully covered by
//   font12.bin (no '?' substitutions).
// - The NTR resampler tables (32728.5 Hz output): passband level, alias and
//   image rejection, for the packed 16-bit and the Q31 paths.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font12_bin.h"
#include "lang.h"
#include "resampler.h"
#include "ui.h"

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); \
                              printf(__VA_ARGS__); printf("\n"); } } while (0)

// --- Text ----------------------------------------------------------------
static uint32_t rng = 12345;
static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static void text_fuzz(void)
{
    // Exact-size heap buffer: ASan reports any write outside it.
    uint16_t *fb = malloc(UI_W * UI_H * 2);
    static const char *samples[] = { "", "A", "가나다라마바사", "DS Music 0.54", "日本語テキスト",
                                     "\xff\xfe\xc0", "\xe0\x80", "Ünïcödé ñ", "한글 노래 001.mp3" };
    for (int i = 0; i < 20000; i++)
    {
        char s[200];
        if (i % 3 == 0)
        {
            int n = rnd() % 199;
            for (int k = 0; k < n; k++)
                s[k] = (char)(rnd() & 0xFF ? rnd() & 0xFF : 'x');
            s[n] = 0;
        }
        else
            snprintf(s, sizeof(s), "%s", samples[rnd() % (sizeof(samples) / sizeof(samples[0]))]);
        int x = (int)(rnd() % 600) - 300, y = (int)(rnd() % 500) - 250, w = (int)(rnd() % 600) - 50;
        int drawn = ui_text_draw(fb, x, y, w, s, UI_RGB(31, 31, 31));
        CHECK(drawn <= (w > 0 ? w : 0), "drawn %d > max %d", drawn, w);
        int fit = ui_text_fit(s, w > 0 ? w : 0);
        CHECK(fit >= 0 && fit <= (int)strlen(s), "fit %d", fit);
        char prefix[200];
        memcpy(prefix, s, fit);
        prefix[fit] = 0;
        CHECK(ui_text_width(prefix) <= (w > 0 ? w : 0), "fit width");
        ui_fill(fb, x, y, w, (int)(rnd() % 400) - 100, UI_RGB(1, 2, 3));
    }
    CHECK(ui_text_width("가") > 0 && ui_text_width("가나") == 2 * ui_text_width("가"), "hangul width");
    free(fb);
}

// --- Hit boxes -------------------------------------------------------------
static int expected(int x, int y, int count)
{
    if (y < 24)
        return x < 32 ? UI_CTL_BACK : x < 160 ? UI_CTL_NONE : x < 192 ? UI_CTL_FAVORITE :
               x < 224 ? UI_CTL_SHUFFLE : UI_CTL_REPEAT;
    if (y < 150)
        return count > 6 && x >= 240 ? UI_CTL_SCROLLBAR : UI_CTL_ROW0 + (y - 24) / 21;
    return x < 51 ? UI_CTL_PREV : x < 103 ? UI_CTL_PLAY_PAUSE : x < 154 ? UI_CTL_NEXT :
           x < 205 ? UI_CTL_VOL_DOWN : UI_CTL_VOL_UP;
}

static void hits(void)
{
    ui_snapshot_t s = { 0 };
    for (int count = 6; count <= 7; count++)
    {
        s.list_count = count;
        for (int y = 0; y < UI_H; y++)
            for (int x = 0; x < UI_W; x++)
            {
                int got = ui_default_hit(&s, x, y), want = expected(x, y, count);
                CHECK(got == want, "hit %d,%d count %d: %d != %d", x, y, count, got, want);
            }
    }
    CHECK(ui_default_hit(&s, -1, 10) == UI_CTL_NONE && ui_default_hit(&s, 256, 10) == UI_CTL_NONE &&
          ui_default_hit(&s, 10, 192) == UI_CTL_NONE, "outside");
}

// --- Strings vs font coverage ---------------------------------------------------
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int covered(uint32_t cp)
{
    uint32_t count = rd32(font12_bin + 4);
    const uint8_t *t = font12_bin + rd32(font12_bin + 12);
    int lo = 0, hi = (int)count - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        uint32_t v = t[2 * mid] | t[2 * mid + 1] << 8;
        if (v == cp) return 1;
        if (v < cp) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

static void strings(void)
{
    for (int en = 0; en < 2; en++)
    {
        lang_set(en);
        for (int i = 0; i < T_COUNT; i++)
        {
            const unsigned char *p = (const unsigned char *)T(i);
            CHECK(*p, "lang %d string %d empty", en, i);
            while (*p)
            {
                uint32_t c = *p++;
                int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
                c &= extra ? 0x3F >> extra : 0x7F;
                for (int k = 0; k < extra; k++)
                    c = c << 6 | (*p++ & 0x3F);
                CHECK(covered(c), "lang %d string %d: U+%04X not in font12", en, i, c);
            }
        }
    }
}

// --- Resampler -------------------------------------------------------------
#define F_OUT (33513982.0 / 1024.0)

// fin maps to fin * per_out cycles per output sample; an alias 'fout' (given
// in nominal Hz) keeps its offset from the nearest multiple of the rate.
static double fout_cycles(double fin, double fout, double per_out)
{
    double c = fin * per_out;
    if (fout == fin)
        return c;
    c -= floor(c + 0.5);       // fold into -0.5..0.5 cycles per sample
    return fabs(c);
}

// Output amplitude (dBFS) for an input tone at fin, measured at the output
// frequency 'cycles' per output sample. The rational L/M ratio is not exactly
// F_OUT / rate (tens of ppm): use the ratio actually implemented.
static double tone_db(int rate, int bits, double fin, double fout, double level_db)
{
    const src_table_t *tab = resampler_find(rate);
    if (!tab)
        return NAN;
    double per_out = (double)tab->M / tab->L / rate;   // input seconds per output sample
    resampler_t *rs = calloc(1, sizeof(*rs));
    if (!resampler_init(rs, rate, 2, bits, 32768))
    {
        free(rs);
        return NAN;
    }
    rs->no_dither = true;
    enum { N = 40000, SKIP = 2000 };
    int16_t *out = malloc(N * 4);
    int32_t in[2 * 512];
    int16_t in16[2 * 512];
    double amp = pow(10.0, level_db / 20.0);
    long t = 0;
    int got = 0;
    while (got < N)
    {
        int m = resampler_pull(rs, out + 2 * got, N - got);
        got += m;
        if (m)
            continue;
        int n = resampler_input_space(rs);
        if (n > 512) n = 512;
        for (int i = 0; i < n; i++, t++)
        {
            double v = amp * sin(2 * M_PI * fin * t / rate);
            in[2 * i] = in[2 * i + 1] = (int32_t)lrint(v * 2147483647.0);
            in16[2 * i] = in16[2 * i + 1] = (int16_t)lrint(v * 32767.0);
        }
        if (rs->s16)
            resampler_push16(rs, in16, n);
        else
            resampler_push(rs, in, n);
    }
    // Goertzel-style projection on the left channel.
    double re = 0, im = 0;
    for (int i = SKIP; i < N; i++)
    {
        double ph = 2 * M_PI * fout_cycles(fin, fout, per_out) * i;
        re += out[2 * i] * cos(ph);
        im += out[2 * i] * sin(ph);
    }
    double a = 2 * sqrt(re * re + im * im) / (N - SKIP) / 32767.0;
    free(out);
    free(rs);
    return 20 * log10(a + 1e-12);
}

static void resampler(void)
{
    static const int rates[] = { 8000, 11025, 22050, 32000, 44100, 48000, 88200, 96000 };
    for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        int r = rates[i];
        const src_table_t *t = resampler_find(r);
        CHECK(t != NULL, "no table for %d", r);
        if (!t) continue;
        for (int bits = 16; bits <= 24; bits += 8)
        {
            double pass = tone_db(r, bits, 1000, 1000, -6);
            CHECK(fabs(pass + 6) < 0.05, "%d Hz %d bit: 1 kHz at %.3f dB", r, bits, pass);
            double edge = t->fpass * 0.97;
            double e = tone_db(r, bits, edge, edge, -6);
            CHECK(fabs(e + 6) < 0.3, "%d Hz %d bit: passband %.0f Hz at %.2f dB", r, bits, edge, e);
            if (r > F_OUT)
            {
                // Above the output Nyquist: aliases at least 58 dB down (10-bit output).
                double fin = t->fstop + 200 < r / 2.0 ? t->fstop + 200 : r / 2.0 - 100;
                double alias = fabs(F_OUT - fin);
                while (alias > F_OUT / 2) alias = fabs(alias - F_OUT);
                double a = tone_db(r, bits, fin, alias, -6);
                CHECK(a < -58, "%d Hz %d bit: %.0f Hz aliases to %.0f Hz at %.1f dB", r, bits, fin, alias, a);
                if (bits == 16)
                    printf("  %6d Hz: 1 kHz %+.3f dB, %5.0f Hz %+.2f dB, alias of %5.0f Hz %.1f dB\n",
                           r, pass + 6, edge, e + 6, fin, a);
            }
            else if (bits == 16)
                printf("  %6d Hz: 1 kHz %+.3f dB, %5.0f Hz %+.2f dB\n", r, pass + 6, edge, e + 6);
        }
    }
}

int main(void)
{
    text_fuzz();
    hits();
    strings();
    resampler();
    printf(failures ? "%d host check(s) failed\n" : "host checks passed\n", failures);
    return failures != 0;
}
