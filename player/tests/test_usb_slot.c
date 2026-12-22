// Emulated Slot-1 registers and timer epochs. Run real ARM7 event handling
// and transfer setup, with the emulated rings at a legal main-RAM address.
#include <nds.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>
#include "pico.h"
#include "uac.h"
#include "input.h"
#include <sys/wait.h>
#include <unistd.h>

unsigned REG_SCFG_MC=8;
uint16_t timer_data[4],timer_cr[4],REG_AUXSPICNT;
uintptr_t dma_src[4],dma_dest[4];
uint32_t dma_cr[4],REG_CARD_DATA_RD;
uint8_t REG_CARD_COMMAND[8];

uint8_t channel_volume[3]={127,127,55};
static int16_t rings[2][8192] __attribute__((section(".test_audio"),aligned(32)));
// Speaker ring and an untouched decoy, both inside the legal main-RAM window.
static usb_input_t speaker[2] __attribute__((section(".test_audio"),aligned(32)));
static volatile usb_input_t *const q=&speaker[0];
static uint32_t rom,events[4],status,word;
static int speaker_mode,stall_read,armed[2]={-1,-1};
static unsigned reads,arms,opens,stall_polls,subs[4],nsubs,committed;
static usb_block_t note;
// A cartridge that stopped: the clock lines still work, the data is noise.
static bool broken;
static unsigned noise;
// When the firmware is done with the last command, by the same timer.
static uint16_t ready;
static bool warm;
static int pos,end,enabled,stall,clock_stop;
static unsigned ops,blocks,waits;
static void (*request_cb)(uint32_t,void*);
static void (*line_cb)(void);

uint16_t *mock_timer(unsigned i)
{
    if (i==2 && !clock_stop) timer_data[2]++;
    if (i==2 && !timer_cr[2]) warm=false;       // about to be started again
    return &timer_data[i];
}

// The work the published firmware does for a command, in 1.91 us ticks.
static unsigned work(const uint8_t *cmd)
{
    unsigned copy=3+(cmd[6]*256u+cmd[7])/38;     // into the controller
    if (cmd[0]==0xe8) return cmd[1]==1?524:cmd[1]==16 && cmd[2]&128?copy:cmd[1]==8?4:2;
    return cmd[0]==0xe9 && cmd[3]&1?copy:1;
}

void irqSet(unsigned irq,void (*fn)(void)) { assert(irq==IRQ_CARD_LINE); line_cb=fn; }
void irqEnable(unsigned irq) { assert(irq==IRQ_CARD_LINE); enabled=1; }
void irqDisable(unsigned irq) { assert(irq==IRQ_CARD_LINE); enabled=0; }
void swiWaitForVBlank(void) { pico_usb_vblank(); }
void swiIntrWait(unsigned mode,unsigned flags)
{
    assert(!mode && (flags&IRQ_CARD_LINE));
    waits++;
}
void fifoSetValue32Handler(unsigned id,void (*fn)(u32,void*),void *context)
{
    assert(id==PICO_CHANNEL && !context); request_cb=fn;
}
bool fifoSendValue32(unsigned id,uint32_t value)
{
    assert(id==PICO_CHANNEL);
    status=value>>28;
    word=value;
    return true;
}

static int16_t sample(unsigned k,unsigned n)
{
    return (int16_t)(k*97u+n*331u+(n&1?0xcfc7u:0x10e1u));
}

// Endpoint 1 OUT bank read: 512 clocked bytes, only the first 192 are PCM.
static void read_block(const uint8_t *cmd)
{
    assert(speaker_mode && cmd[1]==0 && cmd[2]==0x01 && cmd[3]<2);
    assert(!cmd[4] && !cmd[5] && !cmd[6] && !cmd[7]);
    assert(cmd[3]==armed[0] && armed[1]==(armed[0]^1));
    assert((rom&0x7f3f0000)==0x21040000);
    assert(dma_cr[3]==0xa7000001 && dma_src[3]==(uintptr_t)&REG_CARD_DATA_RD && !(dma_dest[3]&3));
    usb_block_t *p=(usb_block_t *)dma_dest[3];
    for (unsigned n=0;n<256;n++) p->pcm[n]=n<USB_FRAMES*2?sample(reads,n):0x7777;
    reads++;
}

