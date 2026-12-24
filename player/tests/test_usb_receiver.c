// Real player FIR, synthetic USB packets and a separate, timed SPU consumer.
#include "receiver.h"
#include "audio_out.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Of the converter without equalizer (0.61), for the noise of colored(0).
#define PLAIN_SOUND 0xa7049aca6009dc06ull

static unsigned level,low,high,starts,flushes;
static uint64_t frames;
static bool playing,may_dry,quick;
static int verify;
static uint64_t sum;
static receiver_t rx;
static usb_input_t in;
static int16_t pcm[USB_FRAMES*2];

void audio_inspect(audio_status_t *st)
{
    memset(st,0,sizeof(*st));
    st->out_level=playing && level>900 ? 900:0;
    st->fifo_level=level-st->out_level;
}

void audio_play(void)
{
    assert(!playing && level>=(quick?960:1920) && level<=(quick?1088:2048));
    playing=true;
    starts++;
}
bool audio_flush(void) { level=0; playing=false; flushes++; return true; }
uint32_t audio_fifo_level(void) { return level; }
void audio_fifo_write(const int16_t *data,uint32_t n)
{
    assert(n && n<=50 && level+n<PCM_FIFO_FRAMES);
    if (verify)
    {
        for (unsigned i=0;i<n;i++)
            if (frames+i>=64)
            {
                assert(abs(data[i*2]-13920)<=2);
                assert(abs(data[i*2+1]+21000)<=2);
            }
    }
    for (unsigned i=0;i<2*n;i++) sum=(sum^(uint16_t)data[i])*1099511628211ull;
    level+=n;
    frames+=n;
}
static void begin(void)
{
    memset(&in,0,sizeof(in));
    for (int i=0;i<USB_FRAMES;i++) { pcm[2*i]=13920; pcm[2*i+1]=-21000; }
    playing=false;
    level=frames=starts=flushes=high=0;
    low=~0u;
    assert(receiver_init(&rx));
    if (quick) receiver_tune(&rx,NULL,TONE_OFF,true);
    rx.again=false;
}

static void consume(int count)
{
    if (playing)
    {
        if (may_dry && level<=(unsigned)count) { level=0; return; }
        assert(level>(unsigned)count);
        level-=count;
        if (low>level) low=level;
    }
}

static void run(int ppm)
{
    begin();
    verify=1;
    // Cross the 24-bit producer counter wrap and all 64 packet indices.
    in.stamp=rx.cursor=0x3bffff00u;
    const int64_t unit=704000000000ll;
    int64_t phase=0;
    uint32_t rng=31;
    unsigned next=4;
    int ticks=0;
    for (unsigned ms=0;ms<30000;ms++)
    {
        input_packet(&in,pcm);
        phase+=33513982ll*(1000000+ppm);
        int count=(int)(phase/unit);
        phase-=count*unit;
        consume(count);
        if (--next) continue;
        rng=rng*1664525u+1013904223u;
        next=3+((rng>>19)%5);
        receiver_pump(&rx,&in);
        assert(rx.src.phase>=0 && rx.src.phase<rx.src.L &&
               rx.src.pos>=0 && rx.src.pos<=rx.src.fill);
        if (level>high) high=level;
        ticks++;
    }
    assert(starts==1 && !flushes && !rx.rebuffers && low>=(quick?256:960) && high<3400);
    assert((in.stamp>>24)==0x3b && ticks>5000 && frames>1400000);
    printf("USB sink %s %+d ppm, %llu frames, queue %u..%u, rebuffer %u\n",quick?"quick ":"steady",ppm,
           (unsigned long long)frames,low,high,rx.rebuffers);
    input_reset(&in);
    receiver_pump(&rx,&in);
    assert(!level && !rx.playing && !playing && flushes==1);
}

