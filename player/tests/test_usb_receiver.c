// Real player FIR, synthetic USB packets and a separate, timed SPU consumer.
#include "receiver.h"
#include "audio_out.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static unsigned level,low,high,starts,flushes;
static uint64_t frames;
static bool playing;
static int verify;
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
    assert(!playing && level>=1920);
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
}

static void consume(int count)
{
    if (playing)
    {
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
    assert(starts==1 && !flushes && !rx.rebuffers && low>=960 && high<3400);
    assert((in.stamp>>24)==0x3b && ticks>5000 && frames>1400000);
    printf("USB sink %+d ppm, %llu frames, queue %u..%u, rebuffer %u\n",ppm,
           (unsigned long long)frames,low,high,rx.rebuffers);
    input_reset(&in);
    receiver_pump(&rx,&in);
    assert(!level && !rx.playing && !playing && flushes==1);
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
    faults();
    return 0;
}
