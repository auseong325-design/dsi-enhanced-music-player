// Tap the post-volume SPU rings. A slow clock servo follows the USB host.
// All work per packet is bounded. The producer's read cursor is never moved.
#include "mirror.h"
#include "usb_taps.h"
#include <stddef.h>

_Static_assert(INTERVALS==256 && TAPS==28 && CORE_TAPS==12 && WING_SHIFT==12, "mirror_fir.s layout");
_Static_assert(USB_DELAY>2*USB_FRAMES+TAPS, "ring read guard");
#define SAMPLES (USB_FRAMES+TAPS)

#ifdef __arm__
_Static_assert(USB_PACKET==192 && USB_FRAMES==48 && USB_STEP+96<65536, "mirror_fir.s span");
extern void mirror_copy(const volatile int16_t *l, const volatile int16_t *r,
                        int32_t *x, unsigned pairs);
extern unsigned mirror_fir(const int32_t *coeffs,const int32_t *x,unsigned pos,
                           unsigned step,int16_t *stereo,unsigned fade);
#else
static inline int16_t quantize(mirror_t *s,int32_t v)
{
    int32_t q=v;
    if (q>32767) { s->clips++; q=32767; }
    if (q<-32768) { s->clips++; q=-32768; }
    if (s->fade<128) q=(q*(int32_t)s->fade)>>7;
    return (int16_t)q;
}

// The generator checks the 32- and 64-bit bounds for every row.
static inline uint64_t mirror_fir(const int32_t *c, const int32_t *x, int part, unsigned rev)
{
    enum { wings=TAPS-CORE_TAPS, wing=wings/2 };
    int32_t l=1<<(29-WING_SHIFT), r=l;
    for (int i=0;i<wings;i++)
    {
        int j=i<wing ? i : i+CORE_TAPS;
        int32_t h=c[rev ? wings-1-i : i];
        l+=x[2*j]*h;
        r+=x[2*j+1]*h;
    }
    int64_t a=(int64_t)l*(1<<WING_SHIFT), b=(int64_t)r*(1<<WING_SHIFT);
    for (int i=0;i<CORE_TAPS;i++)
    {
        int j=wings+2*(rev ? CORE_TAPS-1-i : i);
        int32_t h=c[j]+c[j+1]*part;
        a+=(int64_t)x[2*(i+wing)]*h;
        b+=(int64_t)x[2*(i+wing)+1]*h;
    }
    return (uint32_t)(a>>30) | ((uint64_t)(uint32_t)(b>>30)<<32);
}
#endif

void mirror_render(mirror_t *s,const volatile int16_t *left,const volatile int16_t *right,
                   uint16_t head,int16_t *stereo)
{
    if (!left || !right)
    {
        s->locked=false;
        for (int i=0;i<2*USB_FRAMES;i++) stereo[i]=0;
        return;
    }
    int error=(int16_t)(head-(s->position>>16)-USB_DELAY);
    if (!s->locked || error < -128 || error > 128)
    {
        if (s->locked) s->resets++;
        s->position=(uint32_t)(uint16_t)(head-USB_DELAY)<<16;
        s->smooth_error=0;
        s->locked=true;
        s->fade=0;
        error=0;
    }
    // Filter packet arrival jitter before adjusting the phase increment.
    s->smooth_error+=((error*256-s->smooth_error)>>5);
    int correction=s->smooth_error>>6;
    if (correction>96) correction=96;
    if (correction< -96) correction=-96;
    unsigned step=USB_STEP+correction;
    // Read the small window once from the shared RAM. Every convolution
    // afterwards uses local WRAM, including at the physical ring boundary.
    int32_t window[2*SAMPLES];
    unsigned start=((s->position>>16)+1-TAPS/2)&(USB_RING-1);
    unsigned pos=s->position&65535;
#ifdef __arm__
    // The rings start on word boundaries. Include an extra frame if start
    // is odd. Even then, the final tap uses at most frame 75 (indices 150 and 151).
    pos+=(start&1)<<16;
    start&=~1u;
    unsigned first=USB_RING-start;
    if (first>SAMPLES) first=SAMPLES;
    mirror_copy(left+start,right+start,window,first/2);
    if (first<SAMPLES) mirror_copy(left,right,window+2*first,(SAMPLES-first)/2);
    s->clips+=mirror_fir(bank[0],window,pos,step,stereo,s->fade);
    s->fade=s->fade<128-USB_FRAMES ? s->fade+USB_FRAMES : 128;
#else
    for (unsigned i=0;i<SAMPLES;i++)
    {
        unsigned k=(start+i)&(USB_RING-1);
        window[2*i]=left[k];
        window[2*i+1]=right[k];
    }
    for (int n=0;n<USB_FRAMES;n++,pos+=step)
    {
        unsigned index=pos>>16;
        unsigned frac=pos&65535;
        unsigned rev=frac>=32768;
        unsigned row=rev ? (65535-frac)>>8 : frac>>8;
        int part=(int)(frac&255)-128;
        uint64_t result=mirror_fir(bank[row],window+2*index,rev ? -part : part,rev);
        *stereo++=quantize(s,(int32_t)result);
        *stereo++=quantize(s,(int32_t)(result>>32));
        if (s->fade<128) s->fade++;
    }
#endif
    s->position+=step*USB_FRAMES;
}
