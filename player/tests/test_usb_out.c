// Host protocol test for the PC -> DSi UAC1 speaker session (uac_start(&d,true)).
// The mock plays both the DSpico controller and a Windows/Linux host. It owns
// the two OUT buffers, fills the armed one, and checks every Slot-1 call.
#include "uac.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OPEN_OUT   0xe80d0101u
#define XFER_OUT0  0xe8100100u
#define CLOSE_ALL  0xe8080000u
#define STALL0     0xe8090000u
#define STALL80    0xe8098000u
#define EP0_DATA   0xe9008001u
#define EP0_STATUS 0xe8100000u

enum { LOG = 32 };
static uac_t d;
static uint32_t events[2], available, read_pos;
static uint32_t command[LOG], arg[LOG];
static char kind[LOG];           // 'c' control, 'w' write, 'f' finish, 'r' read, 'p' receive
static unsigned count;
static unsigned operations, failure;
static usb_block_t control, hostbuf[2];
static unsigned length, filled;
static int armed=-1, completed=-1, busy;
static bool opened;
static unsigned resyncs, reads, received, silent, ctrls;
static int16_t expect;           // first sample of the packet last read
static bool expect_valid;
static uint32_t seq;

// The note about earlier starts, kept outside the traced commands.
static usb_block_t note;
static bool noting;

static bool ok(void) { return ++operations!=failure; }

static void log_op(char k,uint32_t c,uint32_t a)
{
    assert(count<LOG);
    kind[count]=k; command[count]=c; arg[count++]=a;
}

bool pico_control(uint32_t c,uint32_t v)
{
    assert(!busy);
    log_op('c',c,v);
    assert((c>>24)==0xe8 || c==EP0_DATA);
    // No IN streaming endpoint may ever be opened or scheduled.
    assert(((c>>8)&0xffu)!=0x81u);
    if (c==OPEN_OUT) { assert(v==USB_PACKET); opened=true; armed=-1; }
    else if ((c&~1u)==XFER_OUT0)
    {
        assert(v==USB_PACKET && opened && armed<0);
        if (!ok()) return false;
        armed=(int)(c&1);
        return true;
    }
    else
    {
        assert(v==0);
        if (c==CLOSE_ALL) { opened=false; armed=-1; }
    }
    return ok();
}

bool pico_write(uint32_t c,uint32_t n,const usb_block_t *p)
{
    assert(!busy);
    if (c==0xe9010f00u)
    {
        assert(n==512);
        note=*p;
        busy=noting=true;
        return true;
    }
    log_op('w',c,n);
    // Speaker sessions upload only EP0 replies, never ISO IN audio.
    // One packet per transfer, followed by nothing but its own rest.
    assert(c==EP0_DATA && n && n<=64 && !((uintptr_t)p&3) && filled+n<=sizeof(control));
    for (unsigned i=n==64?100:n;i<512;i++) assert(!p->bytes[i]);
    memcpy(control.bytes+filled,p->bytes,n);
    filled+=n; length=n; ctrls++;
    if (!ok()) return false;
    busy=1;
    return true;
}

bool pico_finish(void)
{
    assert(busy);
    if (noting) { busy=noting=false; return true; }
    log_op('f',0,0);
    busy=0;
    return ok();
}

bool pico_dequeue(uint32_t *e)
{
    assert(!busy && read_pos<available);
    *e=events[read_pos++];
    if (*e&(1u<<30)) { filled=0; memset(&control,0,sizeof(control)); }
    return ok();
}

bool pico_identify(uint32_t *id) { *id=0xc00000c2u; return true; }

bool pico_read(unsigned ep,unsigned bank,usb_block_t *block)
{
    assert(!busy && bank<2 && block && !((uintptr_t)block&3));
    if (ep==UAC_NOTE) { assert(bank==1); *block=note; return true; }
    assert(ep==1);
    log_op('r',bank,0);
    // Reading the just-completed bank only, while the other one is armed.
    assert((int)bank==completed && (int)bank!=armed && armed>=0);
    if (!ok()) return false;
    *block=hostbuf[bank];
    expect=hostbuf[bank].pcm[0];
    expect_valid=true;
    reads++;
    return true;
}