static void control(const uint8_t *cmd)
{
    if (cmd[0]!=0xe8) return;
    subs[nsubs++&3]=cmd[1];
    if (cmd[1]==12) committed=cmd[2];
    if (!speaker_mode) return;
    if (cmd[1]==13) { assert(cmd[2]==0x01 && cmd[3]==1 && cmd[7]==192); opens++; }
    if (cmd[1]==16 && cmd[2]&0x7f)
    {
        assert(cmd[2]==0x01 && cmd[3]<2 && cmd[7]==192 && !cmd[4] && !cmd[5] && !cmd[6]);
        armed[0]=armed[1]; armed[1]=cmd[3];
        arms++;
    }
}

uint32_t *mock_rom(void)
{
    if (rom&CARD_BUSY)
    {
        uint8_t *cmd=REG_CARD_COMMAND;
        assert(cmd[0]==0xe8 || cmd[0]==0xe9 || cmd[0]==0xea || cmd[0]==0xeb || cmd[0]==0xb8);
        assert(!warm || clock_stop || (int16_t)(timer_data[2]-ready)>=0);
        assert(REG_AUXSPICNT==CARD_ENABLE);
        assert((rom&0x20406000u)==(cmd[0]==0xea?0x20404000u:0x20406000u));
        if (cmd[0]==0xea && stall_read)
        {
            stall_polls++;
            if (!clock_stop) timer_data[2]+=100;
            return &rom;
        }
        if (stall) { if (!clock_stop) timer_data[2]+=100; return &rom; }
        ops++;
        warm=true;
        if (cmd[0]==0xe8 && cmd[1]==15) abort();        // DEINIT stops the firmware
        if (cmd[0]==0xea && cmd[2]==UAC_NOTE)
        {
            assert(cmd[3]==1 && dma_cr[3]==0xa7000001 && !(dma_dest[3]&3));
            *(usb_block_t *)dma_dest[3]=note;
            rom=0;
        }
        else if (cmd[0]==0xe9 && cmd[2]==UAC_NOTE)
        {
            assert(cmd[1]==1 && !cmd[3] && cmd[6]==2 && !cmd[7] && dma_cr[3]==0xa6400001);
            note=*(const usb_block_t *)dma_src[3];
            rom=0;
        }
        else if (cmd[0]==0xb8)
        {
            assert((rom&0x7f3f0000)==0x27040000);
            REG_CARD_DATA_RD=broken?0xffffffffu:0xc00000c2u;
            rom=CARD_DATA_READY;
        }
        else if (cmd[0]==0xea) { read_block(cmd); rom=0; }
        else if (cmd[0]==0xeb)
        {
            assert((rom&0x7f3f0000)==0x27040000);
            REG_CARD_DATA_RD=pos<end ? events[pos++]:0;
            if (pos==end) REG_CARD_DATA_RD|=0x80000000u;
            if (broken || noise) { REG_CARD_DATA_RD=0xffffffffu; if (noise) noise--; }
            rom=CARD_DATA_READY;
        }
        else if (cmd[0]==0xe9 && cmd[7])
        {
            assert(!speaker_mode);
            assert(cmd[2]==0x81 && cmd[7]==192 && cmd[4]==0 && !cmd[5] && !cmd[6]);
            assert((rom&0x7f3f0000)==0x61080000);
            assert(dma_cr[3]==0xa6400001 && dma_dest[3]==(uintptr_t)&REG_CARD_DATA_RD);
            const usb_block_t *p=(const usb_block_t *)dma_src[3];
            for(int n=192;n<512;n++) assert(!p->bytes[n]);
            if (blocks>=6)
                for(int n=0;n<48;n++)
                    assert(p->pcm[n*2]==16384 && p->pcm[n*2+1]==-20000);
            else if (blocks<3) for(int n=0;n<96;n++) assert(!p->pcm[n]);
            else for (int n=0;n<48;n++)
            {
                int j=(blocks-3)*48+n;
                int gain=j<128?j:128;
                assert(p->pcm[n*2]==(16384*gain>>7) && p->pcm[n*2+1]==(-20000*gain>>7));
            }
            blocks++;
            rom=0;
        }
        else
        {
            assert((rom&0x7f3f0000)==0x20000000);
            control(cmd);
            rom=0;
        }
        timer_data[2]+=4;
        ready=(uint16_t)(timer_data[2]+work(cmd));
    }
    return &rom;
}

