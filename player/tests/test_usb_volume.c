// The volume of the linked speaker (volume.twl.c) against several PCs: one
// that answers the keys, one that ignores them, a slow one, and a random mix.
// What must hold: a session opens quietly whatever the PC remembers, a key is
// one step, only a key ever talks to the PC, and nothing jumps up.
#include "volume.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static usb_volume_t v;
static uint32_t word;
static int32_t before;
static unsigned steepest;

enum { START=(5*VOLUME_FULL+10)/20 };
static int near(double a,double b,double by) { return fabs(a-b)<=by; }
static int32_t percent(int p) { return (p*VOLUME_FULL+50)/100; }

static void frames(unsigned n)
{
    while (n--)
    {
        before=v.heard;
        volume_tick(&v);
        assert(v.heard<=before+VOLUME_RISE && v.heard>=0 && v.heard<=VOLUME_FULL);
        assert(v.level>=0 && v.level<=VOLUME_FULL && volume_gain(&v)<=VOLUME_FULL && volume_percent(&v)<=100);
        if (v.heard>before && (unsigned)(v.heard-before)>steepest) steepest=(unsigned)(v.heard-before);
    }
}

// ---- what the ARM7 reports ----
static unsigned levels,mutes,life;
static int decibel=USB_DB_START;
static bool muted,ready,set_level,set_mute;
static void tell(void)
{
    word=(uint16_t)(int16_t)decibel|(muted?USB_MIXER_MUTE:0)|(set_level?USB_MIXER_SET:0)|
         (set_mute?USB_MIXER_MUTED:0)|(ready?USB_MIXER_READY:0)|(life&7)<<21|(levels&3)<<24|(mutes&3)<<26;
    volume_report(&v,word);
}
static void configure(void)
{
    life++;
    ready=true;
    set_level=set_mute=false;
    tell();
}
static int to_db(double amplitude)
{
    if (amplitude<=0.001) return USB_DB_MIN;
    int d=(int)lround(20*log10(amplitude)*256/USB_DB_STEP)*USB_DB_STEP;
    return d<USB_DB_MIN?USB_DB_MIN:d>0?0:d;
}
static void pc_volume(double amplitude) { decibel=to_db(amplitude); set_level=true; levels++; tell(); }
static void pc_mute(bool on) { muted=on; set_mute=true; mutes++; tell(); }
static void begin(void)
{
    volume_init(&v,START);
    levels=mutes=life=0; decibel=USB_DB_START; muted=ready=set_level=set_mute=false;
    tell();
    assert(volume_gain(&v)==START && volume_percent(&v)==25);
}
static void opened(double remembered)
{
    configure();
    pc_mute(false);
    pc_volume(remembered);
    frames(5);
    volume_open(&v);
    pc_volume(remembered);
    frames(VOLUME_OPENING+1);
}

static void curve(void)
{
    assert(!volume_amplitude(USB_DB_MIN) && !volume_amplitude(-32768) && volume_amplitude(0)==VOLUME_FULL);
    assert(volume_amplitude(1000)==VOLUME_FULL);
    int32_t last=0;
    for (int d=USB_DB_MIN+1;d<=0;d++)
    {
        int32_t a=volume_amplitude(d);
        double exact=VOLUME_FULL*pow(10,d/5120.0);
        assert(a>=last && fabs(a-exact)<=1+exact*0.002);
        last=a;
    }
    // The value a host reads before it has set any is the 25 % of the DSi.
    assert(near(volume_amplitude(USB_DB_START),START,20));
}

static void opening(void)
{
    // Whatever Windows remembers, a session does not get louder by itself.
    for (int p=0;p<=100;p++)
    {
        begin();
        opened(p/100.0);
        int want=p<25?p:25;
        assert(near(v.level,percent(want),40+want) && v.heard==v.level);
        assert(v.host==volume_amplitude(decibel));
    }
    // Several values while it opens: the lowest does not stick.
    begin();
    configure();
    pc_volume(1);
    frames(10);
    pc_volume(0.05);
    assert(near(v.level,percent(5),40));
    frames(10);
    pc_volume(1);
    assert(v.level==START);
    // Muted by the PC, or by the DSi before the PC was there.
    begin();
    configure();
    pc_mute(true);
    assert(v.muted);
    pc_mute(false);
    frames(30);
    assert(!v.muted && v.heard==START);
    begin();
    assert(!volume_press(&v,USB_KEY_MUTE) && v.muted);
    configure();
    pc_mute(false);
    pc_volume(1);
    frames(200);
    assert(v.muted && !v.heard);
    // It opens the device again later, in the same configuration: nothing
    // new. After a new one: from the level of now, again only downwards.
    begin();
    opened(0.5);
    pc_volume(0.1);
    frames(200);
    assert(near(v.level,percent(5),60));    // down in proportion, 25 at 50 is 5 at 10
    volume_open(&v);
    configure();
    pc_volume(0.8);
    frames(200);
    assert(near(v.level,percent(5),60));
}

