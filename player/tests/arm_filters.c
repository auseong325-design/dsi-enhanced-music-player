// Run the filter objects from the actual ARM9 link on deterministic full-range
// data. Record output, state and clipping. Keep the trace case small.
#include "resampler.h"
#include "eq.h"
#include "tone.h"
#include "analyzer.h"
#include <stdlib.h>
#include <unistd.h>

#ifdef __arm__
// The designed filter banks are allocated.
__asm__(".bss\n.balign 8\n.global __heap_start,__heap_end\n__heap_start: .space 1048576\n__heap_end:\n.text");
__attribute__((naked,noreturn)) void _start(void)
{
    __asm__ volatile("bl main\nmov r7,#248\nsvc 0\n");
}
static ssize_t emit(const void *data, size_t n)
{
    register long fd __asm__("r0")=1;
    register long p __asm__("r1")=(long)data;
    register long len __asm__("r2")=n;
    register long call __asm__("r7")=4;
    __asm__ volatile("svc 0" : "+r"(fd) : "r"(p),"r"(len),"r"(call) : "memory");
    return fd;
}
#else
static ssize_t emit(const void *data, size_t n) { return write(1,data,n); }
#endif

__attribute__((noinline,used)) void cost_begin(void) { __asm__ volatile("" ::: "memory"); }
__attribute__((noinline,used)) void cost_end(void) { __asm__ volatile("" ::: "memory"); }

enum { N=256 };
static resampler_t rs;
static eq_t eq;
static int32_t in[SRC_BLOCK*2], raw[N*2];
static int16_t out[N*2];

static int run(int rate,int bits,int channels,int test)
{
    static const int8_t curve[10]={11,10,6,2,-1,-3,-3,4,7,10};
    uint32_t seed=4096001;
    for (int i=0;i<SRC_BLOCK*channels;i++)
    {
        seed=seed*1664525u+1013904223u;
        in[i]=(int32_t)(seed & (~0u << (32-bits)));
    }
    if (!resampler_init(&rs,rate,channels,bits,(test&4)?32768:29204)) return 1;
    rs.no_dither=(test&8)!=0;
    resampler_push(&rs,in,SRC_BLOCK);
    eq_init(&eq);
    eq_set(&eq,curve);
    eq_reset(&eq);
    int n;
    switch (test&3)
    {
        case 0:
            cost_begin();
            n=resampler_pull(&rs,out,N);
            cost_end();
            break;
        case 1:
            cost_begin();
            n=resampler_pull_q29(&rs,raw,N);
            cost_end();
            if (emit(raw,sizeof(raw))!=sizeof(raw)) return 2;
            resampler_quantize(&rs,raw,out,N);
            break;
        case 2:
            n=resampler_pull_q29(&rs,raw,N);
            cost_begin();
            eq_process(&eq,raw,N,channels);
            cost_end();
            if (emit(raw,sizeof(raw))!=sizeof(raw)) return 2;
            resampler_quantize(&rs,raw,out,N);
            break;
        default:
            n=resampler_pull_q29(&rs,raw,N);
            cost_begin();
            resampler_quantize(&rs,raw,out,N);
            cost_end();
            break;
    }
    uint32_t state[]={rs.phase,rs.pos,rs.rng,rs.clipped};
    if (n!=N || emit(out,sizeof(out))!=sizeof(out) || emit(state,sizeof(state))!=sizeof(state)) return 3;
    return 0;
}

