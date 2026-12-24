// The parts of a C64 that a SID file needs: 6510, both CIAs, raster line and
// interrupts of the VIC, and stubs of the KERNAL calls. The SID is chip.h.
#ifndef SID_C64_H__
#define SID_C64_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "chip.h"

enum { ROM_SIZE = 0x3008, SID_MOST = 3 };

typedef struct {
    uint16_t latch[2], count[2];    // count: while the timer stands
    uint32_t next[2];               // Clock of the next underflow of a running timer
    uint32_t alarm;                 // Clock of the next interrupt
    uint8_t control[2];
    uint8_t mask, flags;
    uint8_t port[4], serial;
} cia_t;

// What the program told the chips
enum { QUEUE = 256 };
typedef struct { uint32_t clock, what; } order_t;       // what: chip, register and value, 8 bits each
typedef struct {
    sid_t sid[SID_MOST];
    int queued;
    order_t queue[QUEUE];
} desk_t;

// Everything that changes while a song plays. A copy of the bytes is a snapshot.
typedef struct {
    uint32_t limit;                 // The CPU stops here, for an event or the end
    uint32_t io;                    // Start of the I/O area, or 0x20000 if it is hidden
    uint8_t irq, nmi;               // Lines that ask for an interrupt. irq: 1 CIA, 2 VIC
    int32_t left;                   // Clocks up to the limit less one, for the functions of the CPU
    uintptr_t base;                 // Where the program is, less the address
    const void *const *jump;        // The parts of the CPU
    uint32_t over;                  // Bit 7: the overflow
    uint16_t pc;
    uint8_t a, x, y, s, p;
    bool jam, idle, loop_none;
    // The loop the CPU was in last
    uint16_t loop_pc;
    uint32_t loop_regs, loop_at;
    // Around it
    uint32_t now, end;
    uint32_t irq_at, nmi_at;        // When the CPU follows a request
    bool ntsc, call, due;           // call: the host calls play. due: it is time to
    bool timer;                     // The calls come at the speed of the timer
    uint8_t bank_play, port_out, port_dir;
    uint16_t play;
    uint32_t play_at;               // Clock of the next call
    uint32_t frame;                 // Clock at line 0
    uint32_t raster;                // Clock of the next raster interrupt
    uint8_t vic[64];
    uint8_t vic_flags;
    cia_t cia[2];
    uint8_t bus;                    // Last value on the way to a SID
    uint8_t slot[64];               // Chip at each 32 bytes from $D400 and $DE00. 255: none
    uint8_t color[1024];
    uint32_t window[2];             // Code in I/O registers, then BRK
    const uint8_t *rom;
    desk_t *sid;                    // The chips with their sound, and what they have to do
    int chips;
    chip_t chip[SID_MOST];
    // Last what the CPU uses all the time: it knows only the address of the memory.
    // Where reads of 4 KiB go, less the address, the last block first: map[17 - block]. 0: I/O.
    // Block 16 is the first one again, for an index that leads past the end.
    _Alignas(8) uintptr_t map[18];
    uint8_t ram[0x10000 + 8];       // Starts at a multiple of 256. The end leads back to the start
} c64_t;

// Where a machine at the start of a struct lies in the bytes of room, 256 more than the struct has.
static inline void *c64_place(uint8_t *room) { return room + (-(uintptr_t)(room + offsetof(c64_t, ram)) & 255); }
// rom: ROM_SIZE bytes that stay where they are, filled by c64_rom().
void c64_rom(uint8_t *rom);
void c64_reset(c64_t *c, const uint8_t *rom, desk_t *sid, bool ntsc);
// Starts at an address as after SYS, with A set. The CPU idles after the RTS.
void c64_call(c64_t *c, unsigned address, unsigned a, unsigned bank);
void c64_run(c64_t *c, uint32_t end);
// Hands the orders to the chips. Before every sid_run().
void sid_flush(desk_t *d);
// Value of $01 for a call to this address.
unsigned c64_bank(unsigned address);

static inline uint32_t c64_line(const c64_t *c) { return c->ntsc ? 65 : 63; }
static inline uint32_t c64_lines(const c64_t *c) { return c->ntsc ? 263 : 312; }

#endif