void pico_mail(const uint8_t *report) { (void)report; abort(); }
void pico_receive(const int16_t *pcm)
{
    log_op('p',pcm!=NULL,0);     // command[]=1 for PCM, 0 for silence
    received++;
    if (!pcm) { silent++; expect_valid=false; return; }
    assert(expect_valid);
    for (int i=0;i<USB_FRAMES;i++)
        assert(pcm[2*i]==(int16_t)(expect+i) && pcm[2*i+1]==(int16_t)~(expect+i));
    expect_valid=false;
}

void pico_render(int16_t *pcm) { (void)pcm; abort(); }    // IN path only
void pico_resync(void) { resyncs++; }

// ---------------------------------------------------------------- host side

static bool raw_event(uint32_t first)
{
    bool more=false;
    available=1; events[0]=first|0x80000000u;
    count=read_pos=0;
    bool r=uac_event(&d,&more);
    if (r) assert(!more && read_pos==available);
    return r;
}
static void event(uint32_t first) { assert(raw_event(first)); }

static bool raw_setup(unsigned type,unsigned request,unsigned value,unsigned index,unsigned size)
{
    bool more=true;
    available=2; count=read_pos=0;
    events[0]=0x40000000u|((type&128u)<<22)|((size&8191u)<<16)|index;
    events[1]=0x80000000u|((type&127u)<<24)|(request<<16)|value;
    bool r=uac_event(&d,&more);
    if (r) assert(!more && read_pos==available);
    return r;
}
static void setup(unsigned t,unsigned r,unsigned v,unsigned i,unsigned s) { assert(raw_setup(t,r,v,i,s)); }

static void complete(unsigned ep,unsigned bytes) { event(0x30000000u|(bytes<<8)|ep); }

static void stalled(unsigned t,unsigned r,unsigned v,unsigned i,unsigned s)
{
    unsigned n=d.rejected;
    setup(t,r,v,i,s);
    assert(count==2 && command[0]==STALL0 && command[1]==STALL80 && d.rejected==n+1);
    assert(d.control==0);
}

static void get(unsigned t,unsigned r,unsigned v,unsigned i,unsigned s,unsigned actual)
{
    setup(t,r,v,i,s);
    for (unsigned left=actual,n;left;left-=n)
    {
        n=left<64?left:64;
        assert(count==2 && kind[0]=='w' && command[0]==EP0_DATA && kind[1]=='f' && length==n);
        complete(0x80,n);
    }
    assert(filled==actual);
    assert(count==1 && command[0]==EP0_STATUS);
    complete(0,0);
    assert(count==0 && d.control==0);
}

static void no_data(unsigned t,unsigned r,unsigned v,unsigned i)
{
    setup(t,r,v,i,0);
    assert(count && command[count-1]==EP0_DATA);
}

// The host transmits one packet into whichever bank the DSi armed.
static void host_send(unsigned bytes)
{
    assert(armed>=0);
    int b=armed;
    for (int i=0;i<USB_FRAMES;i++)
    {
        hostbuf[b].pcm[2*i]=(int16_t)(seq+i);
        hostbuf[b].pcm[2*i+1]=(int16_t)~(seq+i);
    }
    seq+=USB_FRAMES;
    completed=b;
    armed=-1;                    // the controller retires the transfer
    complete(0x01,bytes);
}

// ---------------------------------------------------------------- tests

static void check_string(unsigned index,const char *s)
{
    get(0x80,6,0x0300|index,0x409,255,2+2*(unsigned)strlen(s));
    assert(control.bytes[0]==2+2*strlen(s) && control.bytes[1]==3);
    for (unsigned i=0;s[i];i++) assert(control.bytes[2+2*i]==(uint8_t)s[i] && !control.bytes[3+2*i]);
}