// First start: 4 times the ID, the note read twice, written and read back
// twice, CLEAR, INIT, the ID, ENABLE_IRQ, and one poll. Later ones: no write,
// no INIT.
enum { FIRST=14, AGAIN=11 };

static void push(uint32_t a,uint32_t b,int n)
{
    events[0]=a; events[1]=b; pos=0; end=n;
    line_cb();
    pico_usb_step();
    if (!stall) assert(pos==end && !dma_cr[3]);
}

// ---- USB_SPEAKER (endpoint 1 OUT into usb_input_t), modes 6..9 ----

static uint32_t next_stamp(uint32_t s) { return (s&~INPUT_INDEX)|((s+1)&INPUT_INDEX); }
static uint32_t epoch_of(uint32_t s) { return s&~INPUT_INDEX; }

static void check_slot(unsigned slot,unsigned k,bool silent)
{
    for (unsigned n=0;n<USB_FRAMES*2;n++)
        assert(q->samples[slot&(INPUT_COUNT-1)][n]==(silent?0:sample(k,n)));
}

static bool decoy_intact(void)
{
    const uint8_t *b=(const uint8_t *)&speaker[1];
    for (size_t i=0;i<sizeof(speaker[1]);i++) if (b[i]!=0x5a) return false;
    return true;
}

static void complete_only(uint32_t event)
{
    events[0]=event; pos=0; end=1;
    line_cb();
    pico_usb_step();
}

// A full-size packet must land in the next slot, verbatim and in order.
static void stream(unsigned count)
{
    for (unsigned i=0;i<count;i++)
    {
        if (!(i%16)) pico_usb_vblank();
        uint32_t s=q->stamp;
        unsigned r=reads,a=arms;
        push(0x3000c001,0,1);
        assert(reads==r+1 && arms==a+1 && q->stamp==next_stamp(s));
        check_slot(s,r,false);
    }
    assert(status==USB_STREAM && !timer_cr[0] && !timer_cr[1]);
}

static void speaker_start(bool enumerate)
{
    speaker_mode=1;
    memset(speaker,0x5a,sizeof(speaker));
    uint32_t base=(uint32_t)((uintptr_t)&speaker[0]-0x02000000u);
    uint32_t decoy=(uint32_t)((uintptr_t)&speaker[1]-0x02000000u);
    assert(base<0x01000000u && !(base&31) && base>=0x4000);
    spu_msg_t msg={1,(uintptr_t)rings[0],(uintptr_t)rings[1],4096,352,0};
    timer_data[2]=0xff00;
    pico_usb_init();
    // No tag mismatch, misalignment or out-of-window offset may enable USB
    // or be dereferenced (outside .test_audio this host would fault).
    const uint32_t bad[]={
        0x52000000u|base, 0x54000000u|base, 0xd3000000u|base, USB_SPEAKER|(base+4),
        USB_SPEAKER|(base+16), USB_SPEAKER, USB_SPEAKER|0x20, USB_SPEAKER|0x3fe0,
        USB_SPEAKER|(0x01000000u-(uint32_t)sizeof(usb_input_t)+32), USB_SPEAKER|0x00ffffe0u,
        USB_REQUEST^1, USB_CLOSE, 0, 0xffffffffu
    };
    for (unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)
    {
        request_cb(bad[i],NULL);
        pico_usb_step();
        // A close is always answered, so the ARM9 never waits in vain.
        if (bad[i]==USB_CLOSE) { assert(word==(uint32_t)USB_END<<28); word=0; }
        assert(!ops && !enabled && !timer_cr[2] && !word);
    }
    assert(decoy_intact() && q->stamp==0x5a5a5a5au);
    request_cb(USB_SPEAKER|base,NULL);
    // Later requests while one is pending must not retarget or reset input.
    request_cb(USB_SPEAKER|decoy,NULL);
    request_cb(USB_REQUEST,NULL);
    // The speaker never takes the SPU timers, even with a valid ring message.
    pico_usb_clock(&msg);
    assert(!timer_cr[0] && !timer_cr[1]);
    if (!enumerate) return;
    pico_usb_step();
    assert(enabled && status==USB_WAIT && ops==FIRST && timer_cr[2]==(TIMER_DIV_64|TIMER_ENABLE));
    // Garbage stamp from the ARM9 side is normalized to index 0, new epoch.
    assert(q->stamp==0x5b000000u);
    push(1,0,1);
    push(0x40000000,0x00090001,2);
    assert(status==USB_READY && !opens && !arms);
    push(0x40000001,0x010b0001,2);
    assert(status==USB_IDLE && opens==1 && arms==1 && armed[1]==0 && !reads);
    assert(epoch_of(q->stamp)!=0x5b000000u && !(q->stamp&INPUT_INDEX));
}

