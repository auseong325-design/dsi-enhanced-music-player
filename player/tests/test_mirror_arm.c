// Freestanding ARM7TDMI instruction path under qemu-arm, host byte reference.
#include "mirror.h"
#ifdef __arm__
#include <stddef.h>
void *memset(void *dst,int c,size_t n)
{
    unsigned char *p=dst;
    while (n--) *p++=(unsigned char)c;
    return dst;
}
static void output(const void *p, unsigned n)
{
    register unsigned fd asm("r0")=1;
    register const void *data asm("r1")=p;
    register unsigned len asm("r2")=n;
    register unsigned sys asm("r7")=4;
    asm volatile("svc 0" : "+r"(fd) : "r"(data),"r"(len),"r"(sys) : "memory","cc");
}
#else
#include <stdio.h>
static void output(const void *p,unsigned n) { fwrite(p,1,n,stdout); }
#endif

_Alignas(4) static int16_t l[USB_RING],r[USB_RING],buf[USB_FRAMES*2];
static mirror_t state={.position=0xffe20000u,.locked=true,.fade=128};

#ifdef __arm__
void _start(void)
#else
int main(void)
#endif
{
    uint32_t seed=27;
    for (unsigned n=0;n<USB_RING;n++)
    {
        seed=seed*1664525+1013904223;
        l[n]=(int16_t)(seed>>16); r[n]=(int16_t)seed;
    }
#ifdef MEASURE
    const unsigned count=48;
#else
    const unsigned count=2048;
#endif
    for (unsigned k=0;k<count;k++)
    {
#ifdef MEASURE
        state.position=0xffe20000u+(k&15)*4096;
        if (k==16) state.locked=false;
        if (k==32)
            for (unsigned i=0;i<USB_RING;i++)
            {
                l[i]=(i&2) ? INT16_MIN : INT16_MAX;
                r[i]=(i&2) ? INT16_MAX : INT16_MIN;
            }
        state.fade=k>=16 ? 0 : 128;
        state.smooth_error=0;
#endif
        unsigned head=(state.position>>16)+USB_DELAY+(k%23)-11;
        mirror_render(&state,l,r,head,buf);
        output(buf,sizeof(buf));
    }
#ifndef MEASURE
    // One start per possible fractional delay, across every ring offset.
    // Alternate the two servo limits, including the 16-bit clock wrap.
    // Check the clip counter and fade as well as the PCM.
    for (uint32_t k=0;k<65536;k++)
    {
        state.position=((k*259u)<<16)|k;
        state.smooth_error=k&1 ? -32768 : 32768;
        state.fade=k%129;
        uint16_t head=(uint16_t)((state.position>>16)+USB_DELAY);
        mirror_render(&state,l,r,head,buf);
        output(buf,sizeof(buf));
        uint32_t result[]={state.clips,state.fade,state.position};
        output(result,sizeof(result));
    }
#endif
#ifdef __arm__
    register unsigned code asm("r0")=0;
    register unsigned sys asm("r7")=1;
    asm volatile("svc 0" :: "r"(code),"r"(sys) : "memory","cc");
    __builtin_unreachable();
#else
    return 0;
#endif
}
