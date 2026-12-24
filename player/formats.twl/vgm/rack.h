// The sound chips of a song and their mix, for the VGM player and the emulated
// machines of ../gme.
#ifndef CHIP_RACK_H__
#define CHIP_RACK_H__

#include "chips.h"

enum {
    MAX_UNITS = 24,
    SKIP = 8 * MIX_FRAMES,      // Frames at once without sound, at most 2048
    WARM = 16 * MIX_FRAMES,     // Frames rendered before a seek point
};

typedef struct unit {
    const chip_ops_t *ops;
    void *state;
    stream_t *stream;           // NULL: the chip draws steps
    struct unit *lead, *next;   // The first and the next of the chips on this stream
    uint32_t gain;
    uint32_t at;                // Time in this block it has reached
    rom_t rom, rom2;
} unit_t;

typedef struct {
    unit_t units[MAX_UNITS];
    int count;
    bool steps;                 // Has a chip that draws steps
    mix_t *mix;
    int32_t mean[2];
    int32_t bus[BUSES - 1][STREAM_CHUNK];   // Samples of one chip, silent between uses
} rack_t;

// Gives a chip the stream s, or that of an earlier one that is as fast and as
// loud. After rack_t.units is complete up to the chip.
void rack_stream(rack_t *r, unit_t *u, stream_t *s, uint32_t rate, uint32_t out_rate, bool stereo, uint32_t gain);
// Runs one chip up to time t of the block.
void rack_sync(rack_t *r, unit_t *u, uint32_t t, bool sound);
// Runs all chips to the end of a block of n frames. With sound at most
// MIX_FRAMES, else SKIP.
void rack_run(rack_t *r, int n, bool sound);
// The sum of all chips after that.
void rack_mix(rack_t *r, int16_t (*out)[2], int n);
// A snapshot of the states also needs how far the streams are ahead.
void rack_keep(const rack_t *r, uint16_t *have);
void rack_seek(rack_t *r, uint64_t frame, const uint16_t *have);
// Sound after a part without: call rack_clear, then rack_settle with each of
// the WARM / MIX_FRAMES blocks that nobody hears.
void rack_clear(rack_t *r);
void rack_settle(rack_t *r, const int16_t (*block)[2], int done);

static inline void rack_write(rack_t *r, int i, uint32_t t, bool sound, unsigned port, unsigned reg, unsigned data)
{
    unit_t *u = r->units + i;
    if (!u->ops->lazy) rack_sync(r, u, t, sound);
    u->ops->write(u->state, sound ? r->mix : NULL, t, port, reg, data);
}

// How loud all voices are now. Returns their number.
unsigned rack_levels(const rack_t *r, uint8_t level[DECODER_LEVELS]);

enum { ALIGN = 7 };
static inline uint32_t aligned(uint32_t n) { return (n + ALIGN) & ~ALIGN; }

#endif
