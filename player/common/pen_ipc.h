// The stylus while drawing. The ARM7 normally sends one position per frame,
// and the ARM9 sees only the last one: a busy frame loses the way in
// between and the line gets corners. While a drawing page is open the ARM7
// puts every reading into this ring: one or two a frame on a DSi, five on a
// DS (arm7/source/pen.c). The toys ask for even steps instead: 240 positions
// a second, whether the stylus is down or not, without the raw values.
#ifndef MUSIC_PEN_IPC_H
#define MUSIC_PEN_IPC_H
#include <stdint.h>

#define PEN_FIFO_CHANNEL FIFO_USER_04   // value32: address of the ring, plus PEN_EVEN for the toys, 0 = off
#define PEN_EVEN 1u

enum { PEN_RING = 128, PEN_DOWN = 0x8000, PEN_FAINT = 0x4000 };

typedef struct { uint16_t rawx, rawy, px, py; } pen_raw_t;      // px & (PEN_DOWN | PEN_FAINT)
typedef struct {
    volatile uint32_t head;             // samples written since the start
    volatile uint32_t per;              // readings a frame
    uint32_t pad[6];
    volatile pen_raw_t s[PEN_RING];
} pen_ring_t;

static inline int pen_ring_valid(uint32_t a)
{
    return !(a & 31) && a >= 0x02000000 && a <= 0x03000000 - sizeof(pen_ring_t);
}

#endif
