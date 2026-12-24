#include "uac.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uac_t d;
static uint32_t events[16], command[12], arg[12], count,length, read_pos, available;
static unsigned failure, operations;
static usb_block_t control,banks[2];
static int busy, active_bank=-1, rendered, inflight;
static unsigned ctrls, packets, filled;
// The cartridge's own answers. A stopped one leaves the bus floating.
#define CARD 0xc00000c2u
static bool silent;
static usb_block_t note;
static unsigned garbled;
static bool ok(void) { return ++operations!=failure; }

static void trace(uint32_t c,uint32_t a)
{
    assert(!busy && count<12);
    assert((c>>24)==0xe8 || (c>>24)==0xe9);
    command[count]=c;
    arg[count++]=a;
}

bool pico_control(uint32_t c,uint32_t v)
{
    trace(c,v);
    assert((c>>16)!=0xe80f);             // DEINIT stops the firmware
    if (c==0xe8108100 || c==0xe8108101)
    {
        assert(v==192);
        active_bank=c&1;
        inflight=banks[active_bank].pcm[0];
    }
    else if (c==0xe80d8101) { assert(v==192); active_bank=-1; }
    else if (c==0xe8080000) active_bank=-1;
    else { assert(v==0 && ((c>>24)==0xe8 || c==0xe9008001)); }
    return ok();
}

bool pico_write(uint32_t c,uint32_t n,const usb_block_t *p)
{
    trace(c,n);
    assert(n && n<=512 && !((uintptr_t)p&3));
    // Only the rest of the same reply may follow a full packet.
    for (int i=c==0xe9008001 && n==64?100:n;i<512;i++) assert(!p->bytes[i]);
    if (c==0xe9008001)
    {
        // The firmware sends one packet per transfer and drops the rest.
        assert(n<=64 && filled+n<=sizeof(control));
        length=n;
        memcpy(control.bytes+filled,p->bytes,n);
        filled+=n;
        ctrls++;
    }
    else if (c==0xe9010f00)
    {
        assert(n==512);
        note=*p;
    }
    else
    {
        assert(c==0xe9008101 || c==0xe9008100 || c==0xe9018100);
        int bank=(c>>16)&1;
        assert(n==192 && active_bank!=bank);
        banks[bank]=*p;
        if (c&1) { active_bank=bank; inflight=p->pcm[0]; }
        packets++;
    }
    if (!ok()) return false;
    busy=1;
    return true;
}

bool pico_finish(void)
{
    assert(busy);
    busy=0;
    return ok();
}

bool pico_dequeue(uint32_t *event)
{
    assert(!busy && read_pos<available);
    *event=events[read_pos++];
    if (*event&(1u<<30)) { filled=0; memset(&control,0,sizeof(control)); }
    return ok();
}

bool pico_identify(uint32_t *id) { *id=silent?0xffffffffu:CARD; return true; }
bool pico_read(unsigned ep,unsigned bank,usb_block_t *block)
{
    assert(!busy && ep==UAC_NOTE && bank==1);
    if (silent || garbled) memset(block,255,sizeof(*block)); else *block=note;
    if (garbled) garbled--;
    return true;
}
void pico_mail(const uint8_t *report) { (void)report; abort(); }
void pico_receive(const int16_t *pcm) { (void)pcm; abort(); }
void pico_resync(void) { rendered=0; }

void pico_render(int16_t *out)
{
    assert(busy);    // work overlaps the cartridge upload
    rendered++;
    for (int i=0;i<48;i++) {out[i*2]=rendered;out[i*2+1]=-rendered;}
}

static void event(uint32_t first)
{
    bool more=false;
    available=1;
    events[0]=first|0x80000000;
    count=read_pos=0;
    assert(uac_event(&d,&more) && !more && read_pos==available);
}

static void setup(unsigned type,unsigned request,unsigned value,unsigned index,unsigned size)
{
    bool more=true;
    available=2;
    count=read_pos=0;
    events[0]=0x40000000|((type&128u)<<22)|((size&8191)<<16)|index;
    events[1]=0x80000000|((type&127u)<<24)|(request<<16)|value;
    assert(uac_event(&d,&more) && !more && read_pos==available);
}

