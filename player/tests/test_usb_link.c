// Host protocol test of the linked speaker (uac_start(&d,UAC_LINK)): sound,
// the remote control and the volume. uac.c runs against tests/usb/dspico.h,
// which stops for good on everything that stops the real firmware, and a
// host that moves the bus on while the DSi is still talking to its slot.
#include "uac.h"
#include "usb/dspico.h"
#include "usb/descriptors.h"

static dsp_t card;
static dsh_t host;
static uac_t d;
static device_t device;
static unsigned slots;              // 125 us each
static unsigned kind=UAC_LINK;      // or UAC_APP: the same tests with its reports, and mailing()
static unsigned rate;               // chance of 256 that the bus moves on in an operation
static uint32_t rng=1;
static unsigned rnd(unsigned n) { rng=rng*1664525u+1013904223u; return (rng>>8)%n; }

// The last operations, for a run that ends badly.
static struct { char kind; uint32_t a,b; unsigned slot; } trace[48];
static unsigned traced;
static void note(char kind,uint32_t a,uint32_t b)
{
    trace[traced%48].kind=kind; trace[traced%48].a=a; trace[traced%48].b=b; trace[traced++%48].slot=slots;
}
static void show(void)
{
    for (unsigned i=traced>48?traced-48:0;i<traced;i++)
        printf("  %u %c %08x %08x\n",trace[i%48].slot,trace[i%48].kind,(unsigned)trace[i%48].a,(unsigned)trace[i%48].b);
}
static void breathing(const char *where)
{
    if (!card.dead) return;
    show();
    printf("cartridge stopped in %s after %u slots: %s\n",where,slots,card.dead);
    exit(1);
}

// ---- sound: every packet carries its number ----
static uint32_t spoken,heard_last;
static unsigned heard,gaps,silent,resyncs;
static bool joined;                 // the next packet has to follow the last one
static usb_block_t sound;

static void speak(void)
{
    sound.words[0]=++spoken;
    for (unsigned i=1;i<48;i++) sound.words[i]=spoken*2654435761u+i;
}
void pico_receive(const int16_t *pcm)
{
    if (!pcm) { silent++; return; }
    const uint32_t *w=(const uint32_t *)pcm;
    for (unsigned i=1;i<48;i++) assert(w[i]==w[0]*2654435761u+i);
    assert(w[0]>heard_last);
    if (joined && w[0]!=heard_last+1) gaps++;
    joined=true;
    heard_last=w[0];
    heard++;
}
void pico_render(int16_t *pcm) { (void)pcm; abort(); }
void pico_resync(void) { resyncs++; }

// ---- the bus ----
static unsigned waking_for,woken,resumed;
static void get_up(void) { resumed=slots; dsh_wake(&host); }
static void frame(void)
{
    if (card.waking)
    {
        // Only a host that asked for it may be woken. One that resumes by
        // itself in the same moment drives the bus the same way for 20 ms.
        if (!(host.asleep?host.wakes:slots-resumed<8*8))
        {
            show();
            printf("woke a host: asleep %u, asked %u, resumed %u slots ago\n",host.asleep,host.wakes,slots-resumed);
            exit(1);
        }
        if (++waking_for>20 || !host.asleep) { if (host.asleep) { woken++; resumed=slots; } host.asleep=card.waking=false; waking_for=0; }
    }
    if (host.asleep) return;
    if (host.alt) speak();
    dsh_frame(&host,&sound);
}
static void bus(void)
{
    if (!(++slots&7)) frame();
    if (host.asleep) return;
    static unsigned place;
    if ((slots&7)==place) { dsh_remote(&host); if (!host.keys) place=rnd(8); }
    dsh_step(&host);
}

// Accidents happen in the middle of what the DSi does. One place is left
// out: a reset between the last look at the queue and a command to an
// endpoint that the reset closes. Nothing on the DSi can see that coming,
// so the test measures how short this place is instead.
enum { NOTHING, RESET, SLEEP, UNSUPPORTED };
static unsigned accident,fuse,happened,spared;
static bool looked;                 // the queue was empty at the last operation
static unsigned since,window,key_window,looked_at,oldest;
static void happen(void)
{
    note('!',accident,0);
    if (accident==RESET) { dsh_reset(&host); joined=false; resumed=slots; }
    if (accident==SLEEP) { dsh_sleep(&host); joined=card.waking=false; waking_for=0; }
    accident=NOTHING;
    happened++;
}
static bool ready_for(unsigned kind) { return kind!=SLEEP || !host.stage; }

static bool operation(bool delicate)
{
    static unsigned total;
    total++;
    if (rnd(256)<rate) bus();
    if (accident && (!fuse || !--fuse) && ready_for(accident))
    {
        if (delicate) spared++; else happen();
    }
    if (delicate && (!looked || since>window))
    {
        window=looked?since:99;
        if (window>1) show();
    }
    if (delicate && slots-looked_at>oldest) { oldest=slots-looked_at; if (oldest>2) show(); }
    since++;
    return true;
}

// ---- Slot-1 ----
static unsigned countdown;          // this operation fails
static bool reached;                // but the cartridge got it
static bool lands(void) { return !countdown || --countdown; }
static unsigned blocks,most_blocks; // of endpoint 0 between two looks at the queue
static bool writing;

