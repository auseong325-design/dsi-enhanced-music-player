// A Game Boy Advance without video: ARM7TDMI, memory, timers, DMA, sound.
#ifndef GSF_GBA_H__
#define GSF_GBA_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "resampler.h"

enum {
    GBA_CLOCK = 16777216, FRAME_CYCLES = 280896, LINE_CYCLES = 1232, VBLANK_LINE = 160,
    PAGE_BITS = 15, PAGE = 1 << PAGE_BITS, PAGES = 1 << (28 - PAGE_BITS), PAD = 64,
    EWRAM = 0x40000, IWRAM = 0x8000, VRAM = 0x18000, ROM_PAGES = 1024,
    RAM_BYTES = EWRAM + IWRAM + VRAM + PAGE,    // The last page catches writes to anything else
    MAP_SHIFT = 6,
};
enum { MAP_CODE = 1, MAP_TRAP = 2 };
enum { FLAG_T = 1 << 5, FLAG_I = 1 << 7, FLAG_V = 1 << 28, FLAG_C = 1 << 29, FLAG_Z = 1 << 30 };
#define FLAG_N 0x80000000u

// Host address minus emulated address of a page. read 0: no memory there.
// Writes to anything but RAM land in the trap page, which the map marks.
typedef struct { uintptr_t read, write; } page_t;

typedef struct {
    uint16_t reload, control;
    uint32_t from;          // Counter value at base
    int64_t base;           // Start, or the last overflow
} gba_timer_t;

typedef struct {
    uint32_t from, to, count;   // Latched
} gba_dma_t;

typedef struct {
    int8_t data[32] __attribute__((aligned(4)));
    uint8_t head, count;
} fifo_t;

typedef struct trans trans_t;
typedef struct sound sound_t;
typedef struct mp2k mp2k_t;

typedef struct gba {
    // trans.c knows the offsets of these.
    uint32_t r[16];             // r[15]: next instruction
    uint32_t cpsr;
    int32_t cycles;             // Left in this slice
    page_t *page;
    uintptr_t map;              // One byte per 64 bytes of RAM, at map + (host >> 6)
    // The rest is private to C.
    int64_t time;               // End of the slice. The current time is time - cycles
    uint32_t bank[6][3];        // r13, r14, spsr
    bool halted, dead;
    uint32_t wait;              // IntrWait: interrupts to wait for
    uint32_t dirty;             // Counts anything that ends an idle loop
    uint32_t hook;              // MP2K mixer, 0 if none
    bool native, pass, mute;    // native: that mixer is replaced. pass: run the original once
    uint8_t cost[16][2];        // Fetch cycles of an instruction: ARM, Thumb
    uint8_t *ram, *ram_block, *map_base;
    uint8_t *const *rom;
    uint16_t io[0x200];
    gba_timer_t timer[4];
    gba_dma_t dma[4];
    fifo_t fifo[2];
    int64_t vblank;             // Next one
    int64_t hblank, match;      // Only while something uses them
    uint32_t slice;             // Idle search, see gba_run
    bool idle, video;           // video: the loop looked at the beam position
    uint32_t idle_dirty, last_pc;
    sound_t *sound;
    mp2k_t *mp2k;
    trans_t *trans;
    uint32_t stat_ran, stat_idle;
} gba_t;

static inline int64_t gba_now(const gba_t *g) { return g->time - g->cycles; }
// Ends the slice after this instruction, so that events are looked at again.
static inline void gba_break(gba_t *g)
{
    g->time -= g->cycles;
    g->cycles = 0;
}

bool gba_init(gba_t *g, uint8_t *const *rom);
void gba_map(gba_t *g);                         // After the cartridge pages are final
void gba_reset(gba_t *g, uint32_t entry);
void gba_free(gba_t *g);
// Runs to this time. Interrupts and sound are exact to the instruction.
void gba_run(gba_t *g, int64_t until);

uint32_t gba_read_slow(gba_t *g, uint32_t a, unsigned size);
void gba_write_slow(gba_t *g, uint32_t a, uint32_t v, unsigned size);
void gba_swi(gba_t *g, unsigned number);
// The program counter reached a page without memory, or the hook.
void gba_special(gba_t *g);
void gba_set_cpsr(gba_t *g, uint32_t v);
uint32_t gba_spsr(gba_t *g);
void gba_set_spsr(gba_t *g, uint32_t v);
uint32_t gba_timer_period(const gba_t *g, unsigned timer);