#ifndef PROFILE
static int rails(int channels, bool plain)
{
    const int32_t gain[]={0,29204,32767,32768,32769,65536,130451};
    const int32_t edge[]={INT32_MIN, INT32_MAX, -(1<<29), (1<<29)-1, 0, -1};
    for (unsigned j=0;j<sizeof(gain)/sizeof(gain[0]);j++)
    {
        if (!resampler_init(&rs,44100,channels,24,gain[j])) return 1;
        rs.no_dither=plain;
        for (int i=0;i<N*2;i++) raw[i]=edge[i%6];
        for (int start=0;start<N;)
        {
            int n=(start%29)+1;
            if (n>N-start) n=N-start;
            resampler_quantize(&rs,raw+2*start,out+2*start,n);
            start+=n;
        }
        resampler_quantize(&rs,raw,out,0);
        uint32_t state[]={rs.rng,rs.clipped};
        if (emit(out,sizeof(out))!=sizeof(out) || emit(state,sizeof(state))!=sizeof(state)) return 2;
        if (gain[j]==32768 && (out[0]!=INT16_MIN || out[1]!=(channels==2 ? INT16_MAX : INT16_MIN))) return 3;
        static int16_t wide[N*2];
        for (int mode=0;mode<2;mode++)
        {
            resampler_reset(&rs);
            rs.rng=7;
            rs.clipped=0;
            rs.headroom=rs.gain_target=0;
            resampler_set_gain(&rs,gain[j]);
            if (j&1)
            {
                rs.gain_remaining=0;
                rs.headroom=gain[j];
            }
            resampler_push(&rs,in,SRC_BLOCK);
            if (mode)
            {
                if (resampler_pull_q29(&rs,raw,N)!=N) return 4;
                resampler_quantize(&rs,raw,out,N);
            }
            else if (resampler_pull(&rs,out,N)!=N) return 5;
            for (int i=0;i<2*N;i++)
            {
                if (!mode) wide[i]=out[i];
                else if (wide[i]!=out[i]) return 7;
            }
            if (emit(out,sizeof(out))!=sizeof(out)) return 6;
        }
    }
    return 0;
}
#endif

// Run the same stereo windows through portable C and the linked ARM9 FFT.
// The first case doubles as the instruction-count fixture.
static int spectrum(int windows)
{
    static int16_t signal[ANALYSIS_FRAMES * 2];
    static spectrum_t result;
    uint32_t seed = 0x19871208u;
    for (int n = 0; n < windows; n++)
    {
        for (unsigned j = 0; j < ANALYSIS_FRAMES * 2; j++)
        {
            seed = seed * 1664525u + 1013904223u;
            int16_t v = (int16_t)(seed >> 16);
            switch (n & 7)
            {
            case 1: v = n == 1 ? 0 : (j / 2 == (unsigned)n ? INT16_MIN : 0); break;
            case 2: v = v < 0 ? INT16_MIN : INT16_MAX; break;
            case 3: v = j & 1 ? 0 : v; break;
            case 4: if (j & 1) v = -signal[j - 1]; break;
            case 5: v >>= n % 15; break;
            case 6: v = (j % (3 + n % 17)) ? INT16_MAX : INT16_MIN; break;
            case 7: if (j & 1) v = signal[j - 1]; break;
            }
            signal[j] = v;
        }
        cost_begin();
        analyze_pcm(&result, signal);
        cost_end();
        if (emit(&result, sizeof(result)) != sizeof(result)) return 1;
    }
    return 0;
}

// One settled block of a sound mode, then the fade back to the plain signal.
static int sound(unsigned mode, int channels)
{
    static tone_t tone;
    uint32_t seed = 20081101u + mode;
    tone_init(&tone);
    tone_set(&tone, mode);
    tone_reset(&tone);
    for (int part = 0; part < 4; part++)
    {
        for (int i = 0; i < N * 2; i++)
        {
            seed = seed * 1664525u + 1013904223u;
            raw[i] = (int32_t)seed >> (part == 1 ? 0 : 3);
        }
        if (part == 2) tone_set(&tone, TONE_OFF);
        if (!part) cost_begin();
        tone_process(&tone, raw, N, channels);
        if (!part) cost_end();
        if (emit(raw, sizeof(raw)) != sizeof(raw)) return 1;
    }
    return 0;
}

int main(void)
{
#ifdef PROFILE
    if (run(44100,16,2,0) || run(44100,16,1,0) || run(44100,16,2,1)
        || run(48000,24,2,0) || run(96000,24,2,0) || run(96000,24,2,1)
        || run(44100,24,1,0) || run(44100,16,2,2) || run(44100,16,2,3) || spectrum(1)
        || sound(TONE_RADIO,2) || sound(TONE_TAPE,2) || sound(TONE_GAME,2) || sound(TONE_KARAOKE,2))
        return 1;
#else
    if (spectrum(1024)) return 3;
    for (int i=0;i<src_table_count;i++)
        for (int channels=1;channels<=2;channels++)
            for (int bits=16;bits<=32;bits+=8)
                for (int mode=0;mode<16;mode++)
                    if (run(src_tables[i].rate,bits,channels,mode)) return 1;
    for (int channels=1;channels<=2;channels++)
    {
        if (rails(channels,false) || rails(channels,true)) return 2;
        for (unsigned mode=TONE_RADIO;mode<TONE_COUNT;mode++)
            if (sound(mode,channels)) return 4;
    }
#endif
    return 0;
}