static bool addresses_endpoint(uint32_t c)
{
    unsigned sub=c>>16&255,ep=c>>8&255;
    return (ep&15) && (c>>24==0xe9 || sub==9 || sub==10 || sub==16);
}

bool pico_control(uint32_t c,uint32_t v)
{
    assert(!writing);
    operation(addresses_endpoint(c));
    bool ok=lands();
    note('c',c,v);
    if (ok || reached)
    {
        if (c>>24==0xe8)
        {
            if ((c>>16&255)==16 && (c>>8&255)==0x82 && since-1>key_window)
            {
                if (since>1) show();
                key_window=since-1;
            }
            assert((c>>16&255)!=15 && (c>>16&255)!=11);
            dsp_command(&card,c>>16&255,c>>8&255,c&255,v);
        }
        else { assert(!v); static const usb_block_t none; dsp_write(&card,c>>16&255,c>>8&255,c&1,0,&none); }
    }
    breathing("a command");
    return ok;
}
bool pico_write(uint32_t c,uint32_t n,const usb_block_t *p)
{
    assert(!writing && c>>24==0xe9 && n && n<=512 && !((uintptr_t)p&3));
    unsigned ep=c>>8&255;
    // Only replies, reports and the note. Never sound to the host.
    assert(ep==0x80 || ep==0x82 || ep==UAC_NOTE);
    operation((c&1) && (ep&15));
    if (ep!=UAC_NOTE && ep!=0x80) assert(!(c&1));       // loaded ahead, started apart
    bool ok=lands();
    note('w',c,n);
    if (ok || reached) dsp_write(&card,c>>16&255,ep,c&1,n,p);
    breathing("a write");
    writing=ok;
    return ok;
}
bool pico_finish(void) { assert(writing); writing=false; operation(false); return lands(); }
bool pico_dequeue(uint32_t *e)
{
    assert(!writing);
    operation(false);
    if (!lands()) return false;
    *e=dsp_dequeue(&card);
    note('e',*e,0);
    looked=!dsp_line(&card);
    looked_at=slots;
    blocks=0;
    since=0;
    return true;
}
bool pico_identify(uint32_t *id) { *id=card.dead?0xffffffffu:0xc00000c2u; return true; }
bool pico_read(unsigned ep,unsigned bank,usb_block_t *block)
{
    assert(!writing && !((uintptr_t)block&3) && (ep==1 || !ep || ep==UAC_NOTE));
    if (!ep && ++blocks>most_blocks) most_blocks=blocks;
    operation(false);
    if (!lands()) return false;
    dsp_read(&card,ep,bank,block);
    return true;
}

// ---- a data stage of any size (UAC_TEST_DATA) ----
static uint8_t message[512];
static unsigned message_size,messages;
static bool message_wanted=true;
bool uac_test_data(const uint8_t *bytes,unsigned size)
{
    memcpy(message,bytes,size);
    message_size=size;
    messages++;
    return message_wanted;
}

// ---- messages of the PC application: numbered, and filled from the number ----
static unsigned posted,arrived;
static uint8_t post_byte(unsigned n,unsigned i) { return (uint8_t)((n*2654435761u>>(i&3)*8)+i); }
void pico_mail(const uint8_t *report)
{
    // In order. One that was refused or given up in between is missing.
    unsigned n=report[0]|report[1]<<8|report[2]<<16;
    assert(kind==UAC_APP && n>=arrived && n<posted);
    for (unsigned i=3;i<MAIL_IN;i++) assert(report[i]==post_byte(n,i));
    arrived=n+1;
}
static unsigned mail_post(uint8_t report[64])
{
    unsigned n=posted++;
    report[0]=2; report[1]=(uint8_t)n; report[2]=(uint8_t)(n>>8); report[3]=(uint8_t)(n>>16);
    for (unsigned i=3;i<MAIL_IN;i++) report[1+i]=post_byte(n,i);
    return n;
}

// ---- the main loop of service.c, without the registers ----
static bool idle,wake,failed,rouse,may_fail;
static unsigned away;               // slots the main loop is still busy elsewhere
static void card_irq(void)
{
    if (!dsp_line(&card)) return;
    if (idle)
    {
        bool more;
        idle=false;
        if (!uac_rearm(&d,&more)) failed=true;
        else if (!more || uac_urgent(&d)) idle=true;
        if (!failed && !more) return;
    }
    wake=true;
}
static void step(void)
{
    static unsigned tick;
    bool due=wake,blank=!(++tick&127);
    idle=wake=false;
    if (blank && (!uac_watch(&d))) failed=true;
    bool up=rouse;
    rouse=false;
    bool eager=uac_eager(&d);
    if (eager && !uac_load(&d)) failed=true;
    bool again=due || eager || blank || up;
    for (int n=0;n<4 && again && !failed;n++) if (!uac_event(&d,&again)) failed=true;
    if (up && again) rouse=true;
    else if (up && !failed && !uac_wake(&d)) failed=true;
    if (again) wake=true;
    idle=uac_urgent(&d) && !wake;
    if (eager && uac_eager(&d)) wake=true;
}
static void run(unsigned n)
{
    while (n-- && !failed)
    {
        bus();
        if (accident && (!fuse || !--fuse) && ready_for(accident)) happen();
        card_irq();
        if (away) away--; else step();
        breathing("the bus");
        assert(!card.lost_events);
    }
    assert(!failed || may_fail);
}
static void ms(unsigned n) { run(n*8); }