static void complete(unsigned ep,unsigned bytes) { event(0x30000000|(bytes<<8)|ep); }

static void get(unsigned type,unsigned request,unsigned value,unsigned index,unsigned size,unsigned actual)
{
    setup(type,request,value,index,size);
    for (unsigned left=actual,n;left;left-=n)
    {
        n=left<64?left:64;
        assert(count==1 && command[0]==0xe9008001 && length==n);
        complete(128,n);
    }
    assert(filled==actual);
    assert(count==1 && command[0]==0xe8100000);
    complete(0,0);
    assert(count==0);
}

static void descriptor_test(void)
{
    event(1);
    get(128,6,256,0,8,8);
    assert(control.bytes[0]==18 && control.bytes[7]==64);
    setup(0,5,37,0,0);
    assert(count==1 && command[0]==0xe8020000);
    complete(128,0);
    assert(count==1 && command[0]==0xe80c2500);
    get(128,6,256,0,18,18);
    assert(control.bytes[17]==1);
    get(128,6,0x300,0,255,4);
    get(128,6,0x301,0x409,255,20);
    get(128,6,0x302,0x409,255,48);
    get(128,6,512,0,9,9);
    get(128,6,512,0,255,100);
    const uint8_t *p=control.bytes;
    assert(p[2]==100 && !p[3] && p[4]==2 && p[5]==1);
    unsigned n=0,seen=0;
    while (n<100)
    {
        assert(p[n]>=2 && n+p[n]<=100);
        if (p[n+1]==5)
        {
            assert(p[n+2]==0x81 && p[n+3]==0x0d && p[n+4]==192 && !p[n+5] && p[n+6]==1);
            seen++;
        }
        if (p[n+1]==0x24 && p[n+2]==2 && p[n]==11)
        {
            assert(p[n+4]==2 && p[n+5]==2 && p[n+6]==16 && p[n+7]==1 &&
                   (p[n+8]+256*p[n+9]+65536*p[n+10])==48000);
            seen++;
        }
        n+=p[n];
    }
    assert(seen==2 && n==100);
    setup(1,11,1,1,0);
    assert(count==2 && command[0]==0xe8090000 && command[1]==0xe8098000 && !d.alt);
}

static void enumerate(void)
{
    event(1);
    active_bank=-1;
    setup(0,9,1,0,0);
    assert(d.cfg && !d.alt && count==1 && command[0]==0xe9008001);
    complete(128,0);
    get(128,8,0,0,1,1);
    assert(control.bytes[0]==1);
    get(129,10,0,1,1,1);
    assert(control.bytes[0]==0);
    setup(1,11,1,1,0);
    assert(d.alt && d.pending && command[0]==0xe80d8101 && count==4);
    complete(128,0);
    get(129,10,0,1,1,1);
    assert(control.bytes[0]==1);
}

static void burst(const uint32_t *list,unsigned n);

static void service_test(void)
{
    enumerate();
    for (unsigned n=0;n<12000;n++)
    {
        assert(active_bank==(int)(n%2) && inflight==(n<2?0:(int)n-1));
        for (int i=0;i<48;i++)
            assert(banks[active_bank].pcm[2*i]==inflight && banks[active_bank].pcm[2*i+1]==-inflight);
        complete(129,192);
        assert(count==2 && d.packets==n+1 && d.short_packets==0);
    }
    event(3);
    complete(129,0);
    assert(d.suspended && !d.pending && !count && d.short_packets==1);
    event(4);
    assert(!d.suspended && d.pending && count==2);
    // A resume that only announces a bus reset arms nothing: the firmware
    // already dropped the endpoint.
    event(3);
    complete(129,0);
    burst((uint32_t[]){4,1},2);
    assert(!count && !d.cfg && !d.alt && !d.pending && !d.suspended);
    enumerate();
    setup(1,11,0,1,0);
    assert(!d.alt && !d.pending && command[0]==0xe8080000);
    complete(129,192);
    assert(count==0);
    setup(1,11,1,1,0);
    assert(d.alt);
    event(2);
    assert(!d.cfg && !d.alt && !d.pending);
    enumerate();
    setup(0,9,0,0,0);
    assert(!d.cfg && !d.alt);
}