static void lost(unsigned old_reads,uint32_t old_epoch)
{
    assert(!enabled && !timer_cr[0] && !timer_cr[1] && !timer_cr[2] && status==USB_LOST);
    assert(reads==old_reads && epoch_of(q->stamp)!=old_epoch && !(q->stamp&INPUT_INDEX));
    unsigned old=ops,polls=stall_polls;
    pico_usb_step();
    assert(ops==old && stall_polls==polls && status==USB_LOST && decoy_intact());
}

static void child(void (*scenario)(void))
{
    fflush(stdout);
    pid_t pid=fork();
    assert(pid>=0);
    if (!pid) { scenario(); exit(0); }
    int code;
    assert(waitpid(pid,&code,0)==pid && WIFEXITED(code) && !WEXITSTATUS(code));
}

// Mode 6: thousands of packets wrap the 64-slot ring, then a clean close.
static void speaker_normal(void)
{
    speaker_start(true);
    stream(4096);
    // No packet for 30 frames: the next poll reports IDLE with the count.
    for (int i=0;i<30;i++) pico_usb_vblank();
    push(0,0,0);
    assert(status==USB_IDLE && !((word>>10)&255) && (word&1023)==(4096&1023));
    stream(1000);
    for (int i=0;i<30;i++) pico_usb_vblank();
    push(0,0,0);
    assert(status==USB_IDLE && reads==5096 && arms==5097 && (word&1023)==(5096&1023) && !((word>>10)&255));
    assert((q->stamp&INPUT_INDEX)==5096 && decoy_intact());
    for (unsigned i=0;i<INPUT_COUNT;i++) check_slot(5096-INPUT_COUNT+i,5096-INPUT_COUNT+i,false);
    uint32_t e=epoch_of(q->stamp);
    request_cb(USB_CLOSE,NULL);
    line_cb();
    pico_usb_step();
    assert(!enabled && !timer_cr[2] && status==USB_END && !dma_cr[3]);
    assert(subs[(nsubs-4)&3]==5 && subs[(nsubs-3)&3]==8 && subs[(nsubs-2)&3]==18 && subs[(nsubs-1)&3]==14);
    assert(epoch_of(q->stamp)!=e && reads==5096);
    unsigned old=ops;
    pico_usb_step();
    assert(ops==old && decoy_intact());
}

// Mode 7: a foreign DMA owner on channel 3 is never taken over.
static void dma_at_start(void)
{
    speaker_start(false);
    dma_cr[3]=DMA_BUSY;
    pico_usb_step();
    assert(!ops && !enabled && !timer_cr[2] && status==USB_LOST && dma_cr[3]==DMA_BUSY);
    assert(!(q->stamp&INPUT_INDEX) && decoy_intact());
}

