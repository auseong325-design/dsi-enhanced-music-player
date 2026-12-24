// A song as one time-sorted byte stream. The parsers write it, the player reads it.
#ifndef MIDI_SEQ_H__
#define MIDI_SEQ_H__

#include "decoder.h"

// Each event: frames since the previous one (7 bits per byte, low bits first),
// then kind << 5 | channel, then the data. Channels 16 to 31 are port B.
enum {
    EV_OFF,             // key
    EV_ON,              // key, velocity 1..127
    EV_CC,              // number, value
    EV_PROGRAM,         // program
    EV_BEND,            // low, high
    EV_PRESSURE,        // value
    EV_POLY,            // key, value
    EV_SYSTEM,          // The channel is one of the SYS_ codes
};
enum {
    SYS_END,
    SYS_EXCLUSIVE,      // port << 7 | length, bytes after F0, without F7
    SYS_LOOP,           // Start of the loop
    SYS_BACK,           // Back to the start. passes (0: for ever)
    SYS_RESET,          // Next song of a type 2 file. One unused byte
};

typedef struct {
    uint8_t *data;
    uint32_t size, room;
    uint64_t now;               // Frame of the last event written
    uint64_t end;               // Frame of the last note
    uint32_t loop_at;           // Offset after the SYS_LOOP event
    uint64_t loop_start, loop_end;
    uint64_t fade_from;         // Already unrolled loops: the fade starts here, 0 for none
    uint8_t passes;             // Of a finite loop
    bool looped, back;
    bool failed;                // Out of memory
    bool count;                 // Only measure
    uint32_t notes;
    uint32_t channels;          // Used, one bit each
    bool mt32;                  // Program numbers are those of the MT-32
} seq_t;

// Appends an event at a frame. Earlier frames are taken as "now".
void seq_put(seq_t *q, uint64_t frame, unsigned kind, unsigned channel, unsigned a, unsigned b);
void seq_exclusive(seq_t *q, uint64_t frame, unsigned port, const uint8_t *p, unsigned n);
void seq_loop(seq_t *q, uint64_t frame);
void seq_back(seq_t *q, uint64_t frame, unsigned passes);
void seq_finish(seq_t *q, uint64_t frame);

// Ticks to frames through tempo changes, without drift.
typedef struct {
    uint64_t base;              // Q24 frames at the tick below
    uint32_t tick;
    uint64_t per;               // Q24 frames per tick
} tempo_map_t;
static inline uint64_t tempo_frame(const tempo_map_t *t, uint32_t tick)
{
    return (t->base + (tick - t->tick) * t->per + (1u << 23)) >> 24;
}
static inline void tempo_change(tempo_map_t *t, uint32_t tick, uint64_t per)
{
    t->base += (tick - t->tick) * t->per;
    t->tick = tick;
    t->per = per;
}

enum { SMF_NONE, SMF_OK, SMF_BAD };
// Parsers of a whole file in memory. SMF_NONE: some other format.
int smf_parse(const uint8_t *p, uint32_t size, seq_t *q, track_info_t *info);
int rcp_parse(const uint8_t *p, uint32_t size, seq_t *q, track_info_t *info);

#endif
