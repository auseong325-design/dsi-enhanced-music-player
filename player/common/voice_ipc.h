// The voice page and the camera's shutter. Sound of their own plays beside
// the music's two channels, so that the queue, its buffer and the position
// stay as they are.
//
// The microphone of the DSi. The ARM7 lets its NDMA copy the microphone's
// FIFO into a ring in main RAM, half a ring at a time (seconds). It does not
// know how far a copy has come: the ARM9 puts a mark into every word it has
// read, two samples from end to end that are rare in any sound, and sees by
// it where the new ones end (mic_ring_come). Without NDMA the ARM7 empties the FIFO in the
// microphone's own interrupt.
#ifndef MUSIC_VOICE_IPC_H
#define MUSIC_VOICE_IPC_H
#include <stdint.h>

#define VOICE_FIFO_CHANNEL FIFO_USER_05     // value32: address of the mic_ring_t, 0 = off; data: voice_play_t

#define MIC_MARK 0x80007fffu
enum { MIC_WORDS = 65536 };             // 2.75 s; two samples a word, 47605 Hz
enum { MIC_OFF, MIC_WARM, MIC_RUNS, MIC_NONE };
enum { MIC_BY_NDMA, MIC_BY_IRQ };

typedef struct {
    // Written by the ARM9 before it sends the address.
    uint32_t mode, gain;                // MIC_BY_*; 0.5 dB steps, 0..119
    uint32_t pad0[6];
    // Written by the ARM7.
    volatile uint32_t state;
    volatile uint32_t lost;             // the FIFO ran over: a gap of a millisecond or so
    volatile uint32_t halves;           // copies finished
    uint32_t pad1[5];
    volatile uint32_t data[MIC_WORDS];
} mic_ring_t;

static inline int mic_ring_valid(uint32_t a)
{
    return !(a & 31) && a >= 0x02000000 && a <= 0x03000000 - sizeof(mic_ring_t);
}

// Whether the eight words from at (a multiple of 8) have come. Sound that fills
// the numbers, as blowing does, can end them with the mark itself: then the
// eight behind them show that the copy went on.
static inline int mic_ring_come(const volatile uint32_t *data, uint32_t at)
{
    if (data[at + 7] != MIC_MARK) return 1;
    for (uint32_t i = 8; i < 16; i++) if (data[(at + i) & (MIC_WORDS - 1)] != MIC_MARK) return 1;
    return 0;
}

// 16 bit samples at 47605 Hz on both sides. words 0 = stop.
enum { VOICE_CH_LEFT = 3, VOICE_CH_RIGHT = 4 };
typedef struct { uint32_t source, words; uint16_t volume, loop; } voice_play_t;

static inline int voice_play_valid(const voice_play_t *p)
{
    return !(p->source & 3) && p->source >= 0x02000000 && p->source < 0x03000000 && p->volume <= 127 &&
           p->words <= (0x03000000 - p->source) / 4 && p->words < 0x200000;
}

#endif
