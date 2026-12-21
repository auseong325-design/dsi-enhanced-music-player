// Run the same simulated timer and FIFO against the ARMv5TE build.
// Use identical deterministic interrupt jitter and publish a raw sample
// trace containing ramps, mute, a late feed, pause and immediate restart.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t seed;
static unsigned jitter(void)
{
    seed=seed*1664525u+1013904223u;
    return seed>>1;
}
#ifdef ARM_SPU_TEST
static void __attribute__((noreturn)) finish(int rc)
{
    register int code __asm__("r0")=rc;
    register int call __asm__("r7")=1;
    __asm__ volatile("svc 0" : : "r"(code),"r"(call) : "memory");
    __builtin_unreachable();
}
#define exit(n) finish(n)
#define snprintf(buffer,len,...) ((buffer)[0]=0)
// Bare ARM runner has no operating system allocator. The single optional
// FIFO snapshot is the only heap object in these simulated SPU tests.
static uint8_t storage[262144 + 32] __attribute__((aligned(32)));
static int occupied;
static void *reserve(size_t size)
{
    if (occupied || size > sizeof(storage)) finish(5);
    occupied = 1;
    return storage;
}
static void release(void *block)
{
    if (!occupied || block != storage) finish(6);
    occupied = 0;
}
#define malloc reserve
#define free release
#endif
#define printf(...) ((void)0)
#define rand() jitter()
#define srand(n) (seed=(n))
#define main simulation
#include "test_spu.c"
#undef main

static void emit(const void *p,unsigned size)
{
#ifdef ARM_SPU_TEST
    while (size)
    {
        register int fd __asm__("r0")=1;
        register const void *data __asm__("r1")=p;
        register unsigned length __asm__("r2")=size;
        register int call __asm__("r7")=4;
        __asm__ volatile("svc 0" : "+r"(fd) : "r"(data),"r"(length),"r"(call) : "memory");
        if (fd<=0 || (unsigned)fd>size) finish(2);
        size-=fd;
        p=(const uint8_t*)p+fd;
    }
#else
    if (fwrite(p,1,size,stdout)!=size) exit(3);
#endif
}

static int exercise(void)
{
    if (simulation()) return 1;
    reset_world(0,165);
    seed=0x13d3;
    rng=0x86545a99;
    audio_set_gain(GAIN_UNITY);
    start_playback();
    for (unsigned i=0;i<640;i++)
    {
        if (i==24) audio_set_gain(0);
        if (i==45) audio_set_gain(16384);
        if (i>=60 && i<70) audio_set_gain(511*i-3456);
        if (i==86) audio_set_gain(GAIN_UNITY);
        if (i==109) audio_pause();
        if (i==112) audio_play();
        if (i==155) gen_end=gen;
        if (i==455) gen_end=UINT32_MAX;
        if (i==542) { audio_pause(); audio_play(); }
        feed();
        run(256);
    }
    if (out_n!=640*256 || !spu_underruns || !is_exact(out_n-1)) return 4;
    emit(out_l,out_n*sizeof(*out_l));
    emit(out_r,out_n*sizeof(*out_r));
    return 0;
}
#ifdef ARM_SPU_TEST
void _start(void) { finish(exercise()); }
#else
int main(void) { return exercise(); }
#endif