static unsigned ask(unsigned type,unsigned code,unsigned value,unsigned index,unsigned length,const void *data)
{
    if (host.asleep) return DSH_LATE;       // nobody asks in his sleep
    dsh_ask(&host,type,code,value,index,length,data);
    while (host.stage && !failed) run(1);
    return host.result;
}
static bool get(unsigned type,unsigned code,unsigned value,unsigned index,unsigned length,unsigned actual)
{
    return ask(type,code,value,index,length,NULL)==DSH_OK && host.done==actual;
}
static bool set(unsigned type,unsigned code,unsigned value,unsigned index)
{
    return ask(type,code,value,index,0,NULL)==DSH_OK;
}

// ---- hosts ----
static bool describe(unsigned address)
{
    dsh_reset(&host);
    ms(2);
    if (!get(0x80,6,0x0100,0,64,18)) return false;
    dsh_reset(&host);
    ms(2);
    if (!set(0,5,address,0)) return false;
    if (card.address!=address) return false;
    if (!get(0x80,6,0x0100,0,18,18)) return false;
    const uint8_t *p=host.data;
    assert(p[0]==18 && p[1]==1 && le16(p+2)==0x200 && !p[4] && p[7]==64 && le16(p+8)==0xcafe);
    assert(le16(p+10)==(kind==UAC_APP?0x5d1du:0x5d1cu) && p[14]==1 && p[15]==2 && !p[16] && p[17]==1);
    if (!get(0x80,6,0x0200,0,9,9)) return false;
    unsigned total=le16(host.data+2);
    if (!get(0x80,6,0x0200,0,255,total)) return false;
    device=read_configuration(host.data,total);
    return true;
}
static bool strings(void)
{
    if (!get(0x80,6,0x0300,0,255,4) || !get(0x80,6,0x0302,0x409,255,36)) return false;
    const char *name="DSi Music Speaker";
    for (unsigned i=0;name[i];i++) assert(host.data[2+2*i]==(uint8_t)name[i] && !host.data[3+2*i]);
    if (ask(0x80,6,0x0600,0,10,NULL)!=DSH_REFUSED) return false;        // full speed only
    if (ask(0x80,6,0x03ee,0,18,NULL)!=DSH_REFUSED) return false;        // Microsoft OS string
    return get(0x80,0,0,0,2,2);
}
static unsigned usage[8];
static void read_remote(unsigned size)
{
    host.numbered=kind==UAC_APP;
    if (kind==UAC_LINK) { read_report(host.data,size,usage); return; }
    unsigned bits[2][4];
    read_reports(host.data,size,usage,bits);
    assert(bits[0][1]==8 && bits[1][2]==MAIL_IN*8 && bits[0][3]==MAIL_OUT*8);
    assert(!bits[1][1] && !bits[0][2] && !bits[1][3] && device.keys_size==16);
}
static bool volume_get(unsigned code,int *value)
{
    if (!get(0xa1,code,0x0200,device.unit<<8|device.audio,2,2)) return false;
    *value=(int16_t)le16(host.data);
    return true;
}
static bool volume_set(int value)
{
    uint8_t b[2]={(uint8_t)value,(uint8_t)(value>>8)};
    return ask(0x21,1,0x0200,device.unit<<8|device.audio,2,b)==DSH_OK;
}
static bool mute_set(bool on)
{
    uint8_t b=on;
    return ask(0x21,1,0x0100,device.unit<<8|device.audio,1,&b)==DSH_OK;
}
// Both class drivers, in the order Windows loads them.
static bool drivers(int volume,bool wakes)
{
    if (!set(0,9,1,0)) return false;
    if (!set(0x21,10,0,device.remote)) return false;
    unsigned size=device.report_size;
    if (!get(0x81,6,0x2200,device.remote,size+64,size)) return false;
    read_remote(size);
    host.polls=true;
    if (!set(1,11,0,device.streaming)) return false;
    int low,high,by,now;
    if (!volume_get(0x82,&low) || !volume_get(0x83,&high) || !volume_get(0x84,&by) || !volume_get(0x81,&now)) return false;
    assert(low<high && by>0 && now>=low && now<=high && !((high-low)%by));
    if (!get(0xa1,0x81,0x0100,device.unit<<8|device.audio,1,1)) return false;
    if (!mute_set(false) || !volume_set(volume)) return false;
    return !wakes || set(0,3,1,0);
}
static bool windows(int volume,bool wakes) { return describe(5+rnd(100)) && strings() && drivers(volume,wakes); }
// snd-usb-audio and usbhid: other order, other lengths, no idle rate.
static bool gnu(int volume)
{
    dsh_reset(&host);
    ms(2);
    if (!get(0x80,6,0x0100,0,64,18) || !set(0,5,9,0) || !get(0x80,6,0x0100,0,18,18) ||
        !get(0x80,6,0x0200,0,9,9)) return false;
    unsigned total=le16(host.data+2);
    if (!get(0x80,6,0x0200,0,total,total)) return false;
    device=read_configuration(host.data,total);
    int now;
    if (!set(0,9,1,0) || !set(1,11,0,device.streaming) || !volume_get(0x81,&now) || !volume_set(volume) ||
        !volume_get(0x81,&now) || now!=volume) return false;
    unsigned size=device.report_size;
    ask(0x21,10,0,device.remote,0,NULL);
    if (!get(0x81,6,0x2200,device.remote,size,size)) return false;
    read_remote(size);
    host.polls=true;
    return true;
}
static bool play(bool on) { joined=false; return set(1,11,on,device.streaming); }

