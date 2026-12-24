// Convert PC PCM with the player's 48-tap ARM9 FIR. The USB clock and the
// console crystal are independent. Correct a fraction of an input frame at
// a time instead of occasionally inserting or deleting an entire packet.
#include <string.h>
#include "receiver.h"
#include "audio_out.h"

enum { START=1920, MAX_TARGET=2700, LIMIT=3600, MAX_BURST=INPUT_COUNT/2, SETTLE=30 };
// Packets that wait when the interrupt takes over from a busy main loop.
enum { LATE=10 };
// The short delay. Half the queue, so the interrupt has to come sooner.
enum { QUICK_START=960, QUICK_LATE=5 };
// The queue settles one silent SPU lead-in (512 frames) above the level
// it starts with. The clock correction removes whatever settles above
// MAX_TARGET by raising the pitch for many seconds, so the start never
// keeps that much: a full hold buffer, the lead-in and two packets still
// fit below the limit.
_Static_assert(RECEIVER_HOLD>=START && RECEIVER_HOLD+512+2*USB_FRAMES<=MAX_TARGET &&
               !(RECEIVER_HOLD&(RECEIVER_HOLD-1)), "USB start level");

bool receiver_init(receiver_t *s)
{
    memset(s,0,sizeof(*s));
    s->from=START;
    s->late=LATE;
    eq_init(&s->eq);
    tone_init(&s->tone);
    return resampler_init(&s->src,48000,2,16,32768);
}

void receiver_tune(receiver_t *s,const int8_t *gain,unsigned tone,bool quick)
{
    static const int8_t flat[EQ_BANDS];
    int from=quick?QUICK_START:START;
    s->busy=true;               // the interrupt stays out
    __asm__ volatile("" ::: "memory");
    eq_set(&s->eq,gain?gain:flat);
    tone_set(&s->tone,tone);
    if (from!=s->from) s->again=true;
    s->from=from;
    s->late=quick?QUICK_LATE:LATE;
    __asm__ volatile("" ::: "memory");
    s->busy=false;
}

static void reset(receiver_t *s,uint32_t stamp,bool gap)
{
    if (s->playing || audio_fifo_level()) audio_flush();
    resampler_reset(&s->src);
    eq_reset(&s->eq);
    tone_reset(&s->tone);
    s->again=false;
    if (gap) s->rebuffers++;
    s->cursor=stamp;
    s->playing=false;
    s->error=s->fraction=0;
    s->held=0;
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

// Nothing is audible yet. Keep the newest frames only.
static void hold(receiver_t *s,const int16_t *frames,int n)
{
    for (int i=0;i<n;i++)
    {
        unsigned k=s->head++&(RECEIVER_HOLD-1);
        s->hold[2*k]=frames[2*i];
        s->hold[2*k+1]=frames[2*i+1];
    }
    s->held+=(unsigned)n;
    if (s->held>RECEIVER_HOLD) s->held=RECEIVER_HOLD;
}

static void start(receiver_t *s,const volatile usb_input_t *q)
{
    // As if this call had come in time.
    if (s->held>(unsigned)s->from+RECEIVER_HOLD-START) s->held=(unsigned)s->from+RECEIVER_HOLD-START;
    for (unsigned left=s->held;left;)
    {
        unsigned k=(s->head-left)&(RECEIVER_HOLD-1);
        unsigned n=left<USB_FRAMES ? left:USB_FRAMES;
        if (n>RECEIVER_HOLD-k) n=RECEIVER_HOLD-k;
        audio_fifo_write(&s->hold[2*k],n);
        left-=n;
    }
    s->held=0;
    audio_play();
    // The SPU lead-in begins now. Packets already waiting arrived before
    // it and do not count towards the time it needs to pass.
    unsigned waiting=(q->stamp-s->cursor)&INPUT_INDEX;
    s->settle=SETTLE+(int)(waiting<MAX_BURST ? waiting:MAX_BURST);
    s->playing=true;
}

// One packet in the player's clock, and through its equalizer if wanted.
static int pull(receiver_t *s,int16_t *out)
{
    bool eq=eq_active(&s->eq),tone=tone_active(&s->tone);
    if (!eq && !tone) return resampler_pull(&s->src,out,USB_FRAMES+2);
    int n=resampler_pull_q29(&s->src,s->fine,USB_FRAMES+2);
    if (n<=0) return 0;
    if (eq) eq_process(&s->eq,s->fine,n,2);
    if (tone) tone_process(&s->tone,s->fine,n,2);
    resampler_quantize(&s->src,s->fine,out,n);
    return n;
}

// Converts the packets published so far. False if there were none.
// assist: called from the interrupt, only for a stream that runs normally.
static bool convert(receiver_t *s,const volatile usb_input_t *q,bool assist)
{
    uint32_t stamp=q->stamp;
    if ((stamp^s->cursor)&~INPUT_INDEX)
    {
        if (assist) return false;
        reset(s,stamp&~INPUT_INDEX,false);
    }
    else if (s->again)
    {
        if (assist) return false;
        reset(s,stamp,false);
    }
    unsigned packets=(stamp-s->cursor)&INPUT_INDEX;
    if (assist && packets<(unsigned)(s->assisted?1:s->late)) return false;
    audio_status_t status;
    audio_inspect(&status);
    unsigned level=status.fifo_level+status.out_level;
    if (packets>MAX_BURST || level>LIMIT || (s->playing && !level))
    {
        if (!assist) reset(s,stamp,true);
        return false;
    }
    if (!packets) return false;
    int ppm=0;
    if (s->playing && s->settle>0)
    {
        // The first SPU safety gap is silent and excluded from out_level.
        // Measure the actual queue only after that gap has passed.
        s->settle-=(int)packets;
        s->target=(int)level+(int)packets*USB_FRAMES;
        if (s->target>MAX_TARGET-START+s->from) s->target=MAX_TARGET-START+s->from;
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
            if (!assist) reset(s,current,true);
            return false;
        }
        resampler_push16(&s->src,in,USB_FRAMES);
        int n=pull(s,out);
        adjust(s,ppm);
        if (s->playing) audio_fifo_write(out,n);
        else hold(s,out,n);
        s->cursor=(stamp&~INPUT_INDEX)|((s->cursor+1)&INPUT_INDEX);
    }
    return true;
}

static void pump(receiver_t *s,const volatile usb_input_t *q)
{
    if (!convert(s,q,false) || s->playing || s->held<(unsigned)s->from) return;
    // The main loop may come here a whole display update late, and a long
    // burst takes milliseconds to convert. Follow the packets published
    // meanwhile, then start with the newest audio only. The level that the
    // clock correction holds afterwards must not depend on how late this
    // call was.
    for (int i=0;i<4 && q->stamp!=s->cursor;i++)
        if (!convert(s,q,false)) return;
    // A new stream generation in between starts over with an empty hold.
    if (s->held>=(unsigned)s->from) start(s,q);
}

void receiver_pump(receiver_t *s,const volatile usb_input_t *q)
{
    s->busy=true;
    __asm__ volatile("" ::: "memory");
    s->assisted=false;
    pump(s,q);
    __asm__ volatile("" ::: "memory");
    s->busy=false;
}

void receiver_assist(receiver_t *s,const volatile usb_input_t *q)
{
    if (s->busy || !s->playing) return;
    if (convert(s,q,true)) s->assisted=true;
}
