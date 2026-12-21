#include "uac.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uac_t d;
static uint32_t events[2], command[12], arg[12], count,length, read_pos, available;
static unsigned failure, operations;
static usb_block_t control,banks[2];
static int busy, active_bank=-1, rendered, inflight;
static unsigned ctrls, packets;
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
    for (int i=n;i<512;i++) assert(!p->bytes[i]);
    if (c==0xe9008001)
    {
        length=n;
        control=*p;
        ctrls++;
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
    return ok();
}

bool pico_read(unsigned bank,usb_block_t *block) { (void)bank; (void)block; abort(); }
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
    assert(count==1 && command[0]==0xe9008001 && length==actual);
    complete(128,actual);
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

int main(void)
{
    assert(uac_start(&d,false) && count==3);
    assert(command[0]==0xe80e0000 && command[1]==0xe8010000 && command[2]==0xe8110000);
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
    read_pos=0; available=1; events[0]=0xc0000000;
    assert(!uac_event(&d,&more));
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
    assert(!d.cfg && count==4 && command[3]==0xe80f0000);
    printf("USB class PASS: %u control replies, %u paced uploads, 10000 rejected requests, 8 bus failures\n",
           ctrls,packets);
}
