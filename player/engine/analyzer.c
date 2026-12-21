// A single complex FFT of L + jR. Adding mirror-bin energies cancels the
// cross term. In particular an anti-phase pair has the same energy as mono.
#include "analyzer.h"
#include <string.h>
#define N ANALYSIS_FRAMES

static const int16_t sine[257] = {
#include "quarter_sine.inc"
};

static int wave(unsigned n)
{
    unsigned i = n & 255;
    int y = sine[(n & 256) ? 256 - i : i];
    return n & 512 ? -y : y;
}

#if defined(__arm__) && defined(__ARM_FEATURE_DSP) && defined(__ARMEL__)
#define PACKED_FFT 1
#endif

typedef union { struct { int16_t x, y; }; uint32_t pair; } point_t;
static point_t bins[N];

#ifdef PACKED_FFT
_Static_assert(N == 1024 && sizeof(point_t) == 4, "ARM9 FFT layout");
extern void fft_stages_arm9(point_t *values, const int16_t quarter[257]);
#endif

static void transform(const int16_t *in)
{
    unsigned rev=0;
#ifdef PACKED_FFT
    // The two halves have opposite cosines and land in adjacent reversed
    // bins. Fuse the window with stage one. Keep the Q15 multiply by 32767:
    // replacing it with 1 changes rounding at the negative rail.
    for (unsigned i = 0; i < N / 2; i++)
    {
        int cosine = wave(i + 256);
        int lo = (32767 - cosine) >> 1, hi = (32767 + cosine) >> 1;
        int ax = (in[2*i] * lo) >> 16, ay = (in[2*i+1] * lo) >> 16;
        int bx = (in[2*i+N] * hi) >> 16, by = (in[2*i+N+1] * hi) >> 16;
        int dx = (bx * 32767 + 16384) >> 15;
        int dy = (by * 32767 + 16384) >> 15;
        bins[rev] = (point_t){ .x = (ax+dx+1)>>1, .y = (ay+dy+1)>>1 };
        bins[rev+1] = (point_t){ .x = (ax-dx+1)>>1, .y = (ay-dy+1)>>1 };
        rev ^= (N - 1) ^ ((N / 2 - 1) >> __builtin_ctz(i + 1));
    }
    fft_stages_arm9(bins, sine);
#else
    for (unsigned i=0;i<N;i++)
    {
        int hann = (32767-wave(i+256))/2;
        bins[rev].x = (in[i*2]*hann) >> 16;
        bins[rev].y = (in[i*2+1]*hann) >> 16;
        unsigned bit=N/2;
        while (rev & bit) { rev ^= bit; bit >>= 1; }
        rev |= bit;
    }
    for (int half=1;half<N;half*=2)
    {
        int stride=N/(half*2);
        for (int k=0;k<half;k++)
        {
            int c=wave(k*stride+256), s=wave(k*stride);
            for (int i=k;i<N;i+=half*2)
            {
                point_t a=bins[i], b=bins[i+half];
                // The half-scale window and per-stage scaling bound the
                // complex norm. Both Q15 products fit in signed 32 bits.
                int dx=(b.x*c+b.y*s+16384)>>15;
                int dy=(b.y*c-b.x*s+16384)>>15;
                int ax=a.x+1, ay=a.y+1;
                bins[i]=(point_t){.x=(ax+dx)>>1,.y=(ay+dy)>>1};
                bins[i+half]=(point_t){.x=(ax-dx)>>1,.y=(ay-dy)>>1};
            }
        }
    }
#endif
}

static uint32_t square(point_t z)
{
#ifdef PACKED_FFT
    int acc;
    __asm__("smulbb %0,%1,%1\n\t"
            "smlatt %0,%1,%1,%0" : "=&r"(acc) : "r"(z.pair));
    return (uint32_t)acc;
#else
    return (uint32_t)(z.x*z.x)+(uint32_t)(z.y*z.y);
#endif
}

static uint8_t level(uint32_t power, int full)
{
    if (!power) return 0;
    int log=31-__builtin_clz(power);
    int step=(int)((power << (31-log))>>29)-4;
    int db=60+(log-full)*3+(step*3+1)/4;
    return db<0?0:db>60?60:db;
}

void analyze_pcm(spectrum_t *out, const int16_t pcm[2*ANALYSIS_FRAMES])
{
    static const uint16_t edge[ANALYSIS_BANDS+1] = {
        1,2,3,4,5,6,8,10,13,16,20,25,32,40,50,63,80,101,127,160,202,255,322,406,513
    };
    transform(pcm);
    uint32_t best=0;
    out->strongest_bin=0;
    for (int band=0;band<ANALYSIS_BANDS;band++)
    {
        uint32_t top=0;
        for (int i=edge[band];i<edge[band+1];i++)
        {
            uint32_t p=square(bins[i])+square(bins[N-i]);
            if (p>top) top=p;
            if (p>best) { best=p; out->strongest_bin=i; }
        }
        out->bars[band]=level(top,26);
    }
    analyze_wave(out,pcm);
}

void analyze_wave(spectrum_t *out, const int16_t pcm[2*ANALYSIS_FRAMES])
{
    for (int channel=0;channel<2;channel++)
    {
        int peak=0;
        for (int i=0;i<N;i++)
        {
            int v=pcm[i*2+channel];
            if (v<0) v=-v;
            if (v>peak) peak=v;
        }
        out->peak[channel]=level((uint32_t)peak*peak,30);
        for (int i=0;i<ANALYSIS_WAVE;i++)
        {
            int lo=32767, hi=-32768;
            for (int t=0;t<4;t++)
            {
                int v=pcm[(i*4+t)*2+channel];
                if (v<lo) lo=v;
                if (v>hi) hi=v;
            }
            out->low[channel][i]=lo>>8;
            out->high[channel][i]=hi>>8;
        }
    }
}