// A PC in steps of its own, as Windows has them.
static double slider;
static void pc_key(unsigned key,double by)
{
    if (key==USB_KEY_MUTE) { pc_mute(!muted); return; }
    double to=slider+(key==USB_KEY_LOUDER?by:-by);
    if (to>1) to=1;
    if (to<0) to=0;
    if (to==slider) return;
    slider=to;
    pc_volume(slider);
}

static void answering(void)
{
    // Level with the PC: the DSi does exactly what the PC says.
    begin();
    slider=0.25;
    opened(slider);
    for (int i=0;i<10;i++)
    {
        unsigned k=volume_press(&v,USB_KEY_LOUDER);
        assert(k==USB_KEY_LOUDER);
        int32_t was=v.level;
        frames(3);
        assert(v.level==was);               // not before the PC has spoken
        pc_key(k,0.02);
        assert(v.level==volume_amplitude(decibel));
        frames(60);
        assert(v.level==volume_amplitude(decibel) && v.heard==v.level);
    }
    assert(near(v.level,percent(45),120));
    // And back, from the PC's own slider: absolute as well.
    for (int i=0;i<10;i++) { slider-=0.02; pc_volume(slider); frames(2); assert(v.level==volume_amplitude(decibel)); }
    // The PC stands at full: 5 % for each step, never more, until both meet.
    begin();
    slider=1;
    opened(slider);
    assert(v.level==START);
    int32_t last=v.level;
    unsigned presses=0;
    while (v.level<VOLUME_FULL && presses<40)
    {
        unsigned k=volume_press(&v,USB_KEY_LOUDER);
        if (k) pc_key(k,0.02);
        frames(1);
        assert(v.level>last && v.level<=last+percent(5)+2);
        last=v.level;
        presses++;
        frames(30);
        assert(v.level==last);
    }
    assert(presses==15);
    // The PC at 60 %, the DSi at 25: its slider up means one step up here.
    begin();
    slider=0.6;
    opened(slider);
    slider=0.62;
    pc_volume(slider);
    assert(v.level>START && v.level<=START+percent(5)+2);
    // A long push of that slider is meant: in proportion, 25 at 30 is 83 at
    // 100, and it rises over a second like everything else.
    begin();
    slider=0.3;
    opened(slider);
    pc_volume(1);
    assert(near(v.level,percent(83),150) && v.heard==START);
    frames(60);
    assert(v.heard==v.level);
    // Down lowers both, and mute goes both ways.
    last=v.level;
    pc_volume(0.5);
    assert(near(v.level,last*0.5,60));
    assert(volume_press(&v,USB_KEY_MUTE)==USB_KEY_MUTE && !v.muted);
    pc_key(USB_KEY_MUTE,0);
    assert(v.muted);
    pc_mute(false);
    assert(!v.muted);
    // At its end the PC has nothing to say. The DSi goes on alone.
    begin();
    slider=1;
    opened(slider);
    assert(!volume_press(&v,USB_KEY_LOUDER) && near(v.level,percent(30),2));
    begin();
    opened(0);
    assert(!v.level && !volume_press(&v,USB_KEY_SOFTER) && !v.level);
}

static void ignoring(void)
{
    begin();
    opened(0.25);
    int32_t was=v.level;
    assert(volume_press(&v,USB_KEY_LOUDER)==USB_KEY_LOUDER);
    frames(VOLUME_WAIT-1);
    assert(v.level==was);
    frames(1);
    assert(near(v.level,percent(30),2));    // helped itself after 0.3 s
    frames(200);
    assert(near(v.level,percent(30),2));    // once
    assert(volume_press(&v,USB_KEY_LOUDER));
    frames(VOLUME_WAIT);
    assert(near(v.level,percent(35),2));
    // Two are enough to know this PC: at once from now on, and unasked.
    for (int i=0;i<13;i++) assert(!volume_press(&v,USB_KEY_LOUDER));
    assert(v.level==VOLUME_FULL);
    for (int i=0;i<25;i++) assert(!volume_press(&v,USB_KEY_SOFTER));
    assert(!v.level);
    // It speaks after all: asked again.
    pc_volume(0.3);
    assert(volume_press(&v,USB_KEY_LOUDER)==USB_KEY_LOUDER);
    // Mute the same way, on its own account.
    begin();
    opened(0.25);
    for (int i=0;i<2;i++)
    {
        assert(volume_press(&v,USB_KEY_MUTE)==USB_KEY_MUTE && !v.muted);
        frames(VOLUME_WAIT);
        assert(v.muted && !v.heard);
        // The PC was never muted: only the DSi has to come back.
        assert(!volume_press(&v,USB_KEY_MUTE) && !v.muted);
        frames(60);
    }
    assert(!volume_press(&v,USB_KEY_MUTE) && v.muted);
    frames(1);
    assert(!v.heard);
    // Held down: a burst is asked for once and done once, all of it.
    begin();
    opened(0.25);
    for (int i=0;i<4;i++) { assert(volume_press(&v,USB_KEY_LOUDER)); frames(4); }
    frames(VOLUME_WAIT);
    assert(near(v.level,percent(45),4));
    // No PC, or one that sleeps: the DSi alone.
    begin();
    assert(!volume_press(&v,USB_KEY_LOUDER) && near(v.level,percent(30),2));
    configure();
    assert(volume_press(&v,USB_KEY_LOUDER));
    ready=false;
    tell();
    assert(near(v.level,percent(35),2));    // it left before it answered
}

