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

void pico_irq_budget(bool enable)
{
    limit=enable?128:2100; // 244 us per bus operation in the fast path
}

static bool expired(void)
{
    return (uint16_t)(TIMER_DATA(2)-start)>limit;
}

static bool select_command(uint32_t hi,uint32_t lo)
{
    if ((REG_SCFG_MC&(SCFG_MC_EJECTED|SCFG_MC_PWR_MASK))!=SCFG_MC_PWR_ON ||
        (REG_ROMCTRL&CARD_BUSY)) return false;
    REG_AUXSPICNT=(REG_AUXSPICNT & ~(CARD_IRQ|CARD_SPI_ENABLE)) | CARD_ENABLE;
    for (int i=0;i<4;i++)
    {
        REG_CARD_COMMAND[i]=(uint8_t)(hi>>(24-8*i));
        REG_CARD_COMMAND[i+4]=(uint8_t)(lo>>(24-8*i));
    }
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
    return !(REG_ROMCTRL&CARD_BUSY) && guard && !expired();
}

bool pico_control(uint32_t command,uint32_t argument)
{
    if (((command>>24)!=0xe8 && command!=0xe9008001u) ||
        !select_command(command,argument)) return false;
    REG_ROMCTRL=BASE_FLAGS;
    return pico_finish();
}

bool pico_dequeue(uint32_t *event)
{
    if (!select_command(0xeb000000u,0)) return false;
    REG_ROMCTRL=BASE_FLAGS|CARD_BLK_SIZE(7)|CARD_DELAY2(4);
    unsigned guard=limit==128?2048u:80000u;
    while (!(REG_ROMCTRL&CARD_DATA_READY))
        if (!--guard || expired()) return false;
    *event=REG_CARD_DATA_RD;
    return pico_finish();
}

// Only endpoint 1 OUT and its two physical buffers can be read. The
// cartridge always clocks a full block even for a 192-byte ISO packet.
bool pico_read(unsigned bank,usb_block_t *block)
{
    if (bank>1 || !block || (REG_DMA_CR(DMA_CH)&DMA_BUSY) ||
        !select_command(0xea000100u|bank,0)) return false;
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