static void begin(void)
{
    failed=idle=wake=rouse=false;
    away=0;
    unsigned inits=card.inits;
    assert(uac_start(&d,kind) && d.speaker && d.link && !card.dead && card.pull);
    assert(card.inits==1 && inits<=1);
    dsh_forget(&host);
}
// drain() and finish() of service.c. True when the release was read.
static bool end(void)
{
    bool clean=true;
    idle=false;
    for (unsigned n=0;uac_settle(&d);n++)
    {
        if (n==12*16*8) { clean=false; break; }
        bus();
        bool more=true;
        for (int i=0;i<4 && (more || uac_eager(&d)) && uac_settle(&d);i++) assert(uac_event(&d,&more));
    }
    accident=NOTHING;
    assert(uac_stop(&d) && !card.pull && !card.irq && !dsp_line(&card) && d.link);
    dsh_forget(&host);
    assert(uac_probe());
    return clean;
}

static void healthy(void)
{
    assert(!card.dead && !card.lost_events && !card.wrong_toggle && !host.dropped && !host.strange);
}
// Whatever happened: the keys are up, on both sides, and nothing is owed.
static void released(void)
{
    ms(170);        // eight waiting presses take 8 x 16 ms
    if (host.keys || d.down || d.sent || d.count || d.staged || d.letter || uac_eager(&d))
    {
        printf("after %u slots: host keys %u, down %u, sent %u, waiting %u+%u, halted %u, configured %u/%u\n",
               slots,host.keys,d.down,d.sent,d.count,d.staged,d.halted,host.configuration,d.cfg);
        exit(1);
    }
    healthy();
}
static void tap(unsigned keys) { uac_press(&d,keys); }

// ---------------------------------------------------------------- tests

static void enumeration(void)
{
    begin();
    assert(windows(-2560,true));
    assert(device.total==135 && device.interfaces==3 && device.attributes==0xa0 && device.power==100);
    assert(device.audio==0 && device.streaming==1 && device.remote==2);
    assert(device.sound==1 && device.sound_size==USB_PACKET && device.keys==0x82 && device.keys_every==8);
    assert(device.mute && device.volume && device.rate==48000 && device.bits==16 && device.unit==3);
    static const unsigned order[6]={0xb5,0xb6,0xcd,0xe9,0xea,0xe2};
    for (int i=0;i<6;i++) assert(usage[i]==order[i]);
    assert(d.volume==-2560 && d.volume_set && !d.mute && d.mute_set && d.wakeable && d.life==1);
    // What the first reading of the volume says before a host sets one.
    assert(end());
    begin();
    int now;
    assert(describe(3) && set(0,9,1,0) && volume_get(0x81,&now) && now==USB_DB_START && !d.volume_set);
    assert(end());
    begin();
    assert(gnu(-1024) && d.volume==-1024);
    // Nothing else is there.
    const struct { uint8_t type,code; uint16_t value,index,length; } no[]={
        {0x81,6,0x2300,2,64},{0x81,6,0x2200,1,64},{0x81,6,0x2200,2,0},{0x21,10,0x0400,2,0},{0x21,9,0x0200,2,1},
        {0xa1,1,0x0200,2,1},{0xa1,3,0,2,1},{0x21,11,0,2,0},{1,11,1,2,0},{1,11,0,3,0},{1,11,2,1,0},{0x21,1,0x0100,0x0300,2},
        {0x21,1,0x0200,0x0300,1},{0x21,1,0x0201,0x0300,2},{0x21,1,0x0300,0x0300,1},{0x21,1,0x0200,0x0200,2},
        {0x21,1,0x0200,0x0301,2},{0x21,2,0x0200,0x0300,2},{0xa1,0x85,0x0200,0x0300,2},{0xa1,0x81,0x0200,0x0300,1},
        {0xa1,0x81,0x0300,0x0300,1},{0x22,1,0x0100,0x01,3},{0xa2,0x81,0x0100,0x01,3},{0,3,2,0,0},{0,1,1,1,0},
        {2,3,0,0x81,0},{2,1,0,0x01,0},{0x82,0,0,0x81,2},{0,9,2,0,0},{0x40,1,0,0,8},{0x41,0x7f,1,1,1},{0x41,0x7f,513,0,513},
        {0x41,0x7f,64,0,63},
        // The report of the application: only this number, place and size.
        {0x21,9,0x0202,2,63},{0x21,9,0x0202,2,65},{0x21,9,0x0202,2,1},{0x21,9,0x0202,2,0},{0x21,9,0x0202,2,512},
        {0x21,9,0x0202,2,1024},{0x21,9,0x0202,1,64},{0x21,9,0x0202,0,64},{0x21,9,0x0201,2,64},{0x21,9,0x0203,2,64},
        {0x21,9,0x0302,2,64},{0x21,9,0x0102,2,64},{0x22,9,0x0202,2,64},{0x41,9,0x0202,2,64},{0xa1,9,0x0202,2,64},
        {0xa1,1,0x0202,2,64},{0xa1,1,0x0302,2,16},{0xa1,1,kind==UAC_APP?0x0100:0x0101,2,2},{0xa1,1,kind==UAC_APP?0x0104:0x0103,2,16},
        {0x21,9,kind==UAC_APP?0x0200:0x0202,2,64}
    };
    unsigned before=d.rejected,n=sizeof(no)/sizeof(*no);
    static uint8_t zeros[1024];
    zeros[0]=2;         // nothing is wrong with the reports themselves
    for (unsigned i=0;i<n;i++)
        assert(ask(no[i].type,no[i].code,no[i].value,no[i].index,no[i].length,zeros)==DSH_REFUSED);
    assert(d.rejected==before+n && d.volume==-1024 && !d.mute && d.cfg==1 && !messages);
    // And these answer as the tables say.
    assert(get(0x81,6,0x2100,2,9,9) && host.data[1]==0x21 && le16(host.data+7)==device.report_size);
    assert(get(0x81,0,0,2,2,2) && !le16(host.data) && get(0x81,10,0,2,1,1) && !host.data[0]);
    assert(get(0xa1,2,0,2,1,1) && !host.data[0] && (kind==UAC_APP ||
           (get(0xa1,1,0x0100,2,8,1) && !host.data[0])));
    assert(get(0x82,0,0,0x82,2,2) && !le16(host.data));
    assert(get(0x80,0,0,0,2,2) && !le16(host.data) && set(0,3,1,0));
    assert(get(0x80,0,0,0,2,2) && le16(host.data)==2 && set(0,1,1,0) && !d.wakeable);
    // The range is kept, also for the special value for silence.
    assert(volume_set(-32768) && d.volume==USB_DB_MIN && volume_set(5000) && d.volume==USB_DB_MAX);
    assert(volume_get(0x81,&now) && now==USB_DB_MAX && mute_set(true) && d.mute && mute_set(false) && !d.mute);
    released();
    assert(end());
}

