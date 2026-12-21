// Host-side stand-ins for the Teak hardware used by teak/source/main.c.
#ifndef TEAK_MOCK_H__
#define TEAK_MOCK_H__

#include <stdint.h>

#include "audio_ipc.h"

extern volatile uint16_t mock_ctrl[CTRL_WORDS];
extern volatile int16_t mock_ring[RING_WORDS];

#define CTRL_REF(k) (mock_ctrl[k])
#define RING_REF(k) (mock_ring[k])

int mock_fifo_full(void);
void mock_fifo_write(int16_t v);
int mock_dma_start(uint32_t src, uint16_t dst_word, uint16_t words);
int mock_dma_busy(void);

#define HW_FIFO_FULL()      mock_fifo_full()
#define HW_FIFO_WRITE(v)    mock_fifo_write(v)
#define HW_FIFO_STAT()      0
#define HW_DMA_START(src, dst_word, words) mock_dma_start((src), (dst_word), (words))
#define HW_DMA_BUSY()       mock_dma_busy()
#define HW_DMA_DONE()       ((void)0)
#define HW_TIMER_INIT()     ((void)0)
#define HW_TIMER_READ()     0u
#define HW_FIFO_EMPTY()     0

#endif // TEAK_MOCK_H__
