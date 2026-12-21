// Hardware access used by the DSP output stage. On the Teak these map to
// libteak registers; the host test (HOST_TEST) supplies mocks.
#ifndef DSP_HW_H__
#define DSP_HW_H__

#ifdef HOST_TEST
#include "teak_mock.h"
#else
#include <teak/teak.h>

// Shared memory is addressed with integer arithmetic, never pointer
// indexing. The Teak LLVM backend treats uint16_t as 2 address units when it
// folds a constant index (P[1] -> [base+2]) but not for variable indices
// (P[i] -> [base+i]), while the hardware is word-addressed. Integer address
// arithmetic followed by a cast is always emitted correctly (as in the
// BlocksDS fifo_transfers example).
#define CTRL_REF(k) (*(volatile uint16_t *)(IPC_CTRL_ADDR + (uint16_t)(k)))
#define RING_REF(k) (*(volatile int16_t *)(IPC_RING_ADDR + (uint16_t)(k)))

#define HW_FIFO_FULL()      btdmpTransmitFifoFull(0)
#define HW_FIFO_WRITE(v)    (REG_BTDMP_TRANSMIT_FIFO_DATA(0) = (v))
#define HW_FIFO_STAT()      REG_BTDMP_TRANSMIT_FIFO_STAT(0)
// Bit 4 is "FIFO empty" (GBATEK). libteak calls it NOT_EMPTY, but the status
// read on hardware while the FIFO was full was 000Ah (bit 3 set, bit 4 clear),
// which matches GBATEK.
#define HW_FIFO_EMPTY()     ((REG_BTDMP_TRANSMIT_FIFO_STAT(0) & BIT(4)) != 0)

// ARM9 main RAM -> DSP data memory copy on DMA channel 1 (channel 0 serves
// the APBP FIFO) through AHBM channel 1.
#define DSP_DMA_CHANNEL     1
#define DSP_AHBM_CHANNEL    1

// Starts the copy; returns 0 when started, -1 if the AHBM is still busy
// (retry on the next loop pass). Same channel setup as libteak's
// dmaTransferArm9ToDspAsync(), except:
// - the AHBM uses single transfers, as GBARunner2's shipped DSP audio does
//   (cfg 0x10 / 0x200); libteak uses undefined-length INCR bursts;
// - it refuses to start while the AHBM queue is busy, like libteak's
//   synchronous version (the async one doesn't check).
// The caller guarantees <= 512 words within one 1 KB page of ARM9 memory.
static inline int hw_dma_start(uint32_t src, uint16_t dst_word, uint16_t words)
{
    if (ahbmIsBusy())
        return -1;
    ahbmResetChannel(DSP_AHBM_CHANNEL);

    REG_DMA_CHANNEL_SEL = DSP_DMA_CHANNEL;
    REG_DMA_CH_SRC_LO = src & 0xFFFF;
    REG_DMA_CH_SRC_HI = src >> 16;
    REG_DMA_CH_DST_LO = dst_word;
    REG_DMA_CH_DST_HI = 0;
    REG_DMA_CH_DIM0_LEN = words;
    REG_DMA_CH_DIM1_LEN = 1;
    REG_DMA_CH_DIM2_LEN = 1;
    REG_DMA_CH_DIM0_SRC_STEP = 2;   // bytes on the ARM side
    REG_DMA_CH_DIM1_SRC_STEP = 1;
    REG_DMA_CH_DIM2_SRC_STEP = 1;
    REG_DMA_CH_DIM0_DST_STEP = 1;   // words on the DSP side
    REG_DMA_CH_DIM1_DST_STEP = 1;
    REG_DMA_CH_DIM2_DST_STEP = 1;
    REG_DMA_CH_XFER_CONFIG = DMA_CH_XFER_CONFIG_SRC_ARM_AHBM | DMA_CH_XFER_CONFIG_DST_DSP_DATA
                           | DMA_CH_XFER_CONFIG_RW_SIMULTANEOUS | DMA_CH_XFER_SPEED_SLOWEST;
    REG_DMA_CH_UNK_81DC = 0x300;

    ahbmConfigChannel(DSP_AHBM_CHANNEL, AHBM_CH_CFG1_SIZE_16BIT | AHBM_CH_CFG1_BURST_SINGLE,
                      AHBM_CH_CFG2_READ | AHBM_CH_CFG2_USUALLY_ONE,
                      AHBM_CH_CFG_DMA_CONNECT_CH(DSP_DMA_CHANNEL));

    REG_DMA_CH_CONTROL = DMA_CH_CONTROL_START;
    return 0;
}
#define HW_DMA_START(src, dst_word, words) hw_dma_start((src), (dst_word), (words))

// Free-running down-counter for loop timing: 16 cycles per tick.
#define HW_TIMER_INIT() \
    timerStart(0, TMR_CONTROL_PRESCALE_16 | TMR_CONTROL_MODE_RELOAD | TMR_CONTROL_UNPAUSE \
                  | TMR_CONTROL_UNFREEZE_COUNTER | TMR_CONTROL_CLOCK_INTERNAL \
                  | TMR_CONTROL_AUTOCLEAR_OFF, 0xFFFFFFFF)
#define HW_TIMER_READ() timerRead(0)
#define HW_DMA_DONE()       ahbmResetChannel(DSP_AHBM_CHANNEL)
// Busy = the channel's Start flag (MMIO 8184h). GBATEK: the hardware clears
// it when the transfer ends, and it is set by the start command itself, so it
// can't report a just-started copy as finished. libteak's
// dmaTransferIsRunning() uses the Size2 End flag (818Ch) instead, whose
// clearing on a new start is undocumented; a stale End flag would let the
// ring advance over data that hasn't arrived yet.
#define HW_DMA_BUSY()       ((REG_DMA_START & BIT(DSP_DMA_CHANNEL)) != 0)
#endif

#endif // DSP_HW_H__