// Endpoint 0 takes any amount up to its block, a packet at a time.
static void data_stage(void)
{
    static uint8_t text[512];
    begin();
    assert(windows(-2560,false) && play(true));
    ms(5);
    static const unsigned sizes[]={1,2,63,64,65,127,128,129,200,448,511,512};
    for (unsigned round=0;round<40;round++)
        for (unsigned i=0;i<sizeof(sizes)/sizeof(*sizes);i++)
        {
            unsigned size=round<2?sizes[i]:1+rnd(512),had=messages;
            for (unsigned n=0;n<size;n++) text[n]=(uint8_t)rnd(256);
            rate=round&1?80:0;
            assert(ask(0x41,0x7f,size,0,size,text)==DSH_OK);
            assert(messages==had+1 && message_size==size && !memcmp(message,text,size));
        }
    // Refused after it has arrived.
    message_wanted=false;
    assert(ask(0x41,0x7f,100,0,100,text)==DSH_REFUSED);
    message_wanted=true;
    // Given up in the middle, in favour of another request.
    for (unsigned stop=1;stop<9;stop++)
    {
        unsigned had=messages;
        dsh_ask(&host,0x41,0x7f,300,0,300,text);
        while (host.done<stop*32 && host.stage) run(1);
        assert(volume_set(-256*(int)stop) && d.volume==-256*(int)stop && messages==had);
        assert(get(0x80,6,0x0100,0,18,18));
    }
    // A short packet where a full one was announced.
    dsh_ask(&host,0x41,0x7f,100,0,100,text);
    while (host.stage==DSH_SETUP) run(1);
    host.length=70;
    while (host.stage) run(1);
    assert(host.result==DSH_REFUSED);
    rate=0;
    assert(!gaps && !host.missed && get(0x80,8,0,0,1,1) && host.data[0]==1);
    released();
    assert(end());
}

static bool post_mail(void)
{
    uint8_t report[64];
    mail_post(report);
    return ask(0x21,9,0x0202,2,64,report)==DSH_OK;
}
static unsigned letter_number(unsigned i) { const uint8_t *p=host.letter[i%64]; return p[1]|p[2]<<8; }
static void letter_write(uint8_t letter[MAIL_OUT],unsigned n)
{
    for (unsigned i=0;i<MAIL_OUT;i++) letter[i]=post_byte(n,i);
    letter[0]=(uint8_t)n; letter[1]=(uint8_t)(n>>8);
}

