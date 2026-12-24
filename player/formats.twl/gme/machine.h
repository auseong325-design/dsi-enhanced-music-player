// A console or computer that plays songs with a program of its own on the
// sound chips of ../vgm. gme.c does everything but the machine itself.
#ifndef MACHINE_H__
#define MACHINE_H__

#ifdef __cplusplus
#include <stdint.h>
#ifndef _Static_assert
#define _Static_assert static_assert
#endif
extern "C" {
#endif

#include "rack.h"
#include "decoder.h"
#include "tags.h"

typedef struct machine machine_t;

typedef struct {
    const char *codec;
    // Reads the header: tags, songs, the length, the chips, the clock and the
    // size of the state. Returns NULL, or why the file does not play. When
    // probing only the start of the file may be there, see machine_has().
    const char *(*open)(machine_t *m, track_info_t *info);
    // Fills the state for the song. All bytes are zero before.
    void (*start)(machine_t *m);
    // Runs for this many clocks. Commands that take longer count for the next call.
    void (*run)(machine_t *m, uint32_t clocks);
    // Instead of run and chips: n frames of stereo, or without out only time passes.
    void (*render)(machine_t *m, int16_t (*out)[2], int n);
    // How loud the voices are, or NULL for those of the chips. See decoder_ops_t.
    unsigned (*levels)(const void *state, uint8_t level[DECODER_LEVELS]);
} machine_ops_t;

enum { MAX_PARTS = 8, BLANK = 2048 };

struct machine {
    const machine_ops_t *ops;
    const uint8_t *file;
    uint32_t size, whole;           // Bytes there, and in the file
    bool cut;                       // Something was not there
    int songs, song;                // Both from the file. song: from 0, -1 for the first to play
    int32_t length, fade;           // Of the song in ms, or -1
    uint32_t head[64];              // The header as the machine needs it
    void *state;                    // CPU and memory. A copy of the bytes is a snapshot
    uint32_t state_size;
    void *extra;                    // Memory without snapshots, for what stays as it is once loaded
    uint32_t extra_size;
    uint32_t clock, rate;           // Of the CPU and of the output
    uint32_t scale;                 // Time of a clock, 16 fraction bits more
    uint32_t base, limit;           // Time where this run starts and where it ends
    bool sound;
    int parts;
    struct { const chip_ops_t *ops; setup_t setup; } part[MAX_PARTS];
    rack_t rack;
};

// True if the bytes are in the file. Sets cut when only probing hides them.
static inline bool machine_has(machine_t *m, uint32_t at, uint32_t n)
{
    if (at <= m->size && n <= m->size - at) return true;
    if (at <= m->whole && n <= m->whole - at) m->cut = true;
    return false;
}

// Adds a chip in open. Returns its number, or -1. gain: 65536 for a voice of
// a quarter of the full range.
int machine_chip(machine_t *m, const chip_ops_t *ops, uint32_t clock, unsigned type, uint32_t gain);

static inline uint32_t machine_time(const machine_t *m, uint32_t clock)
{
    uint32_t t = m->base + (uint32_t)((uint64_t)clock * m->scale >> 16);
    return t < m->limit ? t : m->limit;
}

static inline void machine_write(machine_t *m, int chip, uint32_t clock, unsigned port, unsigned reg, unsigned data)
{
    rack_write(&m->rack, chip, machine_time(m, clock), m->sound, port, reg, data);
}

// The state of a chip as it is at this clock, for reads.
static inline void *machine_chip_at(machine_t *m, int chip, uint32_t clock)
{
    unit_t *u = m->rack.units + chip;
    rack_sync(&m->rack, u, machine_time(m, clock), m->sound);
    return u->state;
}

// A text field of n bytes or up to a zero. "?" and "<?>" mean unknown.
void machine_tag(machine_t *m, track_info_t *info, const char *key, uint32_t at, uint32_t n);

extern const machine_ops_t nsf_machine, nsfe_machine, gbs_machine, kss_machine, ay_machine;
extern const machine_ops_t hes_machine, sap_machine, spc_machine;

// parts.c: chips that VGM files do not have.
extern const chip_ops_t vrc6_ops, n163_ops, beeper_ops, msm5205_ops;
unsigned n163_read(void *state);
unsigned msm5205_read(void *state, unsigned reg);

#ifdef __cplusplus
}
#endif

#endif
