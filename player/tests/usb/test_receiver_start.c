// USB receiver start against a timed model of the SPU queue.
//
// The real receiver and FIR run against the queue rules of audio_out.c: a
// fill interrupt every 238 output samples, 1464 samples kept ahead of the
// play head for PC audio, and a silent 512-sample lead-in that is not
// counted as queued audio. Time advances one output sample at a time, also
// while a burst is converted, so packets keep arriving and playing.
//
// Both channels carry one tone in quadrature. The angle between them gives
// the pitch of every frame that reaches the queue, and any skipped,
// repeated or stale frame shows as a phase step.
//
// The main loop reaches the receiver right after each fill interrupt, or
// only after a display update. How late it is when enough audio has arrived
// must not decide the pitch of the following seconds.
#include "receiver.h"
#include "audio_out.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MARGIN=512, PERIOD=238, AHEAD=MARGIN+4*PERIOD, LEAD=4096, FADE=256,
       START_LEVEL=1920, MAX_LEVEL=2700, WINDOW=11901 };
#define TONE 1000.0
#define RATE (33513982.0/704.0)
#define MS(x) ((unsigned)((x)*RATE/1000.0+0.5))

// ---- Console side -------------------------------------------------------
static uint64_t now;                    // Output samples since power on
static uint32_t fifo_wr, fifo_rd, spu_wr, spu_end;
static bool spu_on, starved;
static uint32_t gaps[MARGIN/32], gap_stamp, gap_count;
static unsigned starts, flushes, underruns, late;

// ---- PC side ------------------------------------------------------------
static usb_input_t in;
static receiver_t rx;
static int64_t usb_phase;
static int usb_ppm, cost;
static bool sending;
static uint64_t sent;

// ---- What reached the queue ---------------------------------------------
static unsigned run_frames;             // Since the last start or flush
static double last_angle, window_sum, pitch_first, pitch_worst, pitch_last;
static unsigned window_n, windows;
static unsigned level_low, level_high, fifo_low;
static bool measuring;
static unsigned failures;

static uint32_t queued(uint32_t pos)
{
    uint32_t ahead=spu_end-pos;
    return ahead<=LEAD && ahead<=spu_wr-pos ? ahead:0;
}

static void expire(uint32_t pos)
{
    if (gap_count && pos-gap_stamp>=MARGIN)
    {
        memset(gaps,0,sizeof(gaps));
        gap_count=0;
    }
    while (gap_count && gap_stamp!=pos)
    {
        unsigned k=gap_stamp++&(MARGIN-1);
        if (gaps[k>>5]&(1u<<(k&31))) { gaps[k>>5]&=~(1u<<(k&31)); gap_count--; }
    }
    gap_stamp=pos;
}

static uint32_t out_level(uint32_t pos)
{
    uint32_t ahead=queued(pos);
    if (gap_count) expire(pos);
    return ahead>gap_count ? ahead-gap_count:0;
}

static void fill(uint32_t pos)
{
    if (gap_count) expire(pos);
    if (!queued(pos)) spu_end=pos;
    if ((int32_t)(pos+MARGIN-spu_wr)>0) { late++; spu_wr=pos+MARGIN; }
    if (spu_on && starved && fifo_wr!=fifo_rd)
        spu_wr=queued(pos)>MARGIN ? spu_end:pos+MARGIN;
    uint32_t target=pos+AHEAD;
    while ((int32_t)(target-spu_wr)>0)
    {
        uint32_t n=target-spu_wr, avail=spu_on ? fifo_wr-fifo_rd:0;
        if (avail)
        {
            if (n>avail) n=avail;
            uint32_t silent=spu_wr-spu_end;
            if (silent && silent<=MARGIN)
            {
                expire(pos);
                for (uint32_t i=0;i<silent;i++)
                {
                    unsigned k=(spu_end+i)&(MARGIN-1);
                    gaps[k>>5]|=1u<<(k&31);
                }
                gap_count+=silent;
            }
            fifo_rd+=n;
            spu_end=spu_wr+n;
            starved=false;
        }
        else if (spu_on)
        {
            if (!starved) underruns++;
            starved=true;
        }
        spu_wr+=n;
    }
    if (spu_on && fifo_wr-fifo_rd<fifo_low) fifo_low=fifo_wr-fifo_rd;
}