static void check_config(const uint8_t *p)
{
    assert(p[0]==9 && p[1]==2 && p[2]==100 && !p[3] && p[4]==2 && p[5]==1 && p[7]==0x80);
    unsigned n=0,ifc=0,alt=0,seen=0,ac_total=0;
    while (n<100)
    {
        assert(p[n]>=2 && n+p[n]<=100);
        if (p[n+1]==4) { ifc=p[n+2]; alt=p[n+3]; assert(p[n+5]==1 && p[n+6]==(ifc?2:1)); }
        if (p[n+1]==0x24 && !ifc)
        {
            if (p[n+2]==1) { assert(p[n+3]==0 && p[n+4]==1 && p[n+7]==1 && p[n+8]==1); ac_total=p[n+5]|p[n+6]<<8; seen|=1; }
            if (p[n+2]==2)   // input terminal: USB streaming, stereo L/R
            { assert(p[n]==12 && p[n+3]==1 && p[n+4]==1 && p[n+5]==1 && p[n+7]==2 && p[n+8]==3 && !p[n+9]); seen|=2; }
            if (p[n+2]==3)   // output terminal: speaker fed by terminal 1
            { assert(p[n]==9 && p[n+3]==2 && p[n+4]==1 && p[n+5]==3 && p[n+7]==1); seen|=4; }
        }
        if (p[n+1]==0x24 && ifc==1)
        {
            assert(alt==1);
            if (p[n+2]==1) { assert(p[n+3]==1 && p[n+4]==1 && p[n+5]==1 && !p[n+6]); seen|=8; } // link=IT1, PCM
            if (p[n+2]==2)
            {
                assert(p[n]==11 && p[n+3]==1 && p[n+4]==2 && p[n+5]==2 && p[n+6]==16 && p[n+7]==1 &&
                       (p[n+8]|p[n+9]<<8|p[n+10]<<16)==48000);
                seen|=16;
            }
        }
        if (p[n+1]==5)
        {
            assert(ifc==1 && alt==1 && p[n]==9);
            assert(p[n+2]==0x01 && p[n+3]==0x0d && (p[n+4]|p[n+5]<<8)==USB_PACKET && p[n+6]==1);
            seen|=32;
        }
        if (p[n+1]==0x25) { assert(p[n]==7 && p[n+2]==1 && !p[n+3]); seen|=64; }
        assert(!(p[n+1]==5 && (p[n+2]&0x80)));          // no IN endpoint at all
        n+=p[n];
    }
    assert(n==100 && seen==127 && ac_total==30);
}

static void check_device(const uint8_t *p)
{
    assert(p[0]==18 && p[1]==1 && p[2]==0 && p[3]==2 && p[7]==64);
    assert((p[8]|p[9]<<8)==0xcafe && (p[10]|p[11]<<8)==0x5d1b);  // speaker PID differs from IN 0x5d1a
    assert(p[14]==1 && p[15]==2 && p[16]==0 && p[17]==1);
}

static void enumerate_windows(unsigned address)
{
    event(1);
    // Windows: 64-byte device read at address 0, then a second reset.
    setup(0x80,6,0x0100,0,64);
    assert(count==2 && length==18);
    complete(0x80,18);
    event(1);
    assert(!d.cfg && d.speaker);
    setup(0,5,address,0,0);
    assert(count==1 && command[0]==0xe8020000u);
    complete(0x80,0);
    assert(count==1 && command[0]==(0xe80c0000u|address<<8) && d.address==address);
    get(0x80,6,0x0100,0,18,18);
    check_device(control.bytes);
    get(0x80,6,0x0200,0,9,9);
    assert(control.bytes[2]==100);
    get(0x80,6,0x0200,0,255,100);
    check_config(control.bytes);
    get(0x80,6,0x0300,0,255,4);
    assert(control.bytes[2]==9 && control.bytes[3]==4);
    check_string(2,"DSi Music Speaker");
    check_string(1,"DSi Music");
    stalled(0x80,6,0x0600,0,10);        // device qualifier: full-speed only
    stalled(0x80,6,0x03ee,0,18);        // MS OS string descriptor
    stalled(0x80,6,0x0303,0x409,255);   // no serial number
    get(0x80,0,0,0,2,2);                // GET_STATUS device
    no_data(0,9,1,0);                   // SET_CONFIGURATION 1
    assert(d.cfg==1 && !d.alt && !d.pending);
    complete(0x80,0);
    assert(d.control==0);
    get(0x80,8,0,0,1,1);
    assert(control.bytes[0]==1);
}