static void dma_in_stream(void)
{
    speaker_start(true);
    stream(300);
    uint32_t s=q->stamp;
    unsigned a=arms;
    dma_cr[3]=DMA_BUSY;
    complete_only(0x3000c001);
    assert(dma_cr[3]==DMA_BUSY && arms==a+1);
    lost(300,epoch_of(s));
    check_slot(299,299,false);
}

// Mode 8: a stuck 0xEA read is bounded by the timer, or by the loop guard
// when the timer is frozen, and our DMA channel is released either way.
static void ea_stall(void)
{
    speaker_start(true);
    stream(300);
    uint32_t s=q->stamp;
    stall_read=1;
    complete_only(0x3000c001);
    assert(!dma_cr[3]);
    // The detach that follows finds the bus busy: refused commands, one
    // status read each, and no second wait.
    if (clock_stop) assert(stall_polls>=2048 && stall_polls<2075);
    else assert(stall_polls>=2 && stall_polls<25);
    lost(300,epoch_of(s));
}

static void ea_timeout(void) { ea_stall(); }

// Mode 9: short packets, suspend and resume, bus reset, then slot removal.
static void speaker_recover(void)
{
    speaker_start(true);
    stream(200);
    const uint32_t odd[]={0x30006401u,0x30000001u,0x301fff01u};
    for (unsigned i=0;i<3;i++)
    {
        uint32_t s=q->stamp;
        unsigned r=reads,a=arms;
        push(odd[i],0,1);
        // Never re-read a bank after a short packet: deliver silence.
        assert(reads==r && arms==a+1 && q->stamp==next_stamp(s));
        check_slot(s,0,true);
    }
    stream(10);
    uint32_t e=epoch_of(q->stamp);
    push(3,0,1);
    assert(status==USB_SLEEP && ((word>>10)&255)==3 && (word&1023)==213);
    assert(epoch_of(q->stamp)!=e && !(q->stamp&INPUT_INDEX));
    uint32_t s=q->stamp;
    unsigned r=reads,a=arms;
    int bank=armed[1];
    push(0x3000c001,0,1);
    push(0x3000c001,0,1);
    assert(reads==r && arms==a && q->stamp==s);
    push(4,0,1);
    assert(arms==a+1 && armed[1]==bank && reads==r && q->stamp==s);
    stream(100);
    assert((q->stamp&INPUT_INDEX)==100 && epoch_of(q->stamp)==epoch_of(s));
    e=epoch_of(q->stamp);
    push(1,0,1);
    assert(status==USB_HOST && epoch_of(q->stamp)!=e && !(q->stamp&INPUT_INDEX));
    push(0x40000000,0x00090001,2);
    assert(status==USB_READY);
    push(0x40000001,0x010b0001,2);
    assert(status==USB_IDLE && opens==2 && armed[1]==0);
    stream(64);
    assert(!((word>>10)&255) && decoy_intact());
    s=q->stamp;
    r=reads;
    REG_SCFG_MC=9;
    complete_only(0x3000c001);
    assert(!dma_cr[3]);
    lost(r,epoch_of(s));
}

static unsigned last(unsigned back) { return subs[(nsubs-back)&3]; }

static void quiet_frames(unsigned n)
{
    while (n--)
    {
        pico_usb_vblank();
        pos=end=0;
        pico_usb_step();
    }
}

// The SPU plays on for a millisecond and the host collects a packet.
static void millisecond(unsigned *now)
{
    timer_data[1]=(uint16_t)((uint64_t)++*now*33513982/704000);
    push(0x3000c081,0,1);
}