static void tick(void)
{
    now++;
    if (sending)
    {
        usb_phase+=704000ll*(1000000+usb_ppm);
        if (usb_phase>=33513982000000ll)
        {
            usb_phase-=33513982000000ll;
            int16_t pcm[USB_FRAMES*2];
            for (int i=0;i<USB_FRAMES;i++,sent++)
            {
                double a=2*M_PI*TONE*(double)(sent%48000)/48000.0;
                pcm[2*i]=(int16_t)lrint(12000*sin(a));
                pcm[2*i+1]=(int16_t)lrint(12000*cos(a));
            }
            input_packet(&in,pcm);
        }
    }
    if (now%PERIOD==0) fill((uint32_t)now);
}

static void advance(unsigned ticks) { while (ticks--) tick(); }

// receiver.c is compiled with resampler_pull renamed to this: converting
// a packet takes time on the console.
int timed_pull(resampler_t *r,int16_t *out,int max)
{
    advance((unsigned)cost);
    return resampler_pull(r,out,max);
}

void audio_inspect(audio_status_t *st)
{
    memset(st,0,sizeof(*st));
    st->fifo_level=fifo_wr-fifo_rd;
    st->out_level=out_level((uint32_t)now);
    st->underruns=(uint16_t)underruns;
    st->late=(uint16_t)late;
}

uint32_t audio_fifo_level(void) { return fifo_wr-fifo_rd; }

void audio_fifo_write(const int16_t *data,uint32_t n)
{
    assert(n && n<=USB_FRAMES+2 && fifo_wr-fifo_rd+n<PCM_FIFO_FRAMES);
    for (uint32_t i=0;i<n;i++,run_frames++)
    {
        double angle=atan2(data[2*i],data[2*i+1]);
        if (run_frames>=64)
        {
            // The first frames after a reset hold the FIR's rising edge.
            double level=hypot(data[2*i],data[2*i+1]);
            double step=remainder(angle-last_angle,2*M_PI);
            double nominal=2*M_PI*TONE/RATE;
            // The clock correction shifts the FIR once per packet, by at
            // most 0.15 % of 48 frames. A lost frame would be 100 %.
            assert(fabs(level-12000)<60);
            assert(fabs(step/nominal-1)<0.1);
            if (measuring)
            {
                window_sum+=step;
                if (++window_n==WINDOW)
                {
                    double ppm=(window_sum/(WINDOW*nominal)-1)*1e6-usb_ppm;
                    if (!windows++) pitch_first=ppm;
                    if (fabs(ppm)>fabs(pitch_worst)) pitch_worst=ppm;
                    pitch_last=ppm;
                    window_sum=0;
                    window_n=0;
                }
            }
        }
        last_angle=angle;
    }
    fifo_wr+=n;
}

void audio_play(void)
{
    assert(!spu_on && fifo_wr-fifo_rd>=START_LEVEL);
    uint32_t pos=(uint32_t)now, from=pos+MARGIN;
    if (queued(pos)>MARGIN) from=spu_end;
    if ((int32_t)(spu_wr-from)>0) spu_wr=from;
    spu_on=true;
    starved=false;
    starts++;
    fill(pos);
}

bool audio_flush(void)
{
    uint32_t pos=(uint32_t)now, cut=pos+MARGIN;
    if (queued(pos)>MARGIN)
    {
        uint32_t left=spu_end-cut, fade=left<FADE ? left:FADE;
        fifo_rd-=left-fade;
        spu_end=cut+fade;
    }
    spu_on=starved=false;
    fifo_wr=fifo_rd;
    flushes++;
    run_frames=window_n=windows=0;
    window_sum=pitch_first=pitch_worst=pitch_last=0;
    return true;
}

// ---- Main loop ------------------------------------------------------------
typedef struct { unsigned at, length; } stall_t;    // Output samples