static void enumerate_linux(unsigned address)
{
    event(1);
    setup(0x80,6,0x0100,0,64);
    complete(0x80,18);
    assert(count==1 && command[0]==EP0_STATUS);
    complete(0,0);
    event(2);
    setup(0,5,address,0,0);
    complete(0x80,0);
    get(0x80,6,0x0100,0,18,18);
    check_device(control.bytes);
    get(0x80,6,0x0200,0,9,9);
    get(0x80,6,0x0200,0,100,100);
    check_config(control.bytes);
    get(0x80,6,0x0300,0,255,4);
    get(0x80,6,0x0302,0x409,2,2);       // truncated length probe
    assert(control.bytes[0]==36 && control.bytes[1]==3);
    check_string(2,"DSi Music Speaker");
    check_string(1,"DSi Music");
    no_data(0,9,1,0);
    complete(0x80,0);
    // snd-usb-audio parks the streaming interface on alt 0 at probe.
    no_data(1,11,0,1);
    assert(count==1 && !d.alt);
    complete(0x80,0);
    get(0x81,10,0,1,1,1);
    assert(control.bytes[0]==0);
}

static void start_stream(void)
{
    unsigned r=resyncs;
    setup(1,11,1,1,0);
    assert(count==3 && command[0]==OPEN_OUT && command[1]==EP0_DATA && command[2]==XFER_OUT0);
    assert(d.alt==1 && d.pending && d.bank==0 && armed==0 && resyncs==r+1);
    complete(0x80,0);
    get(0x81,10,0,1,1,1);
    assert(control.bytes[0]==1);
}

static void stream(unsigned packets,unsigned short_every)
{
    for (unsigned n=0;n<packets;n++)
    {
        unsigned rec=received,rd=reads,sh=d.short_packets,pk=d.packets;
        int b=armed;
        assert(b==(int)d.bank && d.pending);
        bool bad=short_every && n%short_every==short_every-1;
        static const unsigned odd[]={0,1,4,96,188,191,193,196,384,512,8191};
        unsigned bytes=bad?odd[(n/short_every)%11]:USB_PACKET;
        host_send(bytes);
        assert(d.packets==pk+1 && received==rec+1 && armed==(b^1) && d.pending);
        if (bad)
        {
            assert(count==2 && kind[0]=='c' && kind[1]=='p' && !command[1]);   // re-arm, then silence
            assert(reads==rd && d.short_packets==sh+1);
        }
        else
        {
            // Arm the opposite bank before reading the finished one.
            assert(count==3 && kind[0]=='c' && command[0]==(XFER_OUT0|(unsigned)(b^1)));
            assert(kind[1]=='r' && command[1]==(unsigned)b && kind[2]=='p' && command[2]==1);
            assert(reads==rd+1 && d.short_packets==sh);
        }
    }
}

static void in_blocked(void)
{
    stalled(0x82,0,0,0x81,2);           // IN endpoint does not exist
    stalled(0x82,0,0,0x02,2);
    get(0x82,0,0,0x01,2,2);
    get(0x82,0,0,0x80,2,2);
    unsigned pk=d.packets,rec=received;
    complete(0x81,USB_PACKET);          // spurious IN completion
    complete(0x02,USB_PACKET);
    complete(0x81,0);
    assert(count==0 && d.packets==pk && received==rec);
}

