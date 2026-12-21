// Host test: resampler accuracy.
//
// Feeds pure tones, fits the expected output sinusoid (exact frequency from
// the L/M ratio) by least squares, and reports the residual relative to the
// tone (SNR, which includes images, aliases, and quantization/dither noise).
// Also checks passband flatness and alias rejection for out-of-band tones.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "resampler.h"

#define OUT_FRAMES 60000
#define SKIP 2000

typedef struct {
    double amp_db;      // Fitted tone amplitude, dBFS
    double resid_db;    // Residual RMS relative to full-scale sine RMS (dBFS)
    double snr_db;
} result_t;

static int16_t out[OUT_FRAMES * 2];

// bits <= 16: the input is rounded to 16 bits and the packed 16-bit path
// (SMLAWB/SMLAWT on the ARM9) is used; otherwise the 64-bit path.
static result_t run_bits(int rate, int channels, double freq, double level_db,
                         bool dither, bool fit_tone, int bits, int16_t *keep)
{
    resampler_t *rs = malloc(sizeof(*rs));
    if (!resampler_init(rs, rate, channels, bits, 32768))
    {
        printf("unsupported rate %d\n", rate);
        exit(1);
    }
    rs->no_dither = !dither;

    double amp = pow(10.0, level_db / 20.0) * 2147483647.0;
    int produced = 0;
    long t = 0;
    int32_t in[256 * 2];
    while (produced < OUT_FRAMES)
    {
        int space = resampler_input_space(rs);
        int n = space < 256 ? space : 256;
        for (int i = 0; i < n; i++, t++)
        {
            int32_t v = (int32_t)lrint(amp * sin(2 * M_PI * freq * t / rate));
            if (bits <= 16)
                v = (int32_t)lrint(amp * sin(2 * M_PI * freq * t / rate) / 65536.0) * 65536;
            in[i * channels] = v;
            if (channels == 2)
                in[i * 2 + 1] = v;
        }
        resampler_push(rs, in, n);
        produced += resampler_pull(rs, out + produced * 2, OUT_FRAMES - produced);
    }

    // Output sample k corresponds to input time k * M / L (minus the fixed
    // filter delay, absorbed by the fitted phase).
    double w = 2 * M_PI * freq / rate * (double)rs->M / rs->L;
    double ss = 0, sc = 0, cc = 0, ys = 0, yc = 0;
    for (int k = SKIP; k < OUT_FRAMES; k++)
    {
        double s = sin(w * k), c = cos(w * k);
        double y = out[k * 2];
        ss += s * s; cc += c * c; sc += s * c;
        ys += y * s; yc += y * c;
    }
    double det = ss * cc - sc * sc;
    double a = (ys * cc - yc * sc) / det;
    double b = (yc * ss - ys * sc) / det;
    if (!fit_tone)
        a = b = 0;
    double res = 0;
    int mismatch = 0;
    for (int k = SKIP; k < OUT_FRAMES; k++)
    {
        double e = out[k * 2] - (a * sin(w * k) + b * cos(w * k));
        res += e * e;
        // Identical inputs give identical channels unless each channel gets
        // its own (independent) dither.
        if ((channels == 1 || !dither) && out[k * 2] != out[k * 2 + 1])
            mismatch++;
    }
    res = sqrt(res / (OUT_FRAMES - SKIP));
    double fs_rms = 32767.0 / sqrt(2.0);
    double tone_rms = sqrt((a * a + b * b) / 2);

    result_t r;
    r.amp_db = 20 * log10(sqrt(a * a + b * b) / 32767.0 + 1e-30);
    r.resid_db = 20 * log10(res / fs_rms + 1e-30);
    r.snr_db = 20 * log10(tone_rms / (res + 1e-30) + 1e-30);
    if (mismatch)
    {
        printf("FAIL: L/R mismatch in %d frames\n", mismatch);
        exit(1);
    }
    if (keep)
        memcpy(keep, out, sizeof(out));
    free(rs);
    return r;
}

static result_t run(int rate, int channels, double freq, double level_db,
                    bool dither, bool fit_tone)
{
    return run_bits(rate, channels, freq, level_db, dither, fit_tone, 24, NULL);
}

static int16_t out_a[OUT_FRAMES * 2], out_b[OUT_FRAMES * 2];

static int failures = 0;

