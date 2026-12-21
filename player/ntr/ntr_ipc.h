// ARM9 <-> ARM7 commands for the DS (NTR) player.
//
// The ARM9 owns two looping PCM16 rings (left, right) in main RAM and fills
// them ahead of the play position. The ARM7 only starts/stops the two SPU
// channels and sets the master volume. Both channels start back to back
// with interrupts off, so they begin on the same sample.
//
// Every command is acknowledged with one value32 word: NTR_ACK | cmd | seq.
// The ARM9 starts its play-position timers when START is acknowledged and
// freezes them when STOP is acknowledged, so the clock follows the SPU.
#ifndef NTR_IPC_H__
#define NTR_IPC_H__

#include <stdbool.h>
#include <stdint.h>

#define NTR_FIFO            FIFO_USER_01

#define NTR_CMD_START       1   // start channels 0/1, fade master volume in
#define NTR_CMD_STOP        2   // fade master volume out, stop channels
#define NTR_CMD_VOLUME      3   // set master volume immediately (0..127)

#define NTR_ACK             0x00A70000u
#define NTR_ACK_MASK        0xFFFF0000u

#define NTR_CH_LEFT         0
#define NTR_CH_RIGHT        1

// SPU timer for one sample per mixer output (33513982 / 1024 Hz).
#define NTR_TIMER_MIXER     512

typedef struct {
    uint16_t cmd;
    uint16_t seq;           // echoed in the ack (low 8 bits)
    uint32_t left;          // ring addresses (main RAM, word aligned)
    uint32_t right;
    uint32_t words;         // ring length in 32-bit words (per channel)
    uint16_t timer;         // SOUNDxTMR = -timer
    uint8_t volume;         // master volume 0..127
    uint8_t fade;           // fade length in 1/4 ms steps (0 = immediate)
} ntr_msg_t;

// ARM7 consumes word-aligned main RAM addresses only (4 MiB on NTR, the
// mirror up to 0x02FFFFFF is accepted for DS-mode launches on a DSi).
static inline bool ntr_buffer_valid(uint32_t address, uint32_t words)
{
    return !(address & 3) && address >= 0x02000000u && address < 0x03000000u &&
           words && words <= (0x03000000u - address) / 4;
}

static inline bool ntr_start_valid(const ntr_msg_t *m)
{
    uint32_t distance = m->left > m->right ? m->left - m->right : m->right - m->left;
    return m->timer >= 128 && m->timer <= 2048 && m->words >= 256 &&
           m->words <= (1u << 20) && ntr_buffer_valid(m->left, m->words) &&
           ntr_buffer_valid(m->right, m->words) && distance >= m->words * 4 &&
           m->volume <= 127;
}

#endif // NTR_IPC_H__