static void protocol_test(void)
{
    enumerate_windows(17);
    stalled(0x82,0,0,0x01,2);           // OUT endpoint not active before alt 1
    unsigned rec=received;
    complete(0x01,USB_PACKET);          // stray OUT completion before streaming
    assert(count==0 && received==rec && !d.packets);
    stalled(1,11,2,1,0);                // no alt 2
    stalled(1,11,1,2,0);                // no interface 2
    stalled(0x22,1,0x0100,0x01,3);      // SET_CUR sampling frequency (unsupported)
    stalled(0xa2,0x81,0x0100,0x01,3);   // GET_CUR sampling frequency
    stalled(0x21,1,0x0100,0x0200,2);    // feature unit request: there is none
    stalled(0x02,1,0,0x01,0);           // CLEAR_FEATURE(ENDPOINT_HALT)
    start_stream();
    in_blocked();
    stream(5000,0);                     // five seconds at 1 ms
    stream(3000,37);                    // with malformed lengths mixed in
    int b=armed;
    // Recover with SET_INTERFACE(1,1): already alt 1 -> plain ack, no restart.
    setup(1,11,1,1,0);
    assert(count==1 && command[0]==EP0_DATA);
    complete(0x80,0);
    // Cancel: alt 0 closes the endpoint. A late completion stays silent.
    setup(1,11,0,1,0);
    assert(count==2 && command[0]==CLOSE_ALL && command[1]==EP0_DATA && !d.alt && !d.pending);
    complete(0x80,0);
    rec=received;
    completed=b; complete(0x01,USB_PACKET);
    assert(count==0 && received==rec);
    start_stream();
    stream(1000,0);
    // Re-configuration while streaming closes the endpoint first.
    setup(0,9,1,0,0);
    assert(count==2 && command[0]==CLOSE_ALL && command[1]==EP0_DATA && d.cfg==1 && !d.alt && !d.pending);
    complete(0x80,0);
    stalled(0x82,0,0,0x01,2);
    start_stream();
    stream(500,0);
    // SET_CONFIGURATION 0 deconfigures.
    no_data(0,9,0,0);
    assert(!d.cfg && !d.alt && !opened);
    complete(0x80,0);
    stalled(1,11,1,1,0);                // alt requires a configuration
    stalled(0x81,10,0,1,1);             // GET_INTERFACE requires a configuration
}

static void power_test(void)
{
    enumerate_linux(5);
    start_stream();
    stream(2000,0);
    // Suspend with the transfer still armed, then resume: nothing re-armed.
    unsigned r=resyncs;
    event(3);
    assert(d.suspended && count==0 && resyncs==r+1);
    event(4);
    assert(!d.suspended && count==0 && d.pending && armed>=0);
    stream(100,0);
    // A packet completes while suspended: counted, not read, not re-armed.
    event(3);
    int b=armed; unsigned rec=received,rd=reads;
    completed=b; armed=-1;
    complete(0x01,USB_PACKET);
    assert(count==0 && !d.pending && received==rec && reads==rd && d.bank==(unsigned)b);
    complete(0x01,USB_PACKET);          // duplicate completion while nothing is armed
    assert(count==0 && received==rec && reads==rd);
    event(3);                           // repeated suspend is harmless
    assert(count==0);
    event(4);
    assert(count==1 && command[0]==(XFER_OUT0|(unsigned)b) && armed==b && d.pending);
    stream(1000,0);
    // Resume while alt 0 must not arm anything.
    setup(1,11,0,1,0);
    complete(0x80,0);
    event(3); event(4);
    assert(count==0 && armed<0);
    start_stream();
    stream(100,0);
    // Bus reset during streaming keeps the speaker profile.
    event(1);
    assert(!d.cfg && !d.alt && !d.pending && d.speaker && d.packets==0);
    enumerate_windows(9);
    start_stream();
    stream(100,0);
    event(2);
    assert(d.speaker && !d.cfg);
}

static void ready(void)
{
    failure=0;
    event(1); armed=-1; opened=false;
    setup(0,9,1,0,0); complete(0x80,0);
    start_stream();
}