// The main loop repaints both screens for up to a second: the interrupt of
// the output, every 5 ms, carries on alone. frames later nothing is missing.
static void stall(bool helped)
{
    static const unsigned pause[]={20,45,60,90,150,400,1000};
    begin();
    verify=1;
    may_dry=!helped;
    const int64_t unit=704000000000ll;
    int64_t phase=0;
    unsigned ms=0,until=0,next=0;
    for (unsigned n=0;n<sizeof(pause)/sizeof(*pause);n++)
    {
        for (until=ms+3000+pause[n];ms<until;ms++)
        {
            input_packet(&in,pcm);
            phase+=33513982ll*1000200;
            int count=(int)(phase/unit);
            phase-=count*unit;
            consume(count);
            if (!(ms%5) && helped) receiver_assist(&rx,&in);
            if (until-ms>pause[n] && !(ms%5)) receiver_pump(&rx,&in);
            if (level>high) high=level;
            if (!helped && rx.rebuffers) { assert(pause[n]>=45); return; }
        }
        next=rx.cursor;
    }
    assert(helped && starts==1 && !flushes && !rx.rebuffers && low>=(quick?480:960) && high<3400 && next);
    // Never in the middle of the main loop's own turn.
    rx.busy=true;
    unsigned cursor=rx.cursor;
    for (int i=0;i<20;i++) input_packet(&in,pcm);
    receiver_assist(&rx,&in);
    assert(rx.cursor==cursor);
    rx.busy=false;
    // It resets nothing either: a new stream waits for the main loop.
    input_reset(&in);
    for (int i=0;i<20;i++) input_packet(&in,pcm);
    receiver_assist(&rx,&in);
    assert(rx.cursor==cursor && !flushes);
    printf("USB sink stalls PASS, %s: main loop away for 20 to 1000 ms, queue %u..%u, no gap\n",quick?"quick":"steady",low,high);
}

// The equalizer and the sound modes. Off, every sample is the one that came
// out before they existed; turned on, off and over while the sound runs they
// leave no gap.
static int16_t noise(uint32_t *seed)
{
    *seed=*seed*1664525u+1013904223u;
    return (int16_t)(*seed>>16);
}
static uint64_t colored(int way)
{
    static const int8_t loud[EQ_BANDS]={6,5,4,2,0,0,0,1,3,4};
    uint32_t seed=7;
    begin();
    verify=0;
    sum=14695981039346656037ull;
    for (unsigned ms=0;ms<12000;ms++)
    {
        for (int i=0;i<2*USB_FRAMES;i++) pcm[i]=noise(&seed)/2;
        input_packet(&in,pcm);
        consume(47+(ms*3%5<3));
        if (!(ms%3)) receiver_pump(&rx,&in);
        if (way==1 && ms==2000) receiver_tune(&rx,NULL,TONE_OFF,false);
        if (way==2 && ms==2000) receiver_tune(&rx,loud,TONE_OFF,false);
        if (way==2 && ms==4000) receiver_tune(&rx,loud,TONE_TAPE,false);
        if (way==2 && ms==6000) receiver_tune(&rx,loud,TONE_RADIO,false);
        if (way==2 && ms==8000) { receiver_tune(&rx,NULL,TONE_OFF,false); }
        if (way==2 && ms==11000) assert(!eq_active(&rx.eq) && !tone_active(&rx.tone));
        if (way==3 && ms==4000) receiver_tune(&rx,NULL,TONE_OFF,true);
        if (way==3 && ms==4000) quick=true;
    }
    quick=false;
    assert(!rx.rebuffers && starts==(way==3?2u:1u) && flushes==(way==3?1u:0u));
    return sum;
}

static void faults(void)
{
    begin();
    verify=0;
    for (unsigned i=0;i<INPUT_COUNT+1;i++) input_packet(&in,pcm);
    receiver_pump(&rx,&in);
    assert(!level && rx.rebuffers==1);
    for (int i=0;i<45;i++)
    {
        input_packet(&in,pcm);
        receiver_pump(&rx,&in);
    }
    assert(starts==1);
    level=0;
    receiver_pump(&rx,&in);
    assert(!level && !playing && rx.rebuffers==2);
    for (int i=0;i<130;i++)
    {
        input_packet(&in,NULL);
        receiver_pump(&rx,&in);
    }
    assert(starts>=2 && rx.rebuffers>=3);
    input_reset(&in);
    receiver_pump(&rx,&in);
    assert(!level && !playing && !rx.src.pos && !rx.src.phase);
    printf("USB sink faults PASS: reader lag, dry queue, stalled clock, generation change\n");
}
int main(void)
{
    run(0); run(-500); run(500); run(-1000); run(1000);
    stall(false);
    stall(true);
    faults();
    uint64_t plain=colored(0);
    assert(plain==PLAIN_SOUND && colored(1)==plain && colored(2)!=plain);
    colored(3);
    printf("USB sink sound PASS: off is the same to the bit, equalizer and modes without a gap, one restart for another delay\n");
    quick=true;
    run(0); run(-500); run(500); run(-1000); run(1000);
    stall(true);
    return 0;
}
