// While the main loop computes the FIR or services storage, the card IRQ
// can rotate one ready packet. No input sampling, FIR or control
// request handling in that IRQ. ARM7 WRAM bounds the extra audio delay.
#include <nds.h>
#include <string.h>
#include "pico.h"
#include "uac.h"
#include "input.h"

static volatile bool requested, wake, clocked, arming, closing;
static volatile unsigned epoch, ticks;
static const volatile int16_t *volatile left;
static const volatile int16_t *volatile right;
static uint32_t last_update, last_progress, observed;
static volatile uint32_t seen, peak;
static volatile bool running, failed;
// The mirror reads the rings in main RAM, before the channel volume. So the
// console can fall silent while the PC goes on receiving full scale.
static volatile bool hush, quiet;
static volatile uint8_t level = 127;
static uint32_t released;
static bool cooling, touched;
static uint16_t cause;
static uac_t device;
static volatile usb_input_t *volatile input;
static mirror_t mirror;

static void request(u32 word,void *unused)
{
    (void)unused;
    // A close also acknowledges a fault: the main loop answers with USB_END
    // once Slot-1 may go back to the ARM9, or USB_LOST when it may not.
    if (word==USB_QUIET || word==USB_LOUD) { hush=word==USB_QUIET; return; }
    if (word==USB_CLOSE) { requested=arming=false; closing=true; return; }
    if (requested || running || failed || closing) return;
    if (word==USB_CLOCK) { arming=true; return; }
    if (word==USB_REQUEST) input=NULL;
    else
    {
        // A tagged main-RAM offset is supplied by our own ARM9 *before*
        // enabling USB. No device or host bytes participate in addressing.
        unsigned offset=word&0x00ffffffu;
        if ((word&0xff000000u)!=USB_SPEAKER || (offset&31) ||
            offset<0x4000 || offset>0x01000000u-sizeof(*input)) return;
        input=(volatile usb_input_t *)(uintptr_t)(0x02000000u+offset);
    }
    arming=false;
    requested=true;
}

enum { RESERVE=8 };
static volatile bool idle,urgent_fault,primed;
static volatile uint32_t put,get,empty;
static volatile uint16_t reference;
static int16_t pending[RESERVE][USB_FRAMES*2] __attribute__((aligned(4)));

static void irq_line(void)
{
    if (idle && requested)
    {
        idle=false;
        bool more;
        uint16_t start=TIMER_DATA(2);
        pico_irq_budget(true);
        bool ok=uac_rearm(&device,&more);
        pico_irq_budget(false);
        uint16_t elapsed=TIMER_DATA(2)-start;
        if (elapsed>peak) peak=elapsed;
        if (!ok) urgent_fault=true;
        if (ok && !more) { idle=true; return; }
    }
    wake=true;
}

void pico_usb_init(void)
{
    fifoSetValue32Handler(PICO_CHANNEL,request,NULL);
}

void pico_usb_clock(const spu_msg_t *m)
{
    if (clocked)
    {
        TIMER_CR(0)=TIMER_CR(1)=0;
        clocked=false;
        epoch++;
    }
    if (failed || !(requested || arming) || input || !m || m->words!=USB_RING/2 || m->timer!=SPU_TIMER_47K ||
        m->left<0x02000000u || m->right<0x02000000u ||
        m->left>0x03000000u-USB_RING*2 || m->right>0x03000000u-USB_RING*2 ||
        ((m->left|m->right)&3) || ((TIMER_CR(0)|TIMER_CR(1))&TIMER_ENABLE)) return;
    left=(const volatile int16_t *)(uintptr_t)m->left;
    right=(const volatile int16_t *)(uintptr_t)m->right;
    TIMER_DATA(0)=(uint16_t)-11; // 704 bus cycles per stereo sample
    TIMER_DATA(1)=0;
    TIMER_CR(1)=TIMER_CASCADE|TIMER_ENABLE;
    TIMER_CR(0)=TIMER_DIV_64|TIMER_ENABLE;
    epoch++;
    clocked=true;
}

void pico_resync(void)
{
    primed=false;
    mirror.locked=false;
    get=put;
    if (input) input_reset(input);
}

void pico_receive(const int16_t *pcm)
{
    if (input && requested) input_packet(input,pcm);
}