// Messages in both directions, with the sound, the remote and mistakes.
static void mailing(void)
{
    uint8_t report[64],letter[MAIL_OUT];
    begin();
    // Nobody there yet.
    letter_write(letter,0);
    assert(!uac_say(&d,letter) && !uac_eager(&d));
    assert(windows(-2560,false));
    assert(get(0xa1,1,0x0101,2,2,2) && host.data[0]==1 && !host.data[1]);
    assert(get(0xa1,1,0x0103,2,16,16) && host.data[0]==3 && !host.data[1]);
    // The number in front of the data has to be the one of the request.
    unsigned had=arrived;
    for (unsigned wrong=0;wrong<256;wrong+=wrong==1?2:1)
    {
        mail_post(report);
        report[0]=(uint8_t)wrong;
        assert(ask(0x21,9,0x0202,2,64,report)==DSH_REFUSED);
    }
    assert(arrived==had && play(true));
    ms(5);
    // As fast as the bus allows, then one every 4 ms, always with the sound.
    unsigned missed=host.missed,wrong=gaps,sound_before=heard;
    had=posted;
    for (unsigned i=0;i<4000;i++)
    {
        rate=i%3?0:80;
        if (!rnd(16)) tap(1u<<rnd(6));
        if (rnd(10)==0) away=rnd(40);
        assert(post_mail() && arrived==posted);
        if (i&1) ms(4);
    }
    rate=0;
    assert(posted==had+4000 && most_blocks==1);
    released();
    // The other way: in order, whole, each once, and the keys in between.
    unsigned before=host.letters,number=0,presses=0,said=0;
    for (unsigned i=0;i<6000 && said<400;i++)
    {
        letter_write(letter,said+1);
        if (uac_say(&d,letter)) said++;
        if (!rnd(12)) { tap(USB_KEY_NEXT); presses++; }
        ms(1+rnd(20));
        if (!rnd(20)) assert(post_mail());
        for (;before+number<host.letters;number++)
        {
            assert(letter_number(before+number)==number+1);
            letter_write(letter,number+1);
            assert(!memcmp(host.letter[(before+number)%64]+1,letter,MAIL_OUT));
        }
    }
    released();
    assert(host.letters==before+400 && said==400 && host.longest_hold<=24);
    assert(get(0xa1,1,0x0103,2,16,16) && host.data[0]==3 && (host.data[1]|host.data[2]<<8)==400);
    if (host.missed!=missed || gaps!=wrong) printf("lost %u, %u; heard %u\n",host.missed-missed,gaps-wrong,heard-sound_before);
    assert(host.missed==missed && gaps==wrong && heard>sound_before+4000);
    // A stall takes one back: it goes again, so it may arrive twice, never not.
    for (unsigned i=0;i<200;i++)
    {
        unsigned count=host.letters;
        letter_write(letter,1000+i);
        assert(uac_say(&d,letter));
        run(rnd(140));
        assert(set(2,3,0,0x82));
        run(rnd(40));
        assert(set(2,1,0,0x82));
        released();
        unsigned more=host.letters-count;
        assert(more>=1 && more<=2 && letter_number(host.letters-1)==1000+i && letter_number(count)==1000+i);
    }
    // Asleep or gone, nothing is kept.
    joined=false;
    letter_write(letter,2000);
    assert(uac_say(&d,letter));
    dsh_sleep(&host);
    ms(4);
    assert(!uac_say(&d,letter));
    get_up();
    released();
    unsigned armed=card.armed_keys;
    ms(300);
    assert(card.armed_keys==armed);
    // Given up in the middle, for a reset and for another request.
    for (unsigned i=0;i<60;i++)
    {
        mail_post(report);
        dsh_ask(&host,0x21,9,0x0202,2,64,report);
        run(1+rnd(12));
        if (i&1) { joined=false; assert(windows(-1024,false) && play(true)); }
        else assert(volume_set(-256*(int)(i%50)));
        assert(post_mail() && arrived==posted);
    }
    released();
    printf("linked mail: %u from the PC, %u to it, one block of endpoint 0 at most behind a look at the queue\n",arrived,host.letters);
    // The end does not wait for a message.
    letter_write(letter,3000);
    assert(uac_say(&d,letter));
    assert(end());
}

static void remote(void)
{
    begin();
    assert(windows(-2560,false));
    // The sound of the host rests: the remote works all the same.
    host.presses[0]=host.releases=host.reports=0;
    for (unsigned i=0;i<6;i++)
    {
        unsigned had=host.presses[i];
        tap(1u<<i);
        ms(30);
        assert(host.presses[i]==had+1 && !host.keys);
    }
    assert(host.releases==6 && host.reports==12);
    // Without a key nothing is ever armed.
    unsigned armed=card.armed_keys;
    ms(500);
    assert(card.armed_keys==armed);
    // Faster than the host asks: each one arrives, in order, and released.
    assert(play(true));
    unsigned had=host.presses[4],up=host.releases;
    for (int i=0;i<8;i++) tap(USB_KEY_SOFTER);
    tap(USB_KEY_SOFTER);            // the queue holds eight, and says so by dropping
    ms(8*16+20);
    assert(host.presses[4]==had+8 && host.releases==up+8);
    tap(0); tap(0x40); tap(0x80);   // not keys
    released();
    // Pause and play a thousand times with a key on its way.
    unsigned total=host.presses[2],sent=0;
    for (unsigned i=0;i<1000;i++)
    {
        if (!(i&15)) { tap(USB_KEY_PLAY); sent++; }
        run(rnd(40));
        assert(play(i&1));
    }
    released();
    assert(host.presses[2]==total+sent);
    assert(card.most_memory<=DSP_FIRST+192+64);
    // Both sides of a stopped endpoint.
    for (unsigned i=0;i<200;i++)
    {
        tap(USB_KEY_NEXT);
        run(rnd(200));
        assert(set(2,3,0,0x82));
        assert(get(0x82,0,0,0x82,2,2) && le16(host.data)==1);
        tap(USB_KEY_PREV);
        run(rnd(200));
        assert(set(2,1,0,0x82));
        assert(get(0x82,0,0,0x82,2,2) && !le16(host.data));
        if (rnd(2)) assert(set(1,11,0,2));      // toggles start over here as well
        // A press that a stall took back may be gone, a release never is.
        released();
    }
    unsigned reached_before=host.presses[2];
    tap(USB_KEY_PLAY);
    released();
    assert(host.presses[2]==reached_before+1);
    // The end waits for the release that is still on its way.
    tap(USB_KEY_PLAY);
    run(3);
    assert(d.down && end() && !host.keys);
    // A host that stopped asking does not hold the end up for long.
    begin();
    assert(windows(-2560,false));
    host.polls=false;
    tap(USB_KEY_PLAY);
    ms(20);
    assert(d.sent && !end());
}

