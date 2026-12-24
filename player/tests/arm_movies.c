// Exercise actual linked ARM9 VP8 and fixed-point Opus objects. A host
// build of the portable path reads the same length-prefixed input on stdin.
#include "movie_vp8.h"
#include "../codecs/opus/movie_opus.h"
#include "arm_harness.h"
#include <stdio.h>
#include <string.h>

// No memory of the player's MP3 decoder to borrow here
void *fast_take(unsigned bytes) { (void)bytes; return 0; }
void fast_give(void *p) { (void)p; }

static uint8_t packet[128*1024+16] __attribute__((aligned(32)));
static uint16_t pixels[256*192] __attribute__((aligned(32)));
static int16_t pcm[960*2] __attribute__((aligned(32)));

#if defined(__arm__)
#include "../codecs/opus/celt/_kiss_fft_guts.h"

// Compare both the doubled-input SMULWB path and its wide-input fallback
// with a signed 64-bit product. Addition and subtraction are modulo 2^32.
static uint32_t q15(int32_t x,int16_t y)
{
    return (uint32_t)(((int64_t)x*y)>>15);
}

static bool product_ok(kiss_fft_cpx a,kiss_twiddle_cpx b)
{
    kiss_fft_cpx v;
    C_MUL(v,a,b);
    return (uint32_t)v.r==q15(a.r,b.r)-q15(a.i,b.i) &&
           (uint32_t)v.i==q15(a.r,b.i)+q15(a.i,b.r);
}

static uint32_t next_value(void)
{
    static uint32_t seed=1;
    seed=seed*1664525u+1013904223u;
    return seed;
}

static int fft_products(void)
{
    static const int32_t edges[]={INT32_MIN,INT32_MIN+1,-1073741825,-1073741824,
        -1073741823,-4095,-1,0,1,4095,1073741822,1073741823,1073741824,INT32_MAX-1,INT32_MAX};
    static const int16_t coeff[]={INT16_MIN,-32767,-17017,-1,0,1,17017,32766,INT16_MAX};
    enum { N=sizeof(edges)/sizeof(*edges), M=sizeof(coeff)/sizeof(*coeff) };
    for (int i=0; i<N; ++i)
        for (int j=0; j<N; ++j)
            for (int k=0; k<M; ++k)
                for (int l=0; l<M; ++l)
                    REQUIRE(product_ok((kiss_fft_cpx){edges[i],edges[j]},
                                       (kiss_twiddle_cpx){coeff[k],coeff[l]}));
    for (int i=0; i<1000000; ++i)
    {
        kiss_fft_cpx a;
        kiss_twiddle_cpx b;
        a.r=next_value(); a.i=next_value();
        b.r=next_value(); b.i=next_value();
        REQUIRE(product_ok(a,b));
    }
    return 0;
}

ssize_t read(int fd,void *data,size_t bytes)
{
    return fd==0 ? os(3,fd,(long)data,bytes) : -1;
}
off_t lseek(int fd,off_t offset,int whence) { return -1; }
int close(int fd) { return -1; }
#endif

static int get_input(void *dst, size_t bytes)
{
    while (bytes)
    {
        ssize_t n=read(0,dst,bytes);
        if (n<=0) return 0;
        dst=(uint8_t *)dst+n;
        bytes-=n;
    }
    return 1;
}

static unsigned word(void)
{
    uint32_t value;
    if (!get_input(&value,sizeof(value))) _exit(220);
    return value;
}

int exercise(unsigned kind)
{
    unsigned a=word(), b=word(), count=word();
    void *vp8=NULL;
    REQUIRE(count && count<=1000);
    if (kind==1)
    {
        REQUIRE(a && b && !(a&1) && !(b&1) && a<=256 && b<=192);
        vp8=movie_vp8_open(a,b);
        REQUIRE(vp8);
    }
    else
    {
        REQUIRE(kind==2 && (a==1 || a==2) && b<=960);
        REQUIRE(movie_opus_open(a));
        REQUIRE(movie_opus_reset());
    }
    for (unsigned i=0; i<count; ++i)
    {
        unsigned bytes=word();
        REQUIRE(bytes && bytes<=sizeof(packet)-16 && get_input(packet,bytes));
        memset(packet+bytes,0,16);
        if (vp8)
        {
            REQUIRE(movie_vp8_decode(vp8,packet,bytes,!i,pixels));
            emit(1,pixels,2*a*b);
        }
        else
        {
            REQUIRE(movie_opus_frame(packet,bytes,pcm,b));
            emit(1,pcm,2*a*b);
        }
    }
    if (vp8) movie_vp8_close(vp8);
    else movie_opus_close();
    return 0;
}

int main(void)
{
#if defined(__arm__)
    REQUIRE(fft_products()==0);
#endif
    for (unsigned kind; (kind=word())!=0; )
    {
#if defined(__arm__)
        memset(measurement_stack,0xA5,sizeof(measurement_stack));
#endif
        int error=run_case(kind);
        if (error) return error;
#if defined(__arm__)
        unsigned i=0;
        while (i<sizeof(measurement_stack) && measurement_stack[i]==0xA5) i++;
        unsigned stack=sizeof(measurement_stack)-i;
        char line[120];
        int n=snprintf(line,sizeof(line),"%s stack=%u arena_peak=%lu\n",
                       kind==1 ? "VP8" : "Opus",stack,(unsigned long)high);
        emit(2,line,n);
        if (stack>6400 || high>2*1024*1024) return 1;
#endif
    }
    return 0;
}