static void check(const char *what, bool ok)
{
    printf("  %-58s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok)
        failures++;
}

// Compare every partial-block boundary to a separate closed-form clock.
// Vary both push size and how much of the FIR output has been consumed.
static bool boundary_test(void)
{
    static resampler_t r;
    static int16_t samples[8192*2];
    unsigned tested=0;
    uint32_t random=123;
    for (int k=0; k<src_table_count; k++)
    for (int bits=16; bits<=24; bits+=8)
    {
        const src_table_t *t=src_tables+k;
        if (!resampler_init(&r,t->rate,2,bits,29205)) return false;
        uint64_t in=0, out_n=0;
        for (int step=0; step<512; step++)
        {
            random=random*1664525u+1013904223u;
            int take=1+random%913;
            if (take>resampler_input_space(&r)) return false;
            resampler_push_silence(&r,take);
            in+=take;
            out_n+=resampler_pull(&r,samples,(random>>8)%3072);
            uint16_t carry;
            int pending=resampler_boundary(&r,&carry);
            uint64_t boundary=(in*t->L+t->M-1)/t->M;
            if (out_n+pending!=boundary || carry!=boundary*t->M-in*t->L ||
                carry>=t->M || resampler_pending(&r)!=pending) return false;
            out_n+=resampler_pull(&r,samples,8192);
            if (out_n+resampler_boundary(&r,&carry)!=boundary ||
                carry!=boundary*t->M-in*t->L) return false;
            tested++;
        }
    }
    printf("FIR centre clock: %u split boundaries at %d rates, 16/24 bits\n",tested,src_table_count);
    return true;
}

int main(void)
{
    check("FIR pending frames and fractional phase",boundary_test());
    const int rates[] = { 44100, 48000, 88200, 96000, 32000, 22050 };
    for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        int rate = rates[i];
        const src_table_t *t = resampler_find(rate);
        printf("%d Hz (L/M %d/%d, %d taps, pass %d Hz)\n", rate, t->L, t->M,
               t->taps, (int)t->fpass);

        double ref = run(rate, 2, 997, -6, false, true).amp_db;
        double freqs[] = { 50, 997, 5000, 10000, 15000, 19000, 20000 };
        for (unsigned f = 0; f < sizeof(freqs) / sizeof(freqs[0]); f++)
        {
            if (freqs[f] > t->fpass)
                continue;
            result_t nd = run(rate, 2, freqs[f], -6, false, true);
            result_t d = run(rate, 2, freqs[f], -6, true, true);
            printf("  %6.0f Hz -6 dBFS: gain %+.4f dB, SNR %.1f dB (no dither) / %.1f dB (TPDF)\n",
                   freqs[f], nd.amp_db - ref, nd.snr_db, d.snr_db);
            char label[96];
            snprintf(label, sizeof(label), "%.0f Hz flat within 0.05 dB", freqs[f]);
            check(label, fabs(nd.amp_db - ref) < 0.05);
            // For upsampling, the first image of f sits at rate - f. If that
            // is still inside the transition band it is only partly removed,
            // but by design it then lands above 20 kHz at the output (folded
            // around 23.8 kHz), so it is inaudible and not held to the SNR bar.
            bool image_in_stopband = rate > 48000 || rate - freqs[f] >= t->fstop;
            if (image_in_stopband)
            {
                snprintf(label, sizeof(label), "%.0f Hz SNR >= 85 dB without dither", freqs[f]);
                check(label, nd.snr_db >= 85.0);
            }
            else
            {
                double img = rate - freqs[f];
                double lands = img > 47605.09 / 2 ? 47605.09 - img : img;
                printf("    (image at %.0f Hz only partly filtered; lands at %.0f Hz, ultrasonic)\n",
                       img, lands);
                snprintf(label, sizeof(label), "%.0f Hz image lands above 20 kHz", freqs[f]);
                check(label, lands >= 20000);
            }
        }

        // Packed 16-bit path vs 64-bit path on the same 16-bit input: the
        // per-tap truncation of SMLAW must stay far below one output LSB.
        for (int ch = 1; ch <= 2; ch++)
        {
            result_t a = run_bits(rate, ch, 997, -1, false, true, 16, out_a);
            // Same 16-bit input through the 64-bit path.
            resampler_t *r2 = malloc(sizeof(*r2));
            resampler_init(r2, rate, ch, 24, 32768);
            r2->no_dither = true;
            double amp = pow(10.0, -1 / 20.0) * 2147483647.0;
            int produced = 0;
            long t2 = 0;
            int32_t in2[256 * 2];
            while (produced < OUT_FRAMES)
            {
                int space = resampler_input_space(r2);
                int nn = space < 256 ? space : 256;
                for (int i = 0; i < nn; i++, t2++)
                {
                    int32_t v = (int32_t)lrint(amp * sin(2 * M_PI * 997 * t2 / rate) / 65536.0) * 65536;
                    in2[i * ch] = v;
                    if (ch == 2)
                        in2[i * 2 + 1] = v;
                }
                resampler_push(r2, in2, nn);
                produced += resampler_pull(r2, out_b + produced * 2, OUT_FRAMES - produced);
            }
            free(r2);
            int diff = 0, maxd = 0;
            for (int k = 0; k < OUT_FRAMES * 2; k++)
            {
                int d = abs(out_a[k] - out_b[k]);
                if (d)
                    diff++;
                if (d > maxd)
                    maxd = d;
            }
            printf("  16-bit path (%s): SNR %.1f dB, %d/%d samples differ from 64-bit path (max %d LSB)\n",
                   ch == 2 ? "stereo" : "mono", a.snr_db, diff, OUT_FRAMES * 2, maxd);
            char label[96];
            snprintf(label, sizeof(label), "16-bit path %s within 1 LSB of 64-bit path", ch == 2 ? "stereo" : "mono");
            check(label, maxd <= 1 && diff < OUT_FRAMES / 50);
        }

        // Mono path must give the same result on both channels.
        result_t m = run(rate, 1, 997, -6, true, true);
        printf("  mono 997 Hz: SNR %.1f dB (TPDF)\n", m.snr_db);

        // A tone the filter must reject: above the stopband for upsampling,
        // or content that would alias into the audible band for hi-res.
        double reject = rate > 48000 ? 30000 : t->fstop + 200;
        if (reject < rate / 2.0)
        {
            result_t rj = run(rate, 2, reject, -1, false, false);
            printf("  %.0f Hz -1 dBFS out-of-band: residual output %.1f dBFS\n",
                   reject, rj.resid_db);
            char label[96];
            snprintf(label, sizeof(label), "%.0f Hz rejected to <= -85 dBFS", reject);
            check(label, rj.resid_db <= -85.0);
        }
    }

    // At unity, positive full scale can legitimately exceed 32767 after
    // rounding and TPDF. The normal -1 dB setting must pass this tone cleanly.
    resampler_t *rs = malloc(sizeof(*rs));
    int32_t in[2 * 512];
    int16_t o[2 * 1024];
    for (int pass = 0; pass < 2; pass++)
    {
        resampler_init(rs, 44100, 2, 24, pass ? 29205 : 32768);
        for (int blk = 0; blk < 200; blk++)
        {
            for (int i = 0; i < 512; i++)
            {
                int32_t v = (int32_t)lrint(2147483647.0 * sin(2 * M_PI * 997.0 * (blk * 512 + i) / 44100));
                in[2 * i] = in[2 * i + 1] = v;
            }
            resampler_push(rs, in, 512);
            resampler_pull(rs, o, 1024);
        }
        printf("0 dBFS 997 Hz at %d dB headroom: %u clipped samples\n", -pass, rs->clipped);
        if (pass)
            check("default headroom avoids clipping at 997 Hz", rs->clipped == 0);
    }
    for (int plain = 0; plain < 2; plain++)
    {
        resampler_init(rs, 44100, 2, 24, 32768);
        rs->no_dither = plain;
        for (int i = 0; i < 512; i++)
        {
            in[2 * i] = INT32_MAX;
            in[2 * i + 1] = INT32_MIN;
        }
        resampler_quantize(rs, in, o, 512);
        bool ok = rs->clipped == 1024;
        for (int i = 0; i < 512; i++)
            ok = ok && o[2 * i] == INT16_MAX && o[2 * i + 1] == INT16_MIN;
        check(plain ? "EQ rails saturate without dither" : "EQ rails saturate with TPDF", ok);
    }
    resampler_init(rs, 44100, 2, 24, 32768);
    resampler_set_gain(rs, 130452);
    for (int i = 0; i < 3; i++)
        resampler_quantize(rs, in, o, 512);
    check("positive ReplayGain preserves signed saturation", o[0] == INT16_MAX && o[1] == INT16_MIN);
    free(rs);

    printf(failures ? "\n%d FAILURES\n" : "\nALL PASS\n", failures);
    return failures ? 1 : 0;
}