static void streaming(void)
{
    begin();
    assert(windows(-2560,false) && play(true));
    unsigned had=heard,missed=host.missed,wrong=gaps,presses=host.presses[0]+host.presses[1]+host.presses[2];
    host.longest_hold=0;
    key_window=0;
    for (unsigned i=0;i<300;i++)
    {
        rate=rnd(3)?0:100;
        tap(1u<<rnd(3));
        // Storage takes the main loop away for up to 5 ms: only the card
        // interrupt answers, and it only knows about the sound.
        if (rnd(4)==0) away=rnd(40);
        ms(200);
    }
    rate=0;
    released();
    assert(host.missed==missed && gaps==wrong && heard>had+60000);
    assert(host.presses[0]+host.presses[1]+host.presses[2]==presses+300 && host.longest_hold<=24);
    // Between the look at the queue and the start of a report: nothing.
    assert(key_window==0);
    printf("linked stream: %u packets, none missed, 300 presses, held %u ms at most\n",heard-had,host.longest_hold);
    assert(end());
}

static void sleeping(void)
{
    begin();
    assert(windows(-2560,true) && play(true));
    ms(20);
    // Every phase of a press.
    for (unsigned i=0;i<400;i++)
    {
        tap(USB_KEY_NEXT);
        run(i/2);
        joined=false;
        dsh_sleep(&host);
        ms(4);
        assert(d.suspended && !d.count && !d.staged);
        unsigned armed=card.armed_keys;
        tap(USB_KEY_PLAY);                  // not kept for later
        ms(20);
        assert(card.armed_keys==armed && !d.count && uac_settle(&d)==false);
        get_up();
        released();
        assert(!d.suspended);
    }
    unsigned played=host.presses[2];
    // From this side: with the frame number of before the sleep still
    // latched, and without it.
    for (unsigned i=0;i<50;i++)
    {
        joined=false;
        dsh_sleep(&host);
        ms(30);
        if (i&1) card.frame_seen=false;
        unsigned events=card.frame_events;
        rouse=true;
        ms(5);
        assert(card.waking && d.suspended);
        ms(60);
        assert(!host.asleep && !d.suspended && !card.frame_int && !d.waking);
        assert(card.frame_events-events<=3);
        tap(USB_KEY_PLAY);
        released();
    }
    assert(woken==50 && host.presses[2]==played+50);
    // Not asked for: nothing is sent.
    assert(set(0,1,1,0));
    dsh_sleep(&host);
    ms(10);
    rouse=true;
    ms(50);
    assert(!card.waking && !card.frame_int && d.suspended && woken==50);
    // A host that sleeps on although it was called, then wakes by itself.
    get_up();
    assert(set(0,3,1,0));
    dsh_sleep(&host);
    ms(5);
    rouse=true;
    ms(5);
    get_up();
    card.waking=false;
    waking_for=0;
    ms(10);
    assert(!d.suspended && !d.waking && !card.frame_int);
    // Ending while it sleeps, and with the call still open.
    dsh_sleep(&host);
    ms(5);
    rouse=true;
    ms(2);
    card.waking=false;
    waking_for=0;
    assert(end() && !card.frame_int);
}

// Every single Slot-1 operation can time out, with or without the command
// having reached the cartridge. The session ends, and nothing else does.
static void failures(void)
{
    unsigned cases=0;
    may_fail=true;
    for (unsigned scene=0;scene<(kind==UAC_APP?10:8);scene++)
        for (unsigned nth=1;nth<200;nth++)
        {
            bool over=false;
            for (int r=0;r<2;r++)
            {
                begin();
                assert(windows(-2560,true) && play(true));
                ms(3);
                if (scene==3) { dsh_sleep(&host); ms(4); }
                reached=r;
                countdown=nth;
                switch (scene)
                {
                case 0: tap(USB_KEY_PLAY); ms(40); break;
                case 1: volume_set(-512); break;
                case 2: play(false); play(true); break;
                case 3: rouse=true; ms(40); break;
                case 4: set(2,3,0,0x82); set(2,1,0,0x82); break;
                case 5: drivers(-1024,true); break;
                case 6: ask(0x41,0x7f,200,0,200,message); break;
                case 7: get(0x81,6,0x2200,device.remote,64,device.report_size<64?device.report_size:64); break;
                case 8: post_mail(); break;
                case 9: { uint8_t letter[MAIL_OUT]; letter_write(letter,7); uac_say(&d,letter); ms(40); break; }
                }
                over=countdown!=0;
                countdown=0;
                reached=false;
                assert(failed==!over);
                writing=false;
                accident=NOTHING;
                card.waking=false;
                waking_for=0;
                assert(uac_stop(&d) && !card.pull && !card.irq && !card.frame_int);
                dsh_forget(&host);
                cases++;
            }
            if (over) break;
        }
    may_fail=false;
    failed=false;
    healthy();
    printf("linked faults: %u timeouts, each ended in a clean detach\n",cases);
}

