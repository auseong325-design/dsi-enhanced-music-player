// Presses that begin and end between two looks at the buttons, during a save
// or a large picture: scanKeys() never shows them. The interrupt that brings
// the buttons once a frame sees them, and the next look hands them on: as a
// press, and one look later as its release, because some things that a press
// starts only end with one. Not the stylus, whose place is gone, nor the lid.
#ifndef MUSIC_PRESSES_H
#define MUSIC_PRESSES_H
#include <stdint.h>

typedef struct {
    uint32_t last, went;        // what the interrupt saw last; what went down since the last look
    uint32_t down, up;          // the short presses of this look, the releases of those before
    unsigned frames;            // since the last look
} presses_t;

static inline void presses_frame(presses_t *p, uint32_t now)
{
    p->went |= now & ~p->last;
    p->last = now;
    p->frames++;
}

// down, held: what scanKeys() has just found.
static inline void presses_look(presses_t *p, uint32_t down, uint32_t held)
{
    // Within one frame only a bouncing contact comes and goes.
    const uint32_t lost = p->frames < 2 ? 0 : p->went & ~(down | held);
    p->up = p->down & ~(down | held | lost);
    p->down = lost;
    p->last = held;             // what this look has seen is not seen again
    p->went = p->frames = 0;
}

uint32_t presses_down(void), presses_up(void);     // of the last scanKeys()
// The buttons, the stylus and the lid at this moment, for long work that ends
// at a new press. keysCurrent() of libnds has X, Y, the stylus and the lid
// only as the last scanKeys() found them.
uint32_t presses_now(void);
void presses_forget(void);                          // those down were meant for a screen that is gone
#endif