// Mode 10: what a failed enumeration needs from the service loop.
static void recover(void)
{
    timer_data[2]=0xff00;
    pico_usb_init();
    request_cb(USB_REQUEST,NULL);
    pico_usb_step();
    assert(enabled && status==USB_WAIT && ops==FIRST && !(word&1023));
    // No host yet: the pull-up stays on and nothing is toggled.
    quiet_frames(600);
    assert(status==USB_WAIT && nsubs==3 && !(word&1023));
    // Late hotplug. The address is committed by the card IRQ alone, as when
    // an internal SD transfer keeps the main loop away for many frames.
    push(1,0,1);
    assert(status==USB_HOST);
    push(0x40000000,0x00050025,2);
    assert(last(1)==2 && !committed);
    events[0]=0x30000080; pos=0; end=1;
    line_cb();
    assert(pos==end && last(1)==12 && committed==0x25);
    // The host stops after a reset (Windows: descriptor request failed).
    // Leave the bus, return, and report each cycle.
    for (unsigned n=1;n<=UAC_REPLUGS;n++)
    {
        push(1,0,1);
        push(3,0,1);
        assert(status==USB_WAIT);
        unsigned before=nsubs;
        quiet_frames(UAC_STUCK-1);
        assert(nsubs==before);
        quiet_frames(1);
        assert(nsubs==before+1 && last(1)==5 && status==USB_REPLUG && (word&1023)==n);
        quiet_frames((UAC_DETACH<<(n-1))-1);
        assert(nsubs==before+1 && status==USB_REPLUG);
        quiet_frames(1);
        assert(nsubs==before+3 && last(2)==14 && last(1)==4 && status==USB_WAIT && (word&1023)==n);
    }
    push(1,0,1);
    push(3,0,1);
    unsigned before=nsubs;
    quiet_frames(2000);
    assert(nsubs==before && status==USB_WAIT && (word&1023)==UAC_REPLUGS);
    // A dead cartridge: the pull-up is dropped on the way out, the cause is
    // named, and nothing else is sent until the ARM9 acknowledges.
    stall=1;
    events[0]=1; pos=0; end=1;
    line_cb();
    pico_usb_step();
    assert(status==USB_LOST && (word&511)==USB_LOST_CARD && !enabled && !timer_cr[2]);
    unsigned old=ops;
    request_cb(USB_REQUEST,NULL);
    quiet_frames(100);
    assert(ops==old && status==USB_LOST);
    // The slot does not go back to DLDI while the cartridge is silent.
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_LOST && (word&511)==(USB_LOST_CARD|USB_LOST_FINAL) && !timer_cr[2] && ops==old);
    // It answers again: retry is possible, after the detach gap.
    stall=0;
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_END && ops>old && last(1)==14 && !timer_cr[2]);
    request_cb(USB_REQUEST,NULL);
    old=ops;
    pico_usb_step();
    assert(ops==old+AGAIN && enabled && status==USB_WAIT && last(3)==17 && last(2)==14 && last(1)==4);
    // A clean release, then an immediate new session has to wait.
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_END && !enabled && last(4)==5 && last(3)==8 && last(2)==18 && last(1)==14);
    request_cb(USB_REQUEST,NULL);
    old=ops;
    unsigned frames=0;
    while (!enabled && frames<1000) { pico_usb_step(); frames++; }
    assert(frames==USB_GAP+1 && ops==old+AGAIN && status==USB_WAIT);
    // Removal is reported as such and stays closed.
    REG_SCFG_MC=9;
    events[0]=1; pos=0; end=1;
    line_cb();
    pico_usb_step();
    assert(status==USB_LOST && (word&511)==USB_LOST_SLOT && !enabled);
    old=ops;
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_LOST && (word&511)==(USB_LOST_SLOT|USB_LOST_FINAL) && ops==old);
    request_cb(USB_REQUEST,NULL);
    quiet_frames(100);
    assert(ops==old && !enabled);
}