// Everything at once, with a fixed seed.
static unsigned sequences,pressed,ends;
static bool again(void)
{
    // A host starts over after each reset until it gets through.
    for (int n=0;n<50;n++)
    {
        if (host.asleep) get_up();
        if (windows(-256*(int)rnd(60),rnd(2))) return true;
        ms(5);
    }
    return false;
}
static void storm(unsigned count)
{
    begin();
    assert(again());
    for (sequences=0;sequences<count;sequences++)
    {
        rate=rnd(3)*60;
        unsigned length=1+rnd(12);
        for (unsigned n=0;n<length;n++)
        {
            if (!accident && !rnd(6)) { accident=1+rnd(2); fuse=1+rnd(400); }
            if (!rnd(9)) away=rnd(48);
            for (unsigned k=rnd(4);k;k--) { tap(1u<<rnd(6)); pressed++; }
            if (kind==UAC_APP)
            {
                uint8_t letter[MAIL_OUT];
                letter_write(letter,sequences);
                if (!rnd(3)) uac_say(&d,letter);
                for (unsigned k=rnd(4);k;k--) if (!host.asleep) post_mail();
            }
            switch (rnd(12))
            {
            case 0: case 1: play(true); break;
            case 2: play(false); break;
            case 3: { int v=-16*(int)rnd(960); if (volume_set(v)) assert(d.volume==v); break; }
            case 4: { bool on=rnd(2); if (mute_set(on)) assert(d.mute==on); break; }
            case 5: { unsigned size=1+rnd(512); ask(0x41,0x7f,size,0,size,message); break; }
            case 6: set(2,rnd(2)?3:1,0,0x82); break;
            case 7: if (host.asleep) rouse=true; else set(0,rnd(2)?3:1,1,0); break;
            case 8: if (!host.stage) { joined=false; dsh_sleep(&host); } break;
            case 9: if (host.asleep) { if (!card.waking) get_up(); } else get(0x80,6,0x0200,0,255,135); break;
            case 10: set(0,9,rnd(4)!=0,0); host.polls=host.configuration!=0; break;
            case 11: accident=RESET; fuse=1+rnd(60); break;
            }
            run(rnd(120));
            if (host.asleep && !card.waking && rnd(2)) get_up();
            if (!host.asleep && !host.configuration) assert(again());
        }
        accident=NOTHING;
        bool closing=rnd(3)==0;
        if (closing)
        {
            // Released, or gone from the bus: the keys are up either way.
            if (end()) ends++;
            begin();
            assert(again());
        }
        card.waking=false;
        waking_for=0;
        if (host.asleep) get_up();
        if (!host.configuration) assert(again());
        assert(set(2,1,0,0x82));
        released();
        assert(!accident && host.configuration==1 && d.cfg==1);
        // And it still plays, remotes and obeys.
        unsigned had=host.presses[2];
        rate=0;
        away=0;
        assert(play(false) && play(true));
        ms(4);
        unsigned missed=host.missed,wrong=gaps,got=heard;
        tap(USB_KEY_PLAY);
        ms(40);
        assert(host.presses[2]==had+1 && !host.keys && host.missed==missed && gaps==wrong && heard>=got+38);
        assert(volume_set(-512) && d.volume==-512);
    }
    assert(end());
    healthy();
    assert(card.inits==1 && card.most_memory<=DSP_FIRST+192+64);
}

// A number as argument changes the seed, for longer hunts.
int main(int argc,char **argv)
{
    setvbuf(stdout,NULL,_IOLBF,0);
    dsh_init(&host,&card);
    rng=argc>1?(uint32_t)strtoul(argv[1],NULL,0):20261223;
    if (argc>2) kind=UAC_APP;
    enumeration();
    if (kind==UAC_APP) mailing();
    data_stage();
    remote();
    streaming();
    sleeping();
    failures();
    storm(3000);
    // Coming back is what a fourth start would be refused for.
    assert(card.inits==1);
    // No step on an endpoint waits behind another command; only the second
    // half of a cleared stall does.
    if (key_window || window!=1 || oldest>2 || happened<1000 || ends<500)
    {
        printf("too late behind the last look: remote %u, any %u commands, %u slots\n",key_window,window,oldest);
        return 1;
    }
    assert(most_blocks==1);
    printf("USB LINK PASS%s: strict descriptors, %u control requests, %u key reports, %u packets heard; "
           "%u random sequences, %u presses, %u accidents, %u sessions ended, 0 keys left down, "
           "reset window %u commands\n",kind==UAC_APP?" with messages":"",host.requests,host.reports,heard,sequences,pressed,happened,ends,window);
    return 0;
}
