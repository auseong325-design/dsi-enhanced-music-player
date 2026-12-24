// ARM9 -> ARM7 commands for the NITRO SPU output backend.
//
// The ARM9 keeps two looping PCM16 ring buffers (left, right) in main RAM
// filled ahead of the play position; the ARM7 only starts and stops the two
// SPU channels. Both channels are started back to back with interrupts off,
// so they begin on the same sample (no inter-channel delay).
#ifndef SPU_IPC_H__
#define SPU_IPC_H__

#include <stdbool.h>
#include <stdint.h>

#define SPU_FIFO_CHANNEL    FIFO_USER_01

#define SPU_CMD_START       1
#define SPU_CMD_STOP        2
// Stop / restart the I2S clock (SNDEXCNT enable). While it is stopped the
// DSP's BTDMP transmitter can be primed; I2S always restarts with the left
// slot, so the DSP's first (left) word lands there.
#define SPU_CMD_I2S_STOP    3
#define SPU_CMD_I2S_START   4
// Reads the DSi backlight level (power management register 0x41, 0..4).
// Reply: cmd | level << 8.
#define SPU_CMD_GET_BACKLIGHT 5

// SPU channels used for the stream.
#define SPU_CH_LEFT         0
#define SPU_CH_RIGHT        1
#define SPU_RING_SAMPLES    8192u

// UI one-shots have their own FIFO and never acknowledge on the stream FIFO.
#define CUE_FIFO_CHANNEL    FIFO_USER_03
#define SPU_CH_CUE          2
#define SPU_TIMER_CUE       704
#define SPU_CUE_WORDS       6144        // a second and more; the start has the longest one
#define SPU_CUE_VOLUME      64
// volume 0 stops the cue. A volume without a source is for the one that plays.
typedef struct {
    uint32_t source;
    uint16_t words, volume;
} spu_cue_t;

// Timer for 33513982 / 704 Hz, the DSi I2S rate in 47 kHz mode: exactly one
// SPU sample per I2S frame, so the SPU never resamples.
#define SPU_TIMER_47K       352

typedef struct {
    uint32_t cmd;
    uint32_t left;          // Ring buffer addresses (main RAM, word aligned)
    uint32_t right;
    uint32_t words;         // Ring length in 32-bit words
    uint32_t timer;         // SOUNDxTMR = -timer
    uint32_t beat;          // Counts the ARM9 fill IRQs (watch.h), 0 = none
} spu_msg_t;

// ARM7 consumes physical, word-aligned addresses in TWL main RAM. Keep
// bounds checks in units of words to avoid overflowing address + byte count.
static inline bool spu_buffer_valid(uint32_t address, uint32_t words)
{
    return !(address & 3) && address >= 0x02000000u && address < 0x03000000u &&
           words && words <= (0x03000000u - address) / 4;
}

static inline bool spu_cue_valid(const spu_cue_t *cue)
{
    if (!cue->source && !cue->words) return cue->volume <= SPU_CUE_VOLUME;
    return cue->volume && cue->volume <= SPU_CUE_VOLUME && cue->words >= 2 && cue->words <= SPU_CUE_WORDS &&
           spu_buffer_valid(cue->source, cue->words);
}

static inline bool spu_stream_valid(const spu_msg_t *m)
{
    uint32_t distance = m->left > m->right ? m->left - m->right : m->right - m->left;
    return m->timer == SPU_TIMER_47K && m->words == SPU_RING_SAMPLES / 2 &&
           (!m->beat || spu_buffer_valid(m->beat, 1)) &&
           spu_buffer_valid(m->left, m->words) && spu_buffer_valid(m->right, m->words) &&
           distance >= SPU_RING_SAMPLES * 2;
}

#endif // SPU_IPC_H__
