// A PlayStation reduced to what music needs: processor, kernel, counters,
// DMA to the sound chip, sound chip.
#ifndef PSX_H__
#define PSX_H__

// Offsets for mips_glue.s
#define P_R         0
#define P_PC        140
#define P_CYCLES    144
#define P_RAM       148
#define P_TRANS     152
#define P_JUMP      156
#define M_JUMP_BITS 10

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    PSX_CLOCK = 33868800, PSX_RATE = 44100, SPU_CYCLES = PSX_CLOCK / PSX_RATE,
    PSX_RAM = 2 << 20, SPU_RAM = 512 << 10,
    LINE_BITS = 10, LINES = PSX_RAM >> LINE_BITS,       // Of the map in front of the RAM
    PAD = 32,
    KERNEL_END = 0x10000,
};
enum { MAP_CODE = 1, MAP_CLEAN = 2 };       // Translated code inside, not written since the last checkpoint
enum { R_LO = 32, R_HI = 33, R_TEMP = 34 };
enum { IRQ_VBLANK = 1, IRQ_DMA = 8, IRQ_TIMER = 16, IRQ_SPU = 512 };

typedef struct spu spu_t;
typedef struct mips mips_t;

// What a loop does, to find the ones that only wait.
typedef struct {
    uint32_t load[24], store[8];
    uint32_t before[8];         // Of the words stored to
    uint8_t loads, stores;
    bool odd;                   // Too much, or something with an effect
} psx_log_t;

typedef struct {
    int64_t base, fire;         // Time at which it was at count, time of its next interrupt
    uint32_t count, mode, target;
    bool done;                  // One-shot, and that was it
} counter_t;

typedef struct {
    uint32_t hook, element, heap, heap_size, memory, random, token;
    uint8_t priority, phase, index, links;
    uint8_t clear[4];           // Acknowledge counters and the blank (3) in the kernel
    uint16_t acknowledge;       // Same for the default handler, one bit each
} kernel_t;

typedef struct psx {
    uint32_t r[35];             // 32 registers, LO, HI, a scratch of the translator
    uint32_t pc;
    int32_t cycles;             // Left in this slice
    uint8_t *ram;               // LINES bytes of map are in front
    mips_t *trans;
    void *jump;
    // From here to the end: saved in checkpoints
    int64_t time;               // End of the slice. Now is time - cycles
    int64_t vblank;
    uint32_t sr, cause, epc;
    uint32_t i_stat, i_mask;
    uint32_t dma[7][3], dpcr, dicr;
    int64_t dma_end[7];         // 0 if idle
    counter_t counter[3];
    uint32_t frame;             // Cycles per picture
    uint32_t slice, last_pc;
    uint32_t dirty;             // Counts effects a waiting loop must not have
    uint32_t gpu;               // Status bits that toggle
    bool idle, dead;
    kernel_t kernel;
    uint16_t port[0x40];        // Memory control and serial ports: only stored
    uint8_t scratch[1024 + PAD];
    // Not saved
    spu_t *spu;
    psx_log_t *log;
    void *owner;
    void (*touch)(struct psx *p, unsigned line);        // Before the first write to a clean line
    uint32_t stat_ran, stat_idle;
} psx_t;

static inline int64_t psx_now(const psx_t *p) { return p->time - p->cycles; }
static inline uint8_t *psx_map(const psx_t *p) { return p->ram - LINES; }

// hw.c
bool psx_init(psx_t *p);                // Memory only
void psx_free(psx_t *p);
void psx_reset(psx_t *p);
void psx_refresh(psx_t *p, unsigned hz);
void psx_run(psx_t *p, int64_t until);
uint32_t psx_read_slow(psx_t *p, uint32_t a, unsigned size);
void psx_write_slow(psx_t *p, uint32_t a, uint32_t v, unsigned size);
void psx_wrote(psx_t *p, uint32_t at, uint32_t n);      // Before a write to RAM from outside of the processor
void psx_irq(psx_t *p, uint32_t bit);
void psx_yield(psx_t *p);               // Ends the slice, interrupts may have changed
void psx_exception(psx_t *p, uint32_t code);

static inline uint32_t psx_read(psx_t *p, uint32_t a, unsigned size)
{
    uint32_t o = a << 3;
    if (o >= PSX_RAM * 8u) return psx_read_slow(p, a, size);
    const uint8_t *at = p->ram + (o >> 3);
    return size == 4 ? *(const uint32_t *)((uintptr_t)at & ~(uintptr_t)3) :
           size == 2 ? *(const uint16_t *)((uintptr_t)at & ~(uintptr_t)1) : *at;
}

static inline void psx_write(psx_t *p, uint32_t a, uint32_t v, unsigned size)
{
    uint32_t o = a << 3;
    if (o >= PSX_RAM * 8u || p->ram[(int32_t)(o >> (3 + LINE_BITS)) - LINES])
    {
        psx_write_slow(p, a, v, size);
        return;
    }
    uint8_t *at = p->ram + (o >> 3);
    if (size == 4) *(uint32_t *)((uintptr_t)at & ~(uintptr_t)3) = v;
    else if (size == 2) *(uint16_t *)((uintptr_t)at & ~(uintptr_t)1) = (uint16_t)v;
    else *at = (uint8_t)v;
}

// cpu.c: the interpreter. Stops at the address until, after most instructions,
// or when the slice is over.
void r3000_run(psx_t *p, uint32_t until, int most);

// kernel.c
#define KERNEL_TRAP(n) (0x7c000000u | (n))              // An opcode the processor does not have
void kernel_reset(psx_t *p);
bool kernel_trap(psx_t *p, uint32_t n);                 // false: unknown

// mips.c: the translator to ARM code. All of these accept NULL.
mips_t *mips_open(psx_t *p);
void mips_close(mips_t *t);
void mips_run(mips_t *t, psx_t *p);
void mips_flush(mips_t *t);
bool mips_dirty(mips_t *t, uint32_t at, uint32_t n);    // A write to lines with code. false: none is left there

// spu.c
spu_t *spu_open(psx_t *p);
void spu_close(spu_t *s);
void spu_reset(spu_t *s);
void spu_borrow(spu_t *s);                              // Uses the fast memory when it is free
uint32_t spu_read(spu_t *s, uint32_t reg);              // 0x000..0x3fe from 0x1f801c00
void spu_write(spu_t *s, uint32_t reg, uint32_t v);
void spu_dma(spu_t *s, uint32_t at, uint32_t bytes, bool to_ram);
void spu_run(spu_t *s, int64_t time);                   // Up to a processor cycle
void spu_open_block(spu_t *s, int16_t *out, int frames);    // Room for the next frames
void spu_mute(spu_t *s, bool on);                       // Voices go on without sound
bool spu_echoes(const spu_t *s);                        // The reverb is on
void spu_quiet(spu_t *s);                               // Forgets the reverb
size_t spu_state(spu_t *s, void **state);
void spu_restored(spu_t *s);                            // After a change of the state. Has to be muted next
bool spu_waiting(const spu_t *s);                       // Its interrupt is on: run it often
unsigned spu_levels(const spu_t *s, uint8_t *level);    // For the screen, see decoder_ops_t
uint8_t *spu_ram(spu_t *s);
uint8_t *spu_clean(spu_t *s);                           // Same as MAP_CLEAN, for its RAM

#endif
#endif