static void pump(void)
{
    bool was=rx.playing;
    receiver_pump(&rx,&in);
    assert(rx.src.phase>=0 && rx.src.phase<rx.src.L && rx.src.pos>=0 && rx.src.pos<=rx.src.fill);
    if (!rx.playing) return;
    // Everything received and not played yet, as the receiver counts it:
    // this is the level that the clock correction holds.
    unsigned level=fifo_wr-fifo_rd+out_level((uint32_t)now)+((in.stamp-rx.cursor)&INPUT_INDEX)*USB_FRAMES;
    if (!was) level_low=~0u, level_high=0;
    else if (rx.settle<=0)
    {
        if (level<level_low) level_low=level;
        if (level>level_high) level_high=level;
    }
}

static void begin(int ppm,int packet_cost,unsigned phase)
{
    memset(&in,0,sizeof(in));
    now=0;
    fifo_wr=fifo_rd=spu_end=0;
    spu_wr=LEAD;
    spu_on=starved=sending=measuring=false;
    memset(gaps,0,sizeof(gaps));
    gap_stamp=gap_count=0;
    starts=flushes=underruns=late=0;
    usb_phase=0;
    sent=0;
    usb_ppm=ppm;
    cost=packet_cost;
    run_frames=window_n=windows=0;
    window_sum=pitch_first=pitch_worst=pitch_last=0;
    level_low=fifo_low=~0u;
    level_high=0;
    assert(receiver_init(&rx));
    in.stamp=rx.cursor=USB_SPEAKER;
    advance(20*PERIOD+phase);
    sending=measuring=true;
}

// Runs until 'end'. Stall times count from the first packet's millisecond.
static void run(unsigned end,const stall_t *stalls,unsigned count)
{
    uint64_t origin=now, stop=origin+end;
    unsigned next=0;
    while (now<stop)
    {
        uint64_t irq=(now/PERIOD+1)*PERIOD;
        if (next<count && origin+stalls[next].at<=irq)
        {
            if (origin+stalls[next].at>now) advance((unsigned)(origin+stalls[next].at-now));
            advance(stalls[next++].length);
        }
        else advance((unsigned)(irq-now));
        pump();
    }
}

// One start, nothing lost, a target that was measured and not clipped, and
// a queue that stays where the clocks put it: half a frame per ppm.
static void steady(const char *what,int ppm)
{
    int up=ppm>0 ? ppm/2:0, down=ppm<0 ? -ppm/2:0;
    if (starts!=1 || flushes || rx.rebuffers || underruns || late || !windows ||
        rx.target<START_LEVEL+400 || rx.target>=MAX_LEVEL ||
        (int)level_high>rx.target+up+150 || (int)level_low<rx.target-down-150 ||
        fabs(pitch_worst)>abs(ppm)+150)
    {
        printf("FAIL %s: starts %u flushes %u rebuffers %u underruns %u late %u target %d "
               "queue %u..%u pitch first %+.0f worst %+.0f last %+.0f ppm\n",what,starts,flushes,
               rx.rebuffers,underruns,late,rx.target,level_low,level_high,pitch_first,pitch_worst,pitch_last);
#ifdef SURVEY
        failures++;     // Count every case instead of stopping at the first.
#else
        exit(1);
#endif
    }
}

typedef struct { double pitch; int target_low, target_high; unsigned fifo, runs; } summary_t;

static void note(summary_t *s)
{
    if (!s->runs++) { s->target_low=s->target_high=rx.target; s->fifo=fifo_low; s->pitch=pitch_worst; }
    if (rx.target<s->target_low) s->target_low=rx.target;
    if (rx.target>s->target_high) s->target_high=rx.target;
    if (fifo_low<s->fifo) s->fifo=fifo_low;
    if (fabs(pitch_worst)>fabs(s->pitch)) s->pitch=pitch_worst;
}

static void report(const char *what,const summary_t *s)
{
    printf("USB start %s: %u runs, target %d..%d, least FIFO at a fill %u, worst pitch %+.0f ppm\n",
           what,s->runs,s->target_low,s->target_high,s->fifo,s->pitch);
}