// arm7.c. Runs until the slice ends, limit instructions ran, or, after the
// first one, the program counter reaches stop.
void arm7_run(gba_t *g, uint32_t stop, int limit);
// Extra cycles beyond the fetch, for both engines.
unsigned arm7_extra(uint32_t op);
unsigned thumb_extra(uint32_t op);

// trans.c: blocks translated to ARMv5TE. NULL off ARM.
trans_t *trans_open(gba_t *g);
void trans_close(trans_t *t);
void trans_run(trans_t *t, gba_t *g);
void trans_dirty(trans_t *t, uint32_t map_index);
void trans_flush(trans_t *t);

// Data access for C. The high four address bits do not exist.
static inline uint32_t gba_r8(gba_t *g, uint32_t a)
{
    a &= 0x0fffffff;
    uintptr_t p = g->page[a >> PAGE_BITS].read;
    return p ? *(const uint8_t *)(p + a) : gba_read_slow(g, a, 1);
}
static inline uint32_t gba_r16(gba_t *g, uint32_t a)
{
    a &= 0x0ffffffe;
    uintptr_t p = g->page[a >> PAGE_BITS].read;
    return p ? *(const uint16_t *)(p + a) : gba_read_slow(g, a, 2);
}
static inline uint32_t gba_r32(gba_t *g, uint32_t a)
{
    a &= 0x0ffffffc;
    uintptr_t p = g->page[a >> PAGE_BITS].read;
    return p ? *(const uint32_t *)(p + a) : gba_read_slow(g, a, 4);
}
#define GBA_WRITE(name, type, mask, size) \
static inline void name(gba_t *g, uint32_t a, uint32_t v) \
{ \
    a &= mask; \
    type *p = (type *)(g->page[a >> PAGE_BITS].write + a); \
    if (*p != (type)v) g->dirty++; \
    *p = (type)v; \
    if (*(uint8_t *)(g->map + ((uintptr_t)p >> MAP_SHIFT))) gba_write_slow(g, a, v, size); \
}
GBA_WRITE(gba_w8, uint8_t, 0x0fffffff, 1)
GBA_WRITE(gba_w16, uint16_t, 0x0ffffffe, 2)
GBA_WRITE(gba_w32, uint32_t, 0x0ffffffc, 4)

// sound.c
sound_t *sound_open(gba_t *g);
void sound_close(sound_t *s);
void sound_reset(sound_t *s);
size_t sound_state(sound_t *s, void **state);   // For checkpoints
uint32_t sound_read(sound_t *s, uint32_t reg);
void sound_write(sound_t *s, uint32_t reg, uint32_t value);
// Samples left the FIFO at the overflows of its timer, the last one at time.
void sound_fifo(sound_t *s, unsigned side, const int8_t *data, unsigned n, int64_t time);
// Output lags the machine, so that every sample of a block is known when the
// block is taken: run to sound_time(frame + frames + SOUND_LAG) first.
enum { SOUND_LAG = 48, SOUND_BLOCK = 512 };
int sound_take(sound_t *s, int16_t *out, int frames, uint64_t frame);
void sound_mute(sound_t *s);                    // Advances without output from now on
void sound_begin(sound_t *s, uint64_t frame);   // Output again. The next block starts at frame
int64_t sound_time(uint64_t frame);             // Cycle at which an output frame is due
// For the screen, see decoder_ops_t. The generators, and the sample channels if wanted.
unsigned sound_levels(const sound_t *s, uint8_t *level, bool samples);

// mp2k.c: Nintendo's standard driver, with its mixer replaced.
mp2k_t *mp2k_open(gba_t *g);                // NULL if the program does not contain it
void mp2k_close(mp2k_t *m);
bool mp2k_hook(mp2k_t *m, gba_t *g);        // At the mixer's entry. False: run the original
int mp2k_verdict(const mp2k_t *m);          // Of the trial: 1 for good, -1 for no, 0 so far neither
bool mp2k_plausible(const mp2k_t *m);
// Sets frames of output from what the hook has made. control: SOUNDCNT_H
void mp2k_mix(mp2k_t *m, int32_t (*out)[2], uint64_t frame, int frames, unsigned control);
void mp2k_begin(mp2k_t *m, uint64_t frame); // The next output frame
size_t mp2k_state(mp2k_t *m, void **state);
uint32_t mp2k_address(const mp2k_t *m);
unsigned mp2k_levels(const mp2k_t *m, uint8_t *level);

#endif