// Several queued events, in bus order, drained the way the main loop does.
static void burst(const uint32_t *list,unsigned n)
{
    bool more=true;
    assert(n && n<=16);
    memcpy(events,list,n*sizeof(*list));
    events[n-1]|=0x80000000;
    available=n;
    count=read_pos=0;
    while (more) assert(uac_event(&d,&more));
    assert(read_pos==available);
}

#define SETUP_WORDS(type,request,value,index,size) \
    0x40000000u|(((type)&128u)<<22)|(((size)&8191u)<<16)|(index), \
    (((type)&127u)<<24)|((request)<<16)|(value)
enum { RESET=1, SUSPEND=3, EP0_DONE=0x30000080 };

static bool irq(uint32_t word,bool *more)
{
    available=1;
    events[0]=word;
    count=read_pos=0;
    return uac_rearm(&d,more);
}

static void watches(unsigned n)
{
    count=0;
    while (n--) assert(uac_watch(&d));
}

// Early resets, abandoned transfers and a late address commit are what a
// host reports as "device descriptor request failed".
static void enumeration_test(void)
{
    bool more;
    assert(uac_start(&d,false) && d.inited);
    unsigned before=ctrls;
    // Windows reads 64 descriptor bytes, resets again and assigns an
    // address. All of that can be queued before the main loop gets to run.
    burst((uint32_t[]){RESET,SETUP_WORDS(128,6,256,0,64),RESET,SETUP_WORDS(0,5,9,0,0)},6);
    assert(ctrls==before && count==1 && command[0]==0xe8020000 && d.host==2 && d.address==9);
    // The status packet is answered from the card IRQ, without the main loop.
    assert(uac_urgent(&d));
    more=true;
    assert(irq(0x80000000u|EP0_DONE,&more) && !more && read_pos==1);
    assert(count==1 && command[0]==0xe80c0900 && !d.buffered && !uac_urgent(&d));
    // An abandoned request is replaced, never answered late.
    burst((uint32_t[]){SETUP_WORDS(128,6,256,0,8),SETUP_WORDS(128,6,256,0,18)},4);
    assert(ctrls==before+1 && count==1 && command[0]==0xe9008001 && length==18);
    // Its completion arrives ahead of a newer request: the firmware dropped
    // that transfer, so its status stage must not be armed either.
    burst((uint32_t[]){EP0_DONE|(18<<8),SETUP_WORDS(128,6,512,0,9)},3);
    assert(count==1 && command[0]==0xe9008001 && length==9);
    burst((uint32_t[]){SETUP_WORDS(128,6,512,0,9),EP0_DONE|(9<<8),SETUP_WORDS(128,6,512,0,100)},5);
    assert(count==1 && command[0]==0xe9008001 && length==64 && ctrls==before+3);
    complete(128,64);
    assert(count==1 && command[0]==0xe9008001 && length==36 && ctrls==before+4);
    complete(128,36);
    assert(count==1 && command[0]==0xe8100000 && filled==100);
    complete(0,0);
    // Another request between the two packets: the rest is never sent.
    setup(128,6,512,0,100);
    burst((uint32_t[]){EP0_DONE|(64<<8),SETUP_WORDS(128,6,256,0,18)},3);
    assert(count==1 && command[0]==0xe9008001 && length==18 && filled==18);
    complete(128,18);
    assert(count==1 && command[0]==0xe8100000);
    complete(0,0);
    // A host that wants just the first packet gets no second one.
    get(128,6,512,0,64,64);
    // A reset behind a SETUP drops it, and nothing is armed afterwards.
    burst((uint32_t[]){SETUP_WORDS(128,6,256,0,18),RESET},3);
    assert(!count && !d.address && !d.deferred && d.host==3);
    // An address that was never confirmed does not count as progress.
    event(RESET);
    setup(0,5,37,0,0);
    watches(UAC_STUCK-1);
    assert(!count && d.address==37);
    watches(1);
    assert(count==1 && command[0]==0xe8050000 && d.replugs==1);
    watches(d.detached);
    assert(count==2 && command[1]==0xe8040000);
    d.replugs=0;
    event(RESET); event(RESET); event(RESET);
    // Any other event in the IRQ path is kept for the main loop.
    setup(0,5,37,0,0);
    assert(uac_urgent(&d));
    assert(irq(0x40000000u,&more) && more && d.buffered && !count && !uac_urgent(&d));
    available=2; events[1]=0x80000000u|(6u<<16)|256; events[0]|=18u<<16|128u<<22;
    d.early[0]=events[0];
    assert(uac_event(&d,&more) && !more && read_pos==2 && length==18);
    // Without a pending status packet or a stream the IRQ path stays out.
    event(RESET);
    assert(!uac_urgent(&d) && irq(0x80000000u|EP0_DONE,&more) && !read_pos && !count);
    // A bus failure in the IRQ path is reported, not swallowed.
    setup(0,5,37,0,0);
    operations=0; failure=2;
    assert(!irq(0x80000000u|EP0_DONE,&more));
    failure=0;
    assert(uac_stop(&d));
}