// Mode 11: what the console sees of a cartridge that stopped for good.
static void stopped(void)
{
    timer_data[2]=0xff00;
    pico_usb_init();
    request_cb(USB_REQUEST,NULL);
    pico_usb_step();
    assert(enabled && status==USB_WAIT);
    push(1,0,1);
    push(0x40000000,0x00090001,2);
    push(0x40000001,0x010b0001,2);
    assert(status==USB_IDLE && blocks==2);
    // A few unlucky reads are not a fault.
    for (noise=3;noise;) { line_cb(); pico_usb_step(); }
    push(0x3000c081,0,1);
    assert(enabled && status==USB_IDLE && blocks==3);
    // Every command still completes, but nobody is there. The bus is quiet,
    // so only the heartbeat notices.
    broken=true;
    unsigned frames=0;
    while (status!=USB_LOST && frames<1000) { pico_usb_vblank(); pico_usb_step(); frames++; }
    assert(frames<UAC_BEAT+10 && (word&511)==USB_LOST_CARD && !enabled && !timer_cr[2]);
    // The slot stays with USB for as long as the ID is wrong.
    for (int i=0;i<3;i++)
    {
        request_cb(USB_CLOSE,NULL);
        pico_usb_step();
        assert(status==USB_LOST && (word&511)==(USB_LOST_CARD|USB_LOST_FINAL) && !timer_cr[2]);
    }
    broken=false;
    unsigned before=nsubs;
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_END && nsubs==before+4 && last(4)==5);
    // It lost power meanwhile and has seen three starts since: refused with
    // its own cause, and the slot goes back without a word on USB.
    memset(&note,0,sizeof(note));
    note.words[0]=0x4e55504d; note.words[1]=~3u; note.words[2]=3;
    before=nsubs;
    request_cb(USB_REQUEST,NULL);
    for (int i=0;i<100;i++) pico_usb_step();
    assert(status==USB_LOST && (word&511)==USB_LOST_SPENT && !enabled && nsubs==before);
    request_cb(USB_CLOSE,NULL);
    pico_usb_step();
    assert(status==USB_END && nsubs==before);
}