// Only consume published data. If a stall exceeds the reserve, send
// silence and let the producer relock instead of replaying a stale bank.
void pico_render(int16_t *pcm)
{
    reference=TIMER_DATA(1);
    if (get==put || epoch!=seen)
    {
        // Initial silence at SET_INTERFACE and clock restart is intentional.
        if (primed && clocked && epoch==seen) empty++;
        memset(pcm,0,USB_PACKET);
        return;
    }
    __asm__ volatile("" ::: "memory");
    memcpy(pcm,pending[get%RESERVE],USB_PACKET);
    primed=true;
    get++;
}

static bool prepare(void)
{
    if (input || !device.alt || device.suspended || !clocked) return false;
    int old=enterCriticalSection();
    unsigned snapshot=epoch;
    if (seen!=snapshot)
    {
        seen=snapshot;
        pico_resync();
    }
    unsigned count=put-get;
    uint16_t head=reference;
    const volatile int16_t *l=left,*r=right;
    leaveCriticalSection(old);
    if (count>=RESERVE) return false;
    // Keep a fixed delay relative to the last USB frame even when
    // several reserve slots are filled back to back after an SD read.
    unsigned back=(RESERVE-1-count)*USB_FRAMES*USB_STEP;
    mirror_render(&mirror,l,r,head-((back+32768)>>16),pending[put%RESERVE]);
    old=enterCriticalSection();
    __asm__ volatile("" ::: "memory");
    if (epoch==snapshot) put++;
    bool more=put-get<RESERVE;
    leaveCriticalSection(old);
    return more;
}

static void report(unsigned state)
{
    unsigned errors=mirror.resets+device.short_packets+empty;
    if (errors>255) errors=255;
    // Before a configuration there are no packets to count: report how
    // often the device had to detach and attach again instead.
    unsigned count=state==USB_WAIT || state==USB_HOST || state==USB_REPLUG?
                   device.replugs:device.packets&1023;
    uint32_t packed=state<<28 | (peak>1023?1023:peak)<<18 | errors<<10 | count;
    if (state==USB_LOST) packed=state<<28 | cause;
    fifoSendValue32(PICO_CHANNEL,packed);
    last_update=ticks;
}

static bool slot_ready(void)
{
    return (REG_SCFG_MC&(SCFG_MC_EJECTED|SCFG_MC_PWR_MASK))==SCFG_MC_PWR_ON;
}

// Detach from the host on every way out, including a fault: the pull-up
// must not outlive the code that answers endpoint 0.
static void shut(void)
{
    idle=quiet=false;
    if (running)
    {
        irqDisable(IRQ_CARD_LINE);
        uac_stop(&device);
        TIMER_CR(2)=0;
        running=false;
        released=ticks;
        cooling=true;
    }
    pico_usb_clock(NULL);
}

void pico_usb_exit(void)
{
    bool live=requested || running;
    shut();
    requested=arming=false;
    if (live || failed) report(failed?USB_LOST:USB_END);
}

static void fail(unsigned why)
{
    pico_resync();
    if (why==USB_LOST_CARD && device.spent) why=USB_LOST_SPENT;
    cause=(uint16_t)(slot_ready()?why:USB_LOST_SLOT);
    failed=true;
    touched=running;    // a refusal before the first command left the card alone
    shut();
    requested=arming=false;
    report(USB_LOST);
}

// The ARM9 asked to end or to retry. On a cartridge that stopped answering
// a DLDI read hangs or, worse, succeeds with whatever is on the bus. So once
// a session has sent anything, the slot only goes back to a cartridge that
// identifies itself.
static void finish(void)
{
    if (running) touched=true;
    shut();
    closing=false;
    input=NULL;
    bool clean=slot_ready();
    if (touched)
    {
        clean=slot_ready() && !(TIMER_CR(2)&TIMER_ENABLE);
        if (clean)
        {
            TIMER_DATA(2)=0;
            TIMER_CR(2)=TIMER_DIV_64 | TIMER_ENABLE;
            clean=uac_probe();
            TIMER_CR(2)=0;
        }
    }
    if (!clean) cause=(uint16_t)((slot_ready()?USB_LOST_CARD:USB_LOST_SLOT)|USB_LOST_FINAL);
    failed=!clean;
    if (clean) { cause=0; touched=false; }
    report(clean?USB_END:USB_LOST);
}

