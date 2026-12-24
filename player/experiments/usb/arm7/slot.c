// Dedicated Slot-1 transport for the USB build only. Command framing
// follows the DSpico USB examples (see NOTICE). No SD or flash commands.
#include <nds.h>
#include "uac.h"
#include "pico.h"

#define BASE_FLAGS (CARD_ACTIVATE|CARD_nRESET|CARD_SEC_CMD|CARD_SEC_EN|CARD_SEC_DAT)
#define DMA_CH 3
static uint16_t start;
static bool dma_active;
static unsigned limit=2100;
static uint16_t mark,gap;

void pico_irq_budget(bool enable)
{
    limit=enable?128:2100; // 244 us per bus operation in the fast path
}

static bool expired(void)
{
    return (uint16_t)(TIMER_DATA(2)-start)>limit;
}

// The firmware runs a command inside the interrupt that received it and
// buffers one more. A third is lost without a trace, and a read that comes
// too early returns whatever is on the bus. There is no ready flag for these
// commands, so give each one the time its handler takes, with a margin.
// Timer ticks of 1.91 us.
static uint16_t pace(uint32_t command,uint32_t bytes)
{
    unsigned group=command>>24,sub=(command>>16)&255;
    if (group==0xe9) return (uint16_t)(command&1 ? 5+bytes/24:2);  // copies into the controller
    if (group!=0xe8) return 2;
    if (sub==1) return 4200;                    // PLL lock and controller reset: 8 ms
    if (sub==5) return 800;                     // a packet still on the wire: 1.5 ms
    if (sub==16) return (uint16_t)(command&0x8000 ? 5+bytes/24:4);
    return 16;
}

static bool select_command(uint32_t hi,uint32_t lo)
{
    // Not part of the time a command may take. The count bounds the wait
    // when the timer does not run.
    for (unsigned guard=80000u;(uint16_t)(TIMER_DATA(2)-mark)<gap && --guard;) { }
    gap=0;
    if ((REG_SCFG_MC&(SCFG_MC_EJECTED|SCFG_MC_PWR_MASK))!=SCFG_MC_PWR_ON ||
        (REG_ROMCTRL&CARD_BUSY)) return false;
    REG_AUXSPICNT=(REG_AUXSPICNT & ~(CARD_IRQ|CARD_SPI_ENABLE)) | CARD_ENABLE;
    for (int i=0;i<4;i++)
    {
        REG_CARD_COMMAND[i]=(uint8_t)(hi>>(24-8*i));
        REG_CARD_COMMAND[i+4]=(uint8_t)(lo>>(24-8*i));
    }
    gap=pace(hi,lo);
    start=TIMER_DATA(2);
    return true;
}

bool pico_finish(void)
{
    unsigned guard=limit==128?2048u:80000u;
    while (REG_ROMCTRL&CARD_BUSY)
        if (!--guard || expired()) break;
    if (dma_active)
    {
        REG_DMA_CR(DMA_CH)=0;
        dma_active=false;
    }
    mark=TIMER_DATA(2);
    return !(REG_ROMCTRL&CARD_BUSY) && guard && !expired();
}

bool pico_control(uint32_t command,uint32_t argument)
{
    if (((command>>24)!=0xe8 && command!=0xe9008001u) ||
        !select_command(command,argument)) return false;
    REG_ROMCTRL=BASE_FLAGS;
    return pico_finish();
}

static bool read_word(uint32_t command,uint32_t *word)
{
    if (!select_command(command,0)) return false;
    REG_ROMCTRL=BASE_FLAGS|CARD_BLK_SIZE(7)|CARD_DELAY2(4);
    unsigned guard=limit==128?2048u:80000u;
    while (!(REG_ROMCTRL&CARD_DATA_READY))
        if (!--guard || expired()) return false;
    *word=REG_CARD_DATA_RD;
    return pico_finish();
}

bool pico_dequeue(uint32_t *event) { return read_word(0xeb000000u,event); }

// The card ID is the only thing a DSpico answers with a known value. A
// command without data also "completes" when nobody is listening.
bool pico_identify(uint32_t *id) { return read_word(0xb8000000u,id); }

// OUT buffers only: requests on endpoint 0, PC audio on endpoint 1, and the
// note kept on UAC_NOTE.
// The cartridge always clocks a full block, also for a 192-byte ISO packet.
bool pico_read(unsigned ep,unsigned bank,usb_block_t *block)
{
    if ((ep>1 && ep!=UAC_NOTE) || bank>1 || !block || (REG_DMA_CR(DMA_CH)&DMA_BUSY) ||
        !select_command(0xea000000u|ep<<8|bank,0)) return false;
    dma_active=true;
    REG_DMA_SRC(DMA_CH)=(uintptr_t)&REG_CARD_DATA_RD;
    REG_DMA_DEST(DMA_CH)=(uintptr_t)block;
    REG_DMA_CR(DMA_CH)=DMA_ENABLE | DMA_START_CARD | DMA_32_BIT | DMA_REPEAT | DMA_SRC_FIX | 1;
    REG_ROMCTRL=(BASE_FLAGS&~CARD_SEC_DAT)|CARD_BLK_SIZE(1)|CARD_DELAY2(4);
    return pico_finish();
}

bool pico_write(uint32_t command,uint32_t length,const usb_block_t *block)
{
    if ((command>>24)!=0xe9 || !length || length>sizeof(*block) ||
        (REG_DMA_CR(DMA_CH)&DMA_BUSY) || !select_command(command,length)) return false;
    dma_active=true;
    REG_DMA_SRC(DMA_CH)=(uintptr_t)block;
    REG_DMA_DEST(DMA_CH)=(uintptr_t)&REG_CARD_DATA_RD;
    REG_DMA_CR(DMA_CH)=DMA_ENABLE | DMA_START_CARD | DMA_32_BIT | DMA_REPEAT | DMA_DST_FIX | 1;
    REG_ROMCTRL=BASE_FLAGS|CARD_WR|CARD_BLK_SIZE(1)|CARD_DELAY2(8);
    return true;
}
