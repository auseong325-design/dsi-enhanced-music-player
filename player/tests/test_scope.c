// Test the same CPU-side state machine used in the Teak variant. Simulate
// both normal replies and a lost or corrupted reply on every transaction.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scope.h"

static unsigned boots, stops, next, latest, fault;
static uint16_t body[16];
static spectrum_t cpu, screen, previous;
static int16_t data[2*FFT_WINDOW];
static uint32_t now = UINT32_MAX-40000;

bool scope_boot(void)
{
    boots++;
    next=FFT_BOOT;
    if (fault==2) next=FFT_ERROR;
    if (fault==3) next=0;
    return fault!=1;
}
void scope_off(void) { stops++; next=0; }
bool scope_reply(uint16_t *value)
{
    *value=next;
    next=0;
    return *value!=0;
}
bool scope_submit(const int16_t *input, uint16_t seq)
{
    assert(!((uintptr_t)input & 1023) && input!=data && !memcmp(input,data,sizeof(data)));
    assert(!next);
    latest=seq;
    previous=cpu;
    next=fault==5 ? 0 : fault==6 ? seq+1 : seq;
    for (int i=0;i<12;i++) body[i]=cpu.bars[2*i] | (cpu.bars[2*i+1]<<8);
    body[12]=cpu.strongest_bin;
    body[13]=FFT_RESULT_MAGIC;
    body[14]=0;
    body[15]=seq;
    for (int i=0;i<2*FFT_WINDOW;i++) body[14]+=(uint16_t)data[i];
    if (fault==8) body[0]=61;
    if (fault==9) body[12]=513;
    if (fault==10) body[13]++;
    if (fault==11) body[14]++;
    if (fault==12) body[15]++;
    if (fault==13 || (fault==14 && seq==129)) body[0]^=1;
    return fault!=4;
}
bool scope_read(uint16_t *out)
{
    memcpy(out,body,sizeof(body));
    return fault!=7;
}

static void input(void)
{
    now+=100000;
    for (int i=0;i<FFT_WINDOW*2;i++) data[i]=(int16_t)rand();
    analyze_pcm(&cpu,data);
}
static bool render(bool changed, bool accelerated)
{
    spectrum_t expected=accelerated ? previous : cpu;
    bool result=scope_display(&screen,data,changed,now);
    assert(!memcmp(&screen,&expected,sizeof(screen)));
    return result;
}

int main(int argc, char **argv)
{
    fault=argc==2 ? (unsigned)atoi(argv[1]) : 0;
    input();
    assert(!render(true,false));
    for (unsigned call=1; call<=132 && !scope_failed(); call++)
    {
        input();
        if (fault==3 || (fault==5 && call>1)) now+=8000000;
        scope_tick(now,true);
        bool accel=call>=2 && (!fault || (fault==14 && call<=129));
        assert(render(false,accel)==accel);
        if (fault!=14 && fault && call>3) assert(scope_failed());
    }
    if (fault)
    {
        assert(scope_failed() && boots==1 && stops==(fault!=1));
        scope_tick(now,false);
        input();
        assert(!render(true,false) && boots==1);
        return 0;
    }
    assert(latest==132);
    // The next track must not reuse the old spectrum, even before a reply.
    input();
    assert(!render(true,false));
    scope_tick(now,true);
    assert(!render(false,false));
    scope_tick(now,true);
    input();
    assert(render(false,true));
    // A late but still pending analysis holds its last complete window.
    spectrum_t held=screen;
    input();
    assert(scope_display(&screen,data,false,now) && !memcmp(&screen,&held,sizeof(held)));
    scope_tick(now,false);
    assert(stops==1);
    input();
    assert(!render(true,false) && boots==2);
    scope_tick(now,true);
    assert(!render(false,false) && latest==1);
    scope_tick(now,false);
    assert(stops==2 && !scope_failed());
    puts("Teak host state PASS: asynchronous frames, clock rollover, track reset, power down, restart");
    return 0;
}