void pico_usb_step(void)
{
    if (urgent_fault) { urgent_fault=false; fail(USB_LOST_CARD); return; }
    if (closing)
    {
        finish();
        return;
    }
    if (failed || !requested)
    {
        if (running)
        {
            pico_usb_exit();
            report(USB_END);
        }
        swiWaitForVBlank();
        return;
    }
    if (!running)
    {
        // The host has to see the previous device leave before the next one
        // arrives, also when only the USB identity changes.
        if (cooling && ticks-released<USB_GAP)
        {
            swiWaitForVBlank();
            return;
        }
        cooling=false;
        if (!slot_ready()) { fail(USB_LOST_SLOT); return; }
        // Timer 3 is the SDK real-time clock. Never take a busy DMA channel.
        if ((TIMER_CR(2)&TIMER_ENABLE) || (REG_DMA_CR(3)&DMA_BUSY))
        {
            fail(USB_LOST_BUSY);
            return;
        }
        TIMER_DATA(2)=0;
        TIMER_CR(2)=TIMER_DIV_64 | TIMER_ENABLE;
        running=true;
        peak=0;
        irqSet(IRQ_CARD_LINE,irq_line);
        irqEnable(IRQ_CARD_LINE);
        if (!uac_start(&device,input!=NULL)) { fail(USB_LOST_CARD); return; }
        wake=true;
        report(USB_WAIT);
    }

    // A VBlank poll also recovers a missed card edge. Limit a burst so
    // power, input and shutdown events are still served under USB load.
    int old=enterCriticalSection();
    static unsigned polled;
    bool due=wake,watch=false;
    if (polled!=ticks)
    {
        // Do not compete with the card IRQ at the VBlank boundary.
        if (!idle || (observed==device.packets && ticks-last_progress>1)) due=true;
        polled=ticks;
        // The watchdog sends commands: keep the card IRQ out. It rests
        // while packets move, they prove the same.
        watch=!device.cfg || ticks-last_progress>6;
        if (watch) idle=false;
    }
    if (due) idle=false;
    wake=false;
    leaveCriticalSection(old);
    if (watch && !uac_watch(&device)) { fail(USB_LOST_CARD); return; }
    bool again=due;
    for (int n=0;n<4 && again && requested;n++)
    {
        uint16_t start=TIMER_DATA(2);
        bool was_streaming=device.alt;
        if (!uac_event(&device,&again)) { fail(USB_LOST_CARD); return; }
        uint16_t elapsed=TIMER_DATA(2)-start;
        if (was_streaming && elapsed>peak) peak=elapsed;
    }
    if (again) wake=true;
    if (observed!=device.packets) { observed=device.packets; last_progress=ticks; }
    unsigned state=device.detached?USB_REPLUG:
        !device.cfg?(device.host && !device.suspended?USB_HOST:USB_WAIT):
        device.suspended?USB_SLEEP:!device.alt?USB_READY:
        ((!input && !clocked) || !device.packets || ticks-last_progress>6)?USB_IDLE:USB_STREAM;
    quiet=hush && !input && state==USB_STREAM;
    static unsigned previous;
    if (previous!=state || ticks-last_update>=30) { previous=state; report(state); }
    __asm__ volatile("" ::: "memory");
    idle=uac_urgent(&device) && !wake;
    if (wake || prepare()) return;
    if (!wake) swiIntrWait(INTRWAIT_KEEP_FLAGS,IRQ_CARD_LINE|IRQ_VBLANK|IRQ_RECV_FIFO);
}

unsigned pico_usb_level(void) { return level; }

void pico_usb_vblank(void)
{
    ticks++;
    // Eight frames from full volume to silence and back: no click.
    unsigned to=quiet?0:127,now=level;
    if (now==to) return;
    now=to>now?(to-now>16?now+16:to):(now-to>16?now-16:to);
    level=(uint8_t)now;
    SCHANNEL_VOL(SPU_CH_LEFT)=level;
    SCHANNEL_VOL(SPU_CH_RIGHT)=level;
}