// The host stopped talking to an attached device. Only a detach makes it
// start again, and a cable that stays plugged in never produces one.
static bool released(void)
{
    return command[0]==0xe8050000 && command[1]==0xe8080000 && command[2]==0xe8120000 &&
           command[3]==0xe80e0000;
}

static void attach_test(void)
{
    assert(uac_start(&d,false));
    // No host yet: a charger, no cable, or a cable plugged in later. The bus
    // idles into suspend. Never toggle the pull-up for that.
    event(SUSPEND);
    watches(5000);
    assert(!count && !d.replugs && !d.detached && d.suspended);
    // Late hotplug: the first reset ends the suspend.
    event(RESET);
    assert(!d.suspended && d.host==1);
    get(128,6,256,0,64,18);
    // Descriptor traffic restarts the timeout.
    watches(UAC_STUCK-1);
    get(128,6,256,0,18,18);
    watches(UAC_STUCK-1);
    assert(!count && !d.detached);
    // The host gave up without an address: one more quiet tick detaches.
    watches(1);
    assert(count==1 && command[0]==0xe8050000 && d.replugs==1 && d.detached==UAC_DETACH && !uac_urgent(&d));
    watches(UAC_DETACH-1);
    assert(!count);
    watches(1);
    assert(count==2 && command[0]==0xe80e0000 && command[1]==0xe8040000 && !d.detached && !d.host);
    // Each further attempt leaves the bus for longer. Three per session.
    for (unsigned n=2;n<=UAC_REPLUGS;n++)
    {
        watches(5000);
        assert(!count);                 // attached again, no host activity yet
        event(RESET); event(SUSPEND);
        watches(UAC_STUCK-1);
        assert(!count);
        watches(1);
        assert(count==1 && command[0]==0xe8050000 && d.replugs==n && d.detached==UAC_DETACH<<(n-1));
        watches(d.detached);
        assert(count==2 && command[1]==0xe8040000);
    }
    event(RESET); event(SUSPEND);
    watches(5000);
    assert(!count && d.replugs==UAC_REPLUGS);
    // An addressed, awake device waits for its driver for as long as it takes.
    event(RESET);
    setup(0,5,37,0,0); complete(128,0);
    watches(5000);
    assert(!count && d.address==37);
    // A configuration proves the host is content: the allowance is restored.
    setup(0,9,1,0,0); complete(128,0);
    assert(d.cfg && !d.replugs);
    watches(5000);
    assert(!count);
    // A cartridge fault while detaching is a session fault.
    event(RESET); event(SUSPEND);
    watches(UAC_STUCK-1);
    operations=0; failure=1;
    assert(!uac_watch(&d));
    failure=0;
    // A timed out INIT may still have attached the device.
    assert(uac_stop(&d));
    memset(&note,0,sizeof(note));       // the cartridge lost power meanwhile
    count=0; operations=0; failure=4;
    assert(!uac_start(&d,false) && d.inited && command[2]==0xe8010000);
    failure=0; count=0;
    assert(uac_stop(&d) && count==4 && released());
    count=0;
    assert(uac_stop(&d) && !count && uac_watch(&d) && !count);
    // Whether that INIT arrived is unknown, so it is not built upon: the
    // next start sends its own.
    assert(uac_start(&d,false) && count==4 && command[2]==0xe8010000 && note.words[2]==2);
    count=0;
    assert(uac_stop(&d) && released());
    // The same when the cartridge lost power and not even the queue was cleared.
    memset(&note,0,sizeof(note));
    count=0; operations=0; failure=3;
    assert(!uac_start(&d,false) && !d.inited && count==2);
    failure=0; count=0;
    assert(uac_start(&d,false) && count==4 && command[2]==0xe8010000);
    assert(uac_stop(&d));
    count=0;
}