static void failure_test(void)
{
    // Each Slot-1 operation of SET_INTERFACE(1,1) may fail.
    for (unsigned i=1;i<=5;i++)
    {
        ready();
        setup(1,11,0,1,0); complete(0x80,0);
        operations=0; failure=i;
        assert(!raw_setup(1,11,1,1,0));
        failure=0;
    }
    // Each step of an OUT completion: dequeue, re-arm, read.
    for (unsigned i=1;i<=3;i++)
    {
        ready();
        completed=armed; armed=-1;
        unsigned rec=received;
        operations=0; failure=i;
        assert(!raw_event(0x30000000u|(USB_PACKET<<8)|1));
        assert(received==rec);         // never deliver after a failed read
        failure=0;
    }
    {
        ready();
        completed=armed; armed=-1;
        operations=0; failure=4;        // beyond the last operation
        assert(raw_event(0x30000000u|(USB_PACKET<<8)|1));
        failure=0;
    }
    // Short packet with re-arm failure must not deliver.
    ready();
    completed=armed; armed=-1;
    unsigned rec=received;
    operations=0; failure=2;
    assert(!raw_event(0x30000000u|(10<<8)|1) && received==rec);
    failure=0;
    // Resume re-arm failure.
    ready();
    event(3);
    completed=armed; armed=-1; complete(0x01,USB_PACKET);
    operations=0; failure=2;
    assert(!raw_event(4));
    failure=0;
    // SET_INTERFACE(1,0) close failure.
    ready();
    operations=0; failure=3;
    assert(!raw_setup(1,11,0,1,0));
    failure=0;
    // Control data upload and status failure.
    for (unsigned i=3;i<=4;i++)
    {
        event(1);
        operations=0; failure=i;
        assert(!raw_setup(0x80,6,0x0100,0,18));
        failure=0;
    }
    // STALL failure.
    event(1);
    operations=0; failure=3;
    assert(!raw_setup(0x80,6,0x0900,0,18));
    failure=0;
    // A SETUP word without its partner is noise on a cartridge that is fine.
    bool more=false;
    read_pos=0; available=1; events[0]=0xc0000000u;
    count=0;
    assert(uac_event(&d,&more) && !more && !count);
    // A failed step never keeps the other steps of the detach from being
    // sent. Then all of them are repeated, and the profile survives.
    for (unsigned i=1;i<=4;i++)
    {
        failure=0; count=0;
        assert(uac_start(&d,true));
        count=0; operations=0; failure=i;
        assert(uac_stop(&d));
        assert(d.speaker && !d.cfg && !d.inited && count==8);
        for (unsigned n=0;n<8;n+=4)
            assert(command[n]==0xe8050000u && command[n+1]==0xe8080000u &&
                   command[n+2]==0xe8120000u && command[n+3]==0xe80e0000u);
        failure=0; count=0;
        // No USB register command without an INIT in this session.
        assert(uac_stop(&d) && count==0);
    }
    for (unsigned i=1;i<=3;i++)
    {
        count=0; operations=0; failure=i;
        assert(!uac_start(&d,true) && d.speaker && count==i && command[0]==0xe8110000u);
        failure=0; count=0;
        assert(uac_stop(&d) && count==4 && command[0]==0xe8050000u);
    }
    for (unsigned i=1;i<=3;i++)
    {
        memset(&note,0,sizeof(note));       // the cartridge lost power
        count=0; operations=0; failure=i;
        assert(!uac_start(&d,true) && d.speaker && count==i);
        failure=0; count=0;
        // INIT may have reached the cartridge even when it timed out: the
        // pull-up is dropped again. A failed queue clear sent no INIT.
        assert(uac_stop(&d) && count==(i>=2?4u:0u));
        if (i>=2) assert(command[0]==0xe8050000u);
    }
    count=0;
    assert(uac_start(&d,true));
}

static void fuzz_test(void)
{
    ready();
    srand(53);
    for (int i=0;i<20000;i++)
    {
        unsigned n=d.rejected;
        // class/vendor/reserved types, never standard
        setup(32|(rand()&159),rand()&255,rand()&65535,rand()&65535,rand()&8191);
        assert(count==2 && d.rejected==n+1 && command[0]==STALL0 && command[1]==STALL80);
        assert(d.alt==1 && d.pending);  // a stalled control never disturbs streaming
    }
    stream(200,0);
}

int main(void)
{
    assert(uac_start(&d,true) && d.speaker && count==3);
    assert(command[0]==0xe80e0000u && command[1]==0xe8010000u && command[2]==0xe8110000u);
    protocol_test();
    power_test();
    failure_test();
    fuzz_test();
    count=0;
    uac_stop(&d);
    assert(count==4 && command[0]==0xe8050000u && d.speaker && !d.cfg);
    printf("USB OUT PASS: %u control replies, %u packets read, %u silent, %u rejected-fuzz\n",
           ctrls,reads,silent,20000u);
    return 0;
}