int main(int argc,char **argv)
{
    int mode=argc>1 ? atoi(argv[1]):0;
    if (mode==11) { stopped(); puts("USB cartridge PASS: noise tolerated, silence found by heartbeat, slot kept closed, fourth start refused"); return 0; }
    if (mode==10) { recover(); puts("USB recovery PASS: late hotplug, IRQ address commit, 3 re-attach cycles, fault cause, probe, retry gap, removal"); return 0; }
    if (mode==6) { speaker_normal(); puts("USB speaker PASS: rejected requests, 5096 OUT packets, 64-slot wrap, close"); return 0; }
    if (mode==7) { child(dma_at_start); dma_in_stream(); puts("USB speaker PASS: DMA owner kept at start and mid-stream"); return 0; }
    if (mode==8) { child(ea_timeout); clock_stop=1; ea_stall(); puts("USB speaker PASS: 0xEA timeout and frozen clock"); return 0; }
    if (mode==9) { speaker_recover(); puts("USB speaker PASS: short packets, suspend/resume, bus reset, removal"); return 0; }
    for (unsigned i=0;i<8192;i++) { rings[0][i]=16384; rings[1][i]=-20000; }
    spu_msg_t msg={1,(uintptr_t)rings[0],(uintptr_t)rings[1],4096,352,0};
    timer_data[2]=0xff00;
    pico_usb_init();
    pico_usb_clock(&msg);
    pico_usb_step();
    assert(!ops && !enabled && !timer_cr[0]);
    request_cb(USB_REQUEST,NULL);
    msg.words=1;
    pico_usb_clock(&msg);
    assert(!timer_cr[0]);
    msg.words=4096;
    pico_usb_clock(&msg);
    assert(timer_cr[0]==129 && timer_cr[1]==132 && timer_data[0]==(uint16_t)-11);
    if (mode==1) dma_cr[3]=DMA_BUSY;
    pico_usb_step();
    if (mode==1)
    {
        assert(!ops && !enabled && status==USB_LOST && dma_cr[3]==DMA_BUSY);
        assert((word&511)==USB_LOST_BUSY);
        // Nothing reached the cartridge: the slot goes back without a probe.
        request_cb(USB_CLOSE,NULL);
        pico_usb_step();
        assert(status==USB_END && !ops && !timer_cr[2] && dma_cr[3]==DMA_BUSY);
        // A foreign timer 2 owner (the radio) is refused and kept the same way.
        dma_cr[3]=0;
        timer_cr[2]=TIMER_ENABLE;
        request_cb(USB_REQUEST,NULL);
        pico_usb_step();
        assert(!ops && !enabled && status==USB_LOST && (word&511)==USB_LOST_BUSY && timer_cr[2]==TIMER_ENABLE);
        request_cb(USB_CLOSE,NULL);
        pico_usb_step();
        assert(status==USB_END && !ops && timer_cr[2]==TIMER_ENABLE);
        // Once it is free the next attempt starts normally.
        timer_cr[2]=0;
        request_cb(USB_REQUEST,NULL);
        pico_usb_step();
        assert(enabled && status==USB_WAIT && ops==FIRST);
        return 0;
    }
    assert(enabled && status==USB_WAIT && ops==FIRST);
    push(1,0,1);
    push(0x40000000,0x00090001,2);
    assert(status==USB_READY);
    push(0x40000001,0x010b0001,2);
    assert(status==USB_IDLE && blocks==2);
    // Model the foreground filling the remaining WRAM reserve.
    for (int i=0;i<8;i++) pico_usb_step();
    for(int i=0;i<4096;i++)
    {
        if (!(i%16)) pico_usb_vblank();
        timer_data[1]=(uint16_t)(((uint64_t)(i+1)*33513982)/704000);
        // Simulate a 5 ms SD callback with only card IRQs serviced.
        if (i>=2048 && i<2053)
        {
            events[0]=0x3000c081; pos=0; end=1;
            line_cb();
            assert(pos==end && !dma_cr[3]);
        }
        else
        {
            push(0x3000c081,0,1);
            if (i==2053) for (int j=0;j<6;j++) pico_usb_step();
        }
    }
    assert(blocks==4098 && waits>4096 && status==USB_STREAM);
    if (!mode)
    {
        unsigned now=4096;
        // The console plays along until it is told otherwise.
        assert(channel_volume[0]==127 && pico_usb_level()==127);
        request_cb(USB_QUIET,NULL);
        millisecond(&now);
        unsigned last=127;
        for (int i=0;i<8;i++)
        {
            pico_usb_vblank();
            assert(channel_volume[0]<last && last-channel_volume[0]<=16 && channel_volume[1]==channel_volume[0]);
            last=channel_volume[0];
            millisecond(&now);
        }
        // A new track restarts the channels at the same level.
        assert(!last && !pico_usb_level() && channel_volume[2]==55 && status==USB_STREAM);
        request_cb(USB_LOUD,NULL);
        millisecond(&now);
        for (int i=0;i<8;i++) { pico_usb_vblank(); millisecond(&now); }
        assert(channel_volume[0]==127 && channel_volume[1]==127);
        // The PC stops listening: the console is heard again by itself.
        request_cb(USB_QUIET,NULL);
        for (int i=0;i<9;i++) { millisecond(&now); pico_usb_vblank(); }
        assert(!pico_usb_level());
        for (int i=0;i<20;i++) { pico_usb_vblank(); push(0,0,0); }
        assert(status==USB_IDLE && channel_volume[0]==127);
        for (int i=0;i<9;i++) { millisecond(&now); pico_usb_vblank(); }
        assert(status==USB_STREAM && !channel_volume[0]);
    }
    if (mode==2) REG_SCFG_MC=9;
    if (mode==3 || mode==4) { stall=1; clock_stop=mode==4; }
    if (mode==5) dma_cr[3]=DMA_BUSY;
    if (!mode) request_cb(USB_CLOSE,NULL);
    else if (mode==5) { events[0]=0x3000c081; pos=0; end=1; }
    line_cb();
    pico_usb_step();
    assert(!enabled && !timer_cr[0] && !timer_cr[1] && !timer_cr[2]);
    assert(status==(mode?USB_LOST:USB_END));
    if (mode==5) assert(dma_cr[3]==DMA_BUSY);
    unsigned old=ops;
    pico_usb_step();
    assert(ops==old);
    // Any ending, also a fault, gives the console its sound back.
    for (int i=0;i<8;i++) pico_usb_vblank();
    assert(channel_volume[0]==127 && channel_volume[1]==127 && pico_usb_level()==127);
    if (!mode) puts("USB Slot-1 mock PASS: register framing, 4096 stereo events, IRQ service, timer wrap, stop");
}