// The firmware survives three INITs per power-on. This run sends one and
// attaches again afterwards. Other runs find the count in the cartridge.
static void stored(uint32_t n)
{
    memset(&note,0,sizeof(note));
    if (n) { note.words[0]=0x4e55504d; note.words[1]=~n; note.words[2]=n; }
}

static bool starts(bool init)
{
    count=0;
    bool good=uac_start(&d,false) && !d.spent &&
              (init?count==4 && command[2]==0xe8010000 && command[3]==0xe8110000:
                    count==3 && command[0]==0xe8110000 && command[1]==0xe80e0000 && command[2]==0xe8040000);
    count=0;
    return uac_stop(&d) && released() && good;
}

static void budget_test(void)
{
    stored(0); assert(starts(true) && note.words[2]==1);
    for (int i=0;i<20;i++) assert(starts(false) && note.words[2]==1);
    stored(2); assert(starts(true) && note.words[2]==3 && starts(false));
    stored(1); assert(starts(true) && note.words[2]==2 && starts(false));
    stored(0); assert(starts(true));
    count=0;
    stored(3); assert(!uac_start(&d,false) && d.spent && !count && !d.inited);
    // A note that makes no sense is not taken for none.
    note.words[1]^=1; assert(!uac_start(&d,false) && !d.spent && !count && !d.inited);
    // Nor is one that was misread once or twice, or read back differently.
    for (unsigned bad=1;bad<=2;bad++)
    {
        stored(3); garbled=bad; count=0; assert(!uac_start(&d,false) && d.spent && !count);
        stored(0); garbled=bad; assert(starts(true) && note.words[2]==1);
    }
    stored(3); garbled=100; count=0; assert(!uac_start(&d,false) && !d.spent && !count);
    garbled=0; stored(0);
}

