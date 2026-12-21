// Convert PC PCM with the player's 48-tap ARM9 FIR. The USB clock and the
// console crystal are independent. Correct a fraction of an input frame at
// a time instead of occasionally inserting or deleting an entire packet.
#include <string.h>
#include "receiver.h"
#include "audio_out.h"

enum { START=1920, MAX_TARGET=2700, LIMIT=3600, MAX_BURST=INPUT_COUNT/2 };

bool receiver_init(receiver_t *s)
{
    memset(s,0,sizeof(*s));
    return resampler_init(&s->src,48000,2,16,32768);
}

static void reset(receiver_t *s,uint32_t stamp,bool gap)
{
    if (s->playing || audio_fifo_level()) audio_flush();
    resampler_reset(&s->src);
    if (gap) s->rebuffers++;
    s->cursor=stamp;
    s->playing=false;
    s->error=s->fraction=0;
}

static void adjust(receiver_t *s,int ppm)
{
    resampler_t *r=&s->src;
    // r->phase is in 1/L units. A packet always advances by more than
    // one frame, so a negative correction can borrow from the FIR history.
    int total=s->fraction+ppm*USB_FRAMES*r->L;
    int delta=total/1000000;
    s->fraction=total-delta*1000000;
    int phase=r->phase+delta;
    if (phase<0) { r->pos--; phase+=r->L; }
    if (phase>=r->L) { r->pos++; phase-=r->L; }
    r->phase=phase;
}

void receiver_pump(receiver_t *s,const volatile usb_input_t *q)
{
    uint32_t stamp=q->stamp;
    if ((stamp^s->cursor)&~INPUT_INDEX)
        reset(s,stamp&~INPUT_INDEX,false);
    unsigned packets=(stamp-s->cursor)&INPUT_INDEX;
    audio_status_t status;
    audio_inspect(&status);
    unsigned level=status.fifo_level+status.out_level;
    if (packets>MAX_BURST || level>LIMIT || (s->playing && !level))
    {
        reset(s,stamp,true);
        return;
    }
    if (!packets) return;
    int ppm=0;
    if (s->playing && s->settle>0)
    {
        // The first SPU safety gap is silent and excluded from out_level.
        // Measure the actual queue only after that gap has passed.
        s->settle-=(int)packets;
        s->target=(int)level+(int)packets*USB_FRAMES;
        if (s->target>MAX_TARGET) s->target=MAX_TARGET;
    }
    else if (s->playing)
    {
        // Use total audio waiting on both sides of the SPU IRQ. Filter
        // USB jitter and bound the tempo change to 0.15 percent.
        int diff=(int)level+(int)packets*USB_FRAMES-s->target;
        s->error+=((diff*256-s->error)>>6);
        ppm=s->error>>7;
        if (ppm>1500) ppm=1500;
        if (ppm< -1500) ppm=-1500;
    }
    for (;packets;packets--)
    {
        const volatile int16_t *p=q->samples[s->cursor&(INPUT_COUNT-1)];
        int16_t in[USB_FRAMES*2] __attribute__((aligned(4)));
        int16_t out[(USB_FRAMES+2)*2] __attribute__((aligned(4)));
        for (int i=0;i<USB_FRAMES*2;i++) in[i]=p[i];
        // Do not use a packet that got replaced during the uncached copy.
        uint32_t current=q->stamp;
        if (((current^stamp)&~INPUT_INDEX) || ((current-s->cursor)&INPUT_INDEX)>=INPUT_COUNT)
        {
            reset(s,current,true);
            return;
        }
        resampler_push16(&s->src,in,USB_FRAMES);
        int n=resampler_pull(&s->src,out,USB_FRAMES+2);
        adjust(s,ppm);
        audio_fifo_write(out,n);
        s->cursor=(stamp&~INPUT_INDEX)|((s->cursor+1)&INPUT_INDEX);
    }
    if (!s->playing && audio_fifo_level()>=START)
    {
        audio_play();
        s->settle=30;
        s->playing=true;
    }
}