static void late(void)
{
    // The answer comes after the DSi has helped itself: not a second step.
    for (int wait=VOLUME_WAIT;wait<VOLUME_WAIT+VOLUME_LATE-2;wait+=3)
    {
        begin();
        slider=0.25;
        opened(slider);
        assert(volume_press(&v,USB_KEY_LOUDER));
        frames((unsigned)wait);
        assert(near(v.level,percent(30),2));
        pc_key(USB_KEY_LOUDER,0.02);
        assert(v.level<=percent(30)+2 && v.level>=percent(26));
        frames(200);
        assert(v.level<=percent(30)+2);
        // Which leaves both at the same place, or the DSi below.
        assert(v.level<=v.host);
    }
}

// Everything at random against a PC with a random mind. On top of the checks
// in frames(): a step is worth 5 % at most, plus an eighth of that where it
// lands on the next round number. A push of the PC's slider gives no more
// than its own proportion or one step, and never beyond where the PC stands.
static int32_t floor_of(int32_t a,int32_t b) { return a>b?a:b; }
static void push(double to)
{
    int32_t was=v.level,old=v.host;
    pc_volume(to);
    int32_t now=v.host,most=was+percent(5)+210;
    if (old>0 && now>old) most=floor_of(most,(int32_t)((int64_t)was*now/old)+3);
    if (old>=0 && was>=old) most=floor_of(most,now);
    assert(v.level<=most && v.level<=floor_of(was,now));
}
static void mixture(void)
{
    srand(20261223);
    unsigned keys=0,alone=0;
    for (int round=0;round<2000;round++)
    {
        begin();
        slider=(rand()%101)/100.0;
        opened(slider);
        assert(v.level<=START);
        int mind=rand()%4;                  // 0 answers, 1 slowly, 2 sometimes, 3 never
        for (int i=0;i<60;i++)
        {
            unsigned key=1u<<(3+rand()%3);
            unsigned k=0;
            int32_t was=v.level;
            int owed=v.asked>0?v.asked:0;       // pressed before, not done yet
            if (rand()%3)
            {
                k=volume_press(&v,key);
                keys++;
                alone+=!k;
                assert(!k || k==key);
            }
            frames((unsigned)(mind==1?20+rand()%30:rand()%4));
            if (k && mind!=3 && (mind!=2 || rand()&1)) pc_key(k,0.02);
            // Asked, helped itself, and answered late: still one step.
            if (v.level>was+(1+owed)*(percent(5)+210))
            {
                printf("round %d.%d: key %u sent %u, PC %d of mind %d, level %d to %d, late %d\n",
                       round,i,key,k,v.host,mind,was,v.level,v.late);
                fflush(stdout);
                abort();
            }
            if (!(rand()%10)) { slider=(rand()%101)/100.0; push(slider); }
            if (!(rand()%25)) pc_mute(rand()&1);
            if (!(rand()%60)) { configure(); pc_volume(slider); frames(VOLUME_OPENING); }
            frames((unsigned)(rand()%40));
        }
        // Quiet afterwards: without a key or the PC nothing moves.
        frames(100);
        int32_t level=v.level;
        bool still=v.muted;
        frames(300);
        assert(v.level==level && v.muted==still && v.heard==(still?0:level));
    }
    assert(steepest<=VOLUME_RISE);
    printf("USB volume PASS: 101 opening levels, one step a key, deaf, slow and random PCs; "
           "%u keys, %u done alone, steepest rise %u of %u a frame\n",keys,alone,steepest,VOLUME_FULL);
}

int main(void)
{
    curve();
    opening();
    answering();
    ignoring();
    late();
    mixture();
    return 0;
}