// Reads that miss the firmware, and a cartridge that stopped for good.
static void silence_test(void)
{
    static const uint32_t noise[]={0xffffffffu,0xc0000000u,0x7fffffffu|0x80000000u,0xb0ffffffu,0x9fffffffu,0x80000005u,
                                   0xa0001000u,0xb0000002u};
    bool more;
    assert(uac_start(&d,false));
    enumerate();
    complete(129,192);
    unsigned moved=d.packets;
    for (unsigned i=0;i<sizeof(noise)/sizeof(*noise);i++)
    {
        read_pos=count=0; available=1; events[0]=noise[i]; more=true;
        assert(uac_event(&d,&more) && !more && !count && d.packets==moved && d.pending && d.alt);
    }
    // Half a SETUP: nothing is answered, the host asks again.
    read_pos=count=0; available=2; events[0]=0x40120000u; events[1]=0xffffffffu;
    assert(uac_event(&d,&more) && !more && !count && !d.deferred);
    complete(129,192);
    assert(d.packets==moved+1);
    // Nothing is armed for a stream the host already reset or closed: the
    // firmware has no endpoint for it any more.
    burst((uint32_t[]){0x3000c081,RESET},2);
    assert(!count && !d.alt && !d.pending && !d.iso);
    enumerate();
    burst((uint32_t[]){0x3000c081,SETUP_WORDS(1,11,0,1,0)},3);
    assert(count==2 && command[0]==0xe8080000 && command[1]==0xe9008001 && !d.alt && !d.pending);
    complete(128,0);
    setup(1,11,1,1,0);
    complete(128,0);
    // Other traffic only delays it.
    burst((uint32_t[]){0x3000c081,SETUP_WORDS(129,10,0,1,1)},3);
    assert(count==3 && command[0]==0xe9008001 && (command[1]>>16)==0xe810 && d.pending);
    complete(128,1); complete(0,0);
    // Quiet or not, a stopped cartridge is noticed within a second.
    silent=true;
    read_pos=count=0; available=1; events[0]=0xffffffffu;
    assert(!uac_event(&d,&more) && !count);
    unsigned frames=0;
    while (uac_watch(&d)) frames++;
    assert(frames<UAC_BEAT);
    // Commands without data still seem to work: the detach is not believed.
    count=0;
    assert(!uac_stop(&d) && count==8 && !uac_probe());
    assert(!uac_start(&d,false) && !d.spent && !d.inited);
    // It answers again: finish the detach first, then give the slot back.
    silent=false; count=0;
    assert(uac_probe() && count==4 && released());
    count=0;
    assert(uac_probe() && !count);
}

int main(void)
{
    // Nothing is sent to a cartridge that does not identify itself.
    silent=true;
    assert(!uac_start(&d,false) && !count && !d.inited && !d.spent && uac_stop(&d) && !uac_probe());
    silent=false;
    // A start that would be the fourth, before this run ever sent one.
    note.words[0]=0x4e55504d; note.words[1]=~3u; note.words[2]=3;
    assert(!uac_start(&d,false) && !count && d.spent && !d.inited && uac_stop(&d) && uac_probe());
    memset(&note,0,sizeof(note));
    assert(uac_start(&d,false) && count==4 && note.words[2]==1);
    assert(command[0]==0xe9010f00 && command[1]==0xe80e0000 && command[2]==0xe8010000 && command[3]==0xe8110000);
    assert(uac_stop(&d));
    enumeration_test();
    attach_test();
    count=0;
    budget_test();
    silence_test();
    count=0;
    assert(uac_start(&d,false));
    descriptor_test();
    service_test();
    for (int i=0;i<10000;i++)
    {
        unsigned n=d.rejected;
        setup(32|(rand()&159),rand()&255,rand()&65535,rand()&65535,rand()&8191);
        assert(count==2 && d.rejected==n+1 && !d.alt && command[0]==0xe8090000 && command[1]==0xe8098000);
    }
    // Only the second word marks the end of a valid SETUP pair.
    bool more=false;
    available=1;
    read_pos=0; events[0]=0x20000011;
    assert(uac_event(&d,&more) && more);
    for (unsigned i=1;i<=8;i++)
    {
        event(1); active_bank=-1;
        setup(0,9,1,0,0);
        available=2; read_pos=count=operations=0; failure=i;
        events[0]=0x40000001; events[1]=0x810b0001;
        assert(!uac_event(&d,&more));
        failure=0;
    }
    count=0;
    uac_stop(&d);
    assert(!d.cfg && count==4 && released());
    printf("USB class PASS: %u control replies, %u paced uploads, 10000 rejected requests, 8 bus failures\n",
           ctrls,packets);
    puts("USB attach PASS: early reset, abandoned SETUP, IRQ address commit, late hotplug, 3 re-attach cycles");
    puts("USB cartridge PASS: identity before every session, 3 starts per power-on, noise, silence, no DEINIT");
}
