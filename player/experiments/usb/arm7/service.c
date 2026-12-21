// While the main loop computes the FIR or services storage, the card IRQ
// can rotate one ready packet. No input sampling, FIR or control
// request handling in that IRQ. ARM7 WRAM bounds the extra audio delay.
#include <nds.h>
#include <string.h>
#include "pico.h"
#include "uac.h"
#include "input.h"

static volatile bool requested, wake, clocked, arming;
static volatile unsigned epoch, ticks;
static const volatile int16_t *volatile left;
static const volatile int16_t *volatile right;
static uint32_t last_update, last_progress, observed;
static volatile uint32_t seen, peak;
static volatile bool running, failed;
static uac_t device;
static volatile usb_input_t *volatile input;
static mirror_t mirror;

static void request(u32 word,void *unused)
{
    (void)unused;
    if (word==USB_CLOSE) { requested=arming=false; return; }
    if (requested || running || failed) return;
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
    uint32_t packed=state<<28 | (peak>1023?1023:peak)<<18 | errors<<10 | (device.packets&1023);
    fifoSendValue32(PICO_CHANNEL,packed);
    last_update=ticks;
}

void pico_usb_exit(void)
{
    idle=false;
    if (running)
    {
        irqDisable(IRQ_CARD_LINE);
        if (!failed) uac_stop(&device);
        TIMER_CR(2)=0;
        running=false;
    }
    pico_usb_clock(NULL);
    if (requested || failed) report(failed?USB_LOST:USB_END);
}

static void fail(void)
{
    pico_resync();
    failed=true;
    pico_usb_exit();
}

void pico_usb_step(void)
{
    if (urgent_fault) { urgent_fault=false; fail(); return; }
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
        // Timer 3 is the SDK real-time clock. Never take a busy DMA channel.
        if ((TIMER_CR(2)&TIMER_ENABLE) || (REG_DMA_CR(3)&DMA_BUSY))
        {
            fail();
            return;
        }
        TIMER_DATA(2)=0;
        TIMER_CR(2)=TIMER_DIV_64 | TIMER_ENABLE;
        running=true;
        irqSet(IRQ_CARD_LINE,irq_line);
        irqEnable(IRQ_CARD_LINE);
        if (!uac_start(&device,input!=NULL)) { fail(); return; }
        wake=true;
        report(USB_WAIT);
    }

    // A VBlank poll also recovers a missed card edge. Limit a burst so
    // power, input and shutdown events are still served under USB load.
    int old=enterCriticalSection();
    static unsigned polled;
    bool due=wake;
    if (polled!=ticks)
    {
        // Do not compete with the card IRQ at the VBlank boundary.
        if (!idle || (observed==device.packets && ticks-last_progress>1)) due=true;
        polled=ticks;
    }
    if (due) idle=false;
    wake=false;
    leaveCriticalSection(old);
    bool again=due;
    for (int n=0;n<4 && again && requested;n++)
    {
        uint16_t start=TIMER_DATA(2);
        bool was_streaming=device.alt;
        if (!uac_event(&device,&again)) { fail(); return; }
        uint16_t elapsed=TIMER_DATA(2)-start;
        if (was_streaming && elapsed>peak) peak=elapsed;
    }
    if (again) wake=true;
    if (observed!=device.packets) { observed=device.packets; last_progress=ticks; }
    unsigned state=device.suspended?USB_SLEEP:!device.cfg?USB_WAIT:!device.alt?USB_READY:
        ((!input && !clocked) || !device.packets || ticks-last_progress>6)?USB_IDLE:USB_STREAM;
    static unsigned previous;
    if (previous!=state || ticks-last_update>=30) { previous=state; report(state); }
    __asm__ volatile("" ::: "memory");
    idle=device.alt && device.pending && !device.suspended && !wake;
    if (wake || prepare()) return;
    if (!wake) swiIntrWait(INTRWAIT_KEEP_FLAGS,IRQ_CARD_LINE|IRQ_VBLANK|IRQ_RECV_FIFO);
}

void pico_usb_vblank(void) { ticks++; }
