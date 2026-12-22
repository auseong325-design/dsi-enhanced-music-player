// What the ARM7 does when the ARM9 has stopped. The music ring plays on by
// itself, so a stopped ARM9 is heard as a short piece repeated for ever,
// and behind dark screens nothing shows why. Input messages nobody reads
// fill the FIFO within seconds and stop the ARM7 as well: then not even the
// power button works.
#ifndef MUSIC_WATCH_H
#define MUSIC_WATCH_H
#include <stdbool.h>
#include <stdint.h>

// VBlanks. The ARM9 counts 200 times a second, so a third of a second
// without a step is no delay. The ring has come round twice by then.
#define WATCH_STILL 20
// The ARM7 main loop sees the power button within a frame or two. It never
// does while a cartridge command waits for a card that does not answer.
#define WATCH_LEAVE 120

typedef enum { WATCH_SAME, WATCH_STOPPED, WATCH_BACK } watch_event_t;
typedef struct {
    uint32_t last;
    uint16_t still, leave;
    bool stopped;
} watch_t;

// Once per VBlank. armed: the ring plays and the ARM9 should be counting.
static inline watch_event_t watch_step(watch_t *w, bool armed, uint32_t count)
{
    if (!armed || count != w->last) w->still = 0;
    else if (w->still < WATCH_STILL) w->still++;
    w->last = count;
    bool stopped = w->still >= WATCH_STILL;
    if (stopped == w->stopped) return WATCH_SAME;
    w->stopped = stopped;
    return stopped ? WATCH_STOPPED : WATCH_BACK;
}

// Once per VBlank after the power button: true when the usual way out is
// not going to happen and the console has to restart from the interrupt.
static inline bool watch_leave(watch_t *w)
{
    return w->stopped || ++w->leave >= WATCH_LEAVE;
}
#endif