// One display update, placed anywhere around the moment enough audio has
// arrived. With the 5 ms to the next call, 26 ms stays inside the 32 ms
// burst limit. Updates longer than a video frame begin before playback,
// where they cannot starve the queue.
static void single(void)
{
    static const unsigned lengths[]={6,11,17,22,26};
    summary_t all={0};
    for (unsigned l=0;l<5;l++)
        for (unsigned at=0;at<=(lengths[l]>17 ? 38u:70u);at+=2)
            for (int c=0;c<=12;c+=12)
            {
                stall_t stall={MS(at)+at*7%PERIOD,MS(lengths[l])};
                begin(0,c,(at*53+l*31)%PERIOD);
                run(MS(5000),&stall,1);
                char what[64];
                snprintf(what,sizeof(what),"%u ms update at %u ms, %d per packet",lengths[l],at,c);
                steady(what,0);
                note(&all);
            }
    report("one late display update",&all);
}

// A status page that repaints in every video frame while the stream
// starts: the receiver runs once per frame for the first second.
static void busy(void)
{
    summary_t all={0};
    for (unsigned phase=0;phase<17;phase++)
        for (int c=0;c<=12;c+=6)
        {
            stall_t stalls[60];
            for (unsigned i=0;i<60;i++)
                stalls[i]=(stall_t){MS(phase)+i*MS(16.7),MS(11+(i*7+phase)%5)};
            begin(0,c,(phase*97)%PERIOD);
            run(MS(6000),stalls,60);
            char what[64];
            snprintf(what,sizeof(what),"busy frames, phase %u ms, %d per packet",phase,c);
            steady(what,0);
            note(&all);
        }
    report("repainting every frame",&all);
}

// Independent clocks. The pitch follows the PC, and the queue moves by
// half a frame per ppm without reaching either end.
static void drift(void)
{
    static const int ppm[]={-1000,-300,300,1000};
    for (unsigned d=0;d<4;d++)
        for (unsigned heavy=0;heavy<2;heavy++)
        {
            stall_t stalls[120];
            for (unsigned i=0;i<120;i++)
                stalls[i]=(stall_t){MS(3)+i*MS(16.7),MS(heavy ? 12:2)};
            begin(ppm[d],6,d*40+heavy*17);
            run(MS(45000),stalls,120);
            char what[64];
            snprintf(what,sizeof(what),"%+d ppm%s",ppm[d],heavy ? ", busy start":"");
            steady(what,ppm[d]);
            assert(fabs(pitch_last)<60);
            printf("USB start %+5d ppm%s: target %d, queue %u..%u, final pitch error %+.0f ppm\n",
                   ppm[d],heavy ? ", busy":"",rx.target,level_low,level_high,pitch_last);
        }
}

// A stall beyond the burst limit, and a host that pauses the stream:
// every later start must settle like the first.
static void restarts(void)
{
    for (unsigned at=0;at<12;at++)
    {
        stall_t first[2]={{MS(20+at*3),MS(15)},{MS(3000)+at*11,MS(48)}};
        begin(0,6,at*19);
        run(MS(3500),first,2);
        assert(starts==2 && flushes==1 && rx.rebuffers==1);
        starts=1;
        flushes=rx.rebuffers=underruns=0;
        stall_t again={MS(4+at*2),MS(16)};
        run(MS(5000),&again,1);
        steady("after a rebuffer",0);

        sending=false;
        input_reset(&in);
        run(MS(400),NULL,0);
        assert(!rx.playing && flushes==1 && fifo_wr==fifo_rd);
        starts=flushes=0;
        sending=true;
        stall_t resume={MS(25+at*2),MS(17)};
        run(MS(5000),&resume,1);
        steady("after a host pause",0);
    }
    printf("USB start PASS: rebuffer and host pause settle like the first start\n");
}

int main(void)
{
    single();
    busy();
    drift();
    restarts();
    if (failures) printf("USB start: %u cases failed\n",failures);
    return failures!=0;
}
