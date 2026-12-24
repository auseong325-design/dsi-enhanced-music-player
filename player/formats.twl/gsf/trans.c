// Translates blocks of the program to ARMv5TE. Most instructions exist on this
// processor as they are: only registers, memory and jumps need work. Whatever
// is rare goes to the interpreter ("punt").
#include <stdlib.h>
#include <string.h>
#include "gba.h"
#include "trans.h"

#ifndef __arm__

trans_t *trans_open(gba_t *g) { return NULL; }
void trans_close(trans_t *t) {}
void trans_run(trans_t *t, gba_t *g) {}
void trans_dirty(trans_t *t, uint32_t map_index) {}
void trans_flush(trans_t *t) {}

#else

#ifdef __NDS__
#include <nds/arm9/cache.h>
#endif

typedef uint32_t u32;

enum {
#ifdef MUSIC_NTR
    CODE_WORDS = 32 * 1024, BLOCKS = 2048,
#else
    CODE_WORDS = 64 * 1024, BLOCKS = 4096,
#endif
    RAM_BLOCKS = 1024, HEADS = 1 << JUMP_BITS,
    MOST = 48,              // Instructions per block
    ROOM = 1200,            // Words that one block can need, in reach of its literals
    LITERALS = 256, EXITS = 64,
    GRANULES = (EWRAM + IWRAM + VRAM) >> MAP_SHIFT,
};
enum { FN = 8, FZ = 4, FC = 2, FV = 1, ALL = 15 };
enum { R0 = 0, R1 = 1, R2 = 2, CYC = 3, TABLE = 12, SP = 13, LR = 14, AL = 14 };

typedef struct {
    u32 key;                // Address, bit 0 for Thumb
    u32 *entry;
    u32 end;                // Address after the last instruction
    uint16_t next;          // Same hash, index + 1
} block_t;

typedef struct { u32 key, *entry; } jump_t;

typedef struct {
    u32 *at;                // Branch to fill in
    u32 *back;
    u32 key;                // Edge: target. Punt: address
    uint8_t kind, reg, size, sign, live, cost;
} exit_t;
enum { X_EDGE, X_READ, X_WRITE, X_PUNT, X_MODIFIED };

struct trans {
    gba_t *g;
    u32 *code, *top;
    block_t *block;
    unsigned blocks, generation;
    uint16_t head[HEADS], ram[RAM_BLOCKS];
    unsigned rams;
    bool flush, changed;
    uint8_t kills[GRANULES];    // How often the code there changed lately
    int64_t second;
    jump_t *jump;
    // The block in the works
    u32 *out;
    u32 op[MOST];
    uint8_t live[MOST];         // Flags needed after the instruction
    u32 literal[LITERALS], *user[LITERALS];
    unsigned literals;
    exit_t exit[EXITS];
    unsigned exits;
    u32 start;
    bool thumb, in_ram;
    unsigned cost;
};

// Returns non-zero if the interpreter should take the next instruction.
extern u32 trans_enter(gba_t *g, void *entry, trans_t *t, void *jump);
extern void trans_punt(void);
extern void trans_edge(void);
extern void trans_jump(void);
extern void trans_jump_flags(void);
extern void trans_read32(void);
extern void trans_read16(void);
extern void trans_read8(void);
extern void trans_write32(void);
extern void trans_write16(void);
extern void trans_write8(void);

_Static_assert(offsetof(gba_t, cpsr) == G_CPSR && offsetof(gba_t, cycles) == G_CYCLES &&
               offsetof(gba_t, page) == G_PAGE && offsetof(gba_t, map) == G_MAP, "glue.s");

static void sync(void *from, void *to)
{
#ifdef __NDS__
    uintptr_t a = (uintptr_t)from & ~31u, n = (((uintptr_t)to + 31) & ~31u) - a;
    DC_FlushRange((void *)a, n);
    IC_InvalidateRange((void *)a, n);
#endif
}

// --- Emitter ----------------------------------------------------------------

#define E(w) (*t->out++ = (w))

static inline u32 branch(const u32 *from, const void *to, u32 cond, bool link)
{
    return cond << 28 | (link ? 0x0b000000 : 0x0a000000) | (((const u32 *)to - from - 2) & 0xffffff);
}

static void jump_to(trans_t *t, const void *to, u32 cond, bool link)
{
    u32 *at = t->out++;
    *at = branch(at, to, cond, link);
}

// A constant as rotated immediate, or -1.
static int encode(u32 v)
{
    for (unsigned r = 0; r < 16; r++)
    {
        u32 x = r ? v << 2*r | v >> (32 - 2*r) : v;
        if (x < 256) return (int)(r << 8 | x);
    }
    return -1;
}

static void load_literal(trans_t *t, unsigned reg, u32 v)
{
    t->literal[t->literals] = v;
    t->user[t->literals++] = t->out;
    E(0xe59f0000 | reg << 12);
}

static void constant(trans_t *t, unsigned reg, u32 v)
{
    int e = encode(v);
    if (e >= 0) E(0xe3a00000 | reg << 12 | e);
    else if ((e = encode(~v)) >= 0) E(0xe3e00000 | reg << 12 | e);
    else load_literal(t, reg, v);
}

static bool low(unsigned r) { return r < 8; }

static void get_high(trans_t *t, unsigned to, unsigned r) { E(0xe59d0000 | to << 12 | (T_HIGH + 4 * (r - 8))); }
static void put_high(trans_t *t, unsigned from, unsigned r, u32 cond)
{
    E(cond << 28 | 0x058d0000 | from << 12 | (T_HIGH + 4 * (r - 8)));
}

// Host register with the value of r. pc: what r15 reads as.
static unsigned source(trans_t *t, unsigned r, unsigned scratch, u32 pc)
{
    if (low(r)) return r + 4;
    if (r == 15) constant(t, scratch, pc);
    else get_high(t, scratch, r);
    return scratch;
}

static void new_exit(trans_t *t, exit_t x)
{
    t->exit[t->exits++] = x;
}

// --- Flags ------------------------------------------------------------------

static unsigned condition_flags(unsigned cond)
{
    static const uint8_t need[8] = {FZ, FC, FN, FV, FC | FZ, FN | FV, FN | FV | FZ, 0};
    return need[cond >> 1 & 7];
}

static unsigned flags_read(u32 op)
{
    unsigned f = condition_flags(op >> 28);
    unsigned kind = op >> 25 & 7;
    if (kind > 5) return ALL;
    if (kind == 0 && (op & 0x90) == 0x90) return f;
    if (kind < 2)
    {
        unsigned code = op >> 21 & 15;
        if (!(op & 0x00100000) && code >= 8 && code < 12) return ALL;       // MRS, MSR, BX
        if (code >= 5 && code <= 7) f |= FC;
    }
    // Rotate through carry, and shifts by a register that may be zero
    if ((kind == 0 || kind == 3) && (op & 0xff0) == 0x060) f |= FC;
    return f;
}

static unsigned flags_written(u32 op)
{
    if (op >> 28 != AL || op >> 26 & 3 || !(op & 0x00100000)) return 0;
    if (!(op & 0x02000000) && (op & 0x90) == 0x90) return op & 0x60 ? 0 : FN | FZ;
    unsigned code = op >> 21 & 15;
    if (code == 15 || code == 14 || code == 13 || code == 12 || code == 9 || code == 8 || code < 2)
    {
        bool carry = op & 0x02000000 ? op & 0xf00 : !(op & 16) && op & 0xff0;
        return carry ? FN | FZ | FC : FN | FZ;
    }
    return ALL;
}

// --- Thumb to ARM -----------------------------------------------------------

// Loads or computes the program counter.
static bool sets_pc(u32 op)
{
    unsigned kind = op >> 25 & 7;
    if (kind == 4) return (op & 0x00108000) == 0x00108000;
    if (kind > 3) return false;
    if ((op & 0x0ffffff0) == 0x012fff10) return true;
    if ((op >> 12 & 15) != 15) return false;
    if (kind > 1) return op & 0x00100000;
    if (kind == 0 && (op & 0x90) == 0x90) return op & 0x60 && op & 0x00100000;
    return (op >> 23 & 3) != 2;
}

#define NONE 0
// The same instruction in ARM code, or NONE for the ones handled by hand.
static u32 widen(u32 op)
{
    u32 d = op & 7, s = op >> 3 & 7, n = op >> 6 & 7, i5 = op >> 6 & 31, w = op >> 8 & 7, i8 = op & 255;
    switch (op >> 11)
    {
    case 0: case 1: case 2: return 0xe1b00000 | d << 12 | i5 << 7 | (op >> 11) << 5 | s;
    case 3: return (op & 0x200 ? 0xe0500000 : 0xe0900000) | (op & 0x400) << 15 | s << 16 | d << 12 | n;
    case 4: return 0xe3b00000 | w << 12 | i8;
    case 5: return 0xe3500000 | w << 16 | i8;
    case 6: return 0xe2900000 | w << 16 | w << 12 | i8;
    case 7: return 0xe2500000 | w << 16 | w << 12 | i8;
    case 8:
        if (op & 0x400)
        {
            u32 hd = d | (op >> 4 & 8), hs = op >> 3 & 15;
            switch (op >> 8 & 3)
            {
            case 0: return 0xe0800000 | hd << 16 | hd << 12 | hs;
            case 1: return 0xe1500000 | hd << 16 | hs;
            case 2: return 0xe1a00000 | hd << 12 | hs;
            default: return 0xe12fff10 | hs;
            }
        }
        switch (op >> 6 & 15)
        {
        case 0: return 0xe0100000 | d << 16 | d << 12 | s;
        case 1: return 0xe0300000 | d << 16 | d << 12 | s;
        case 2: return 0xe1b00010 | d << 12 | s << 8 | d;
        case 3: return 0xe1b00030 | d << 12 | s << 8 | d;
        case 4: return 0xe1b00050 | d << 12 | s << 8 | d;
        case 5: return 0xe0b00000 | d << 16 | d << 12 | s;
        case 6: return 0xe0d00000 | d << 16 | d << 12 | s;
        case 7: return 0xe1b00070 | d << 12 | s << 8 | d;
        case 8: return 0xe1100000 | d << 16 | s;
        case 9: return 0xe2700000 | s << 16 | d << 12;
        case 10: return 0xe1500000 | d << 16 | s;
        case 11: return 0xe1700000 | d << 16 | s;
        case 12: return 0xe1900000 | d << 16 | d << 12 | s;
        case 13: return 0xe0100090 | d << 16 | d << 8 | s;
        case 14: return 0xe1d00000 | d << 16 | d << 12 | s;
        default: return 0xe1f00000 | d << 12 | s;
        }
    case 9: return 0xe59f0000 | w << 12 | i8 << 2;
    case 10: case 11:
    {
        static const u32 form[8] = {0xe7800000, 0xe18000b0, 0xe7c00000, 0xe19000d0, 0xe7900000, 0xe19000b0,
                                    0xe7d00000, 0xe19000f0};
        return form[op >> 9 & 7] | s << 16 | d << 12 | n;
    }
    case 12: return 0xe5800000 | s << 16 | d << 12 | i5 << 2;
    case 13: return 0xe5900000 | s << 16 | d << 12 | i5 << 2;
    case 14: return 0xe5c00000 | s << 16 | d << 12 | i5;
    case 15: return 0xe5d00000 | s << 16 | d << 12 | i5;
    case 16: return 0xe1c000b0 | s << 16 | d << 12 | (i5 << 1 & 0xf) | (i5 << 1 & 0xf0) << 4;
    case 17: return 0xe1d000b0 | s << 16 | d << 12 | (i5 << 1 & 0xf) | (i5 << 1 & 0xf0) << 4;
    case 18: return 0xe58d0000 | w << 12 | i8 << 2;
    case 19: return 0xe59d0000 | w << 12 | i8 << 2;
    case 20: return 0xe28f0f00 | w << 12 | i8;
    case 21: return 0xe28d0f00 | w << 12 | i8;
    case 22: case 23:
        if ((op & 0xff00) == 0xb000) return (op & 0x80 ? 0xe24ddf00 : 0xe28ddf00) | (op & 127);
        if ((op & 0xfe00) == 0xb400) return 0xe92d0000 | i8 | (op & 0x100) << 6;
        if ((op & 0xfe00) == 0xbc00) return 0xe8bd0000 | i8 | (op & 0x100) << 7;
        return 0xe1a00000;
    case 24: return 0xe8a00000 | w << 16 | i8;
    case 25: return (i8 >> w & 1 ? 0xe8900000 : 0xe8b00000) | w << 16 | i8;
    case 26: case 27:
        if ((op >> 8 & 15) == 15) return 0xef000000;
        if ((op >> 8 & 15) == 14) return 0xe1a00000;
        return (op & 0xf00) << 20 | 0x0a000000;     // The target is taken from the original
    case 28: return 0xea000000;
    default: return NONE;       // The halves of BL
    }
}

static bool fetch(const gba_t *g, u32 a, bool thumb, u32 *op)
{
    uintptr_t p = a < 0x10000000 ? g->page[a >> PAGE_BITS].read : 0;
    if (!p) return false;
    *op = thumb ? *(const uint16_t *)(p + a) : *(const u32 *)(p + a);
    return true;
}

// Which of these flags the code here can read before it sets them.
static unsigned flags_open(const gba_t *g, u32 a, bool thumb, unsigned open, int depth)
{
    for (int i = 0; i < 10 && open; i++)
    {
        u32 op;
        if (!fetch(g, a, thumb, &op)) return open;
        u32 wide = thumb ? widen(op) : op;
        if (thumb && wide == NONE)
        {
            if (op >> 11 != 30) return open;        // A call. It may look at them
            a += 2;
            continue;
        }
        if (flags_read(wide) & open) return open;
        open &= ~flags_written(wide);
        if ((wide >> 25 & 7) == 5)
        {
            if (!thumb && wide & 0x01000000) return open;
            bool always = wide >> 28 == AL;
            u32 to = thumb ? a + 4 + (u32)(always ? (int32_t)(op << 21) >> 20 : (int32_t)(op << 24) >> 23) :
                     a + 8 + (u32)((int32_t)(op << 8) >> 6);
            if (always)
            {
                a = to;
                continue;
            }
            if (!depth) return open;
            open = flags_open(g, to, thumb, open, depth - 1) | flags_open(g, a + (thumb ? 2 : 4), thumb, open, depth - 1);
            return open;
        }
        if ((wide >> 25 & 7) == 7 || sets_pc(wide)) return open;
        a += thumb ? 2 : 4;
    }
    return open;
}

static unsigned flags_needed(const gba_t *g, u32 key) { return flags_open(g, key & ~1u, key & 1, ALL, 2); }

// --- Memory -----------------------------------------------------------------

static void save_flags(trans_t *t, unsigned r) { E(0xe10f0000 | r << 12); }     // mrs r, cpsr
static void load_flags(trans_t *t, unsigned r) { E(0xe128f000 | r); }           // msr cpsr_f, r

// Reads from the address in r0 into host register to.
static void read_memory(trans_t *t, unsigned to, unsigned size, bool sign, bool live)
{
    E(0xe3c0020f);                                              // bic r0, r0, #0xf0000000
    E(0xe1a01000 | (PAGE_BITS << 7) | 0x20);                    // mov r1, r0, lsr #15
    if (live) save_flags(t, LR);
    E(0xe79c1181);                                              // ldr r1, [r12, r1, lsl #3]
    E(0xe3510000);                                              // cmp r1, #0
    u32 form = size == 4 ? 0x17910000 : size == 1 && !sign ? 0x17d10000 : size == 2 ? sign ? 0x119100f0 : 0x119100b0 :
               0x119100d0;
    E(form | to << 12);                                         // ldrne to, [r1, r0]
    u32 *at = t->out++;
    if (live) load_flags(t, LR);
    new_exit(t, (exit_t){at, at + 1, 0, X_READ, to, size, sign, live, 0});
}

// Writes host register from to the address in r0. next: where to go on if
// that changed code.
static void write_memory(trans_t *t, unsigned from, unsigned size, bool live, u32 next)
{
    E(0xe3c0020f);                                              // bic r0, r0, #0xf0000000
    E(0xe1a01000 | (PAGE_BITS << 7) | 0x20);                    // mov r1, r0, lsr #15
    E(0xe08c1181);                                              // add r1, r12, r1, lsl #3
    E(0xe5911004);                                              // ldr r1, [r1, #4]
    E(0xe59d2000 | T_MAP);                                      // ldr r2, [sp, #T_MAP]
    E((size == 4 ? 0xe7a10000 : size == 1 ? 0xe7e10000 : 0xe1a100b0) | from << 12);     // str from, [r1, r0]!
    E(0xe7d21000 | 1 | (MAP_SHIFT << 7) | 0x20);                // ldrb r1, [r2, r1, lsr #6]
    if (live) save_flags(t, R2);
    E(0xe3510000);                                              // cmp r1, #0
    u32 *at = t->out++;
    if (live) load_flags(t, R2);
    new_exit(t, (exit_t){at, at + 1, next, X_WRITE, from, size, 0, live, 0});
}

// --- Leaving a block --------------------------------------------------------

static void edge(trans_t *t, u32 key, unsigned cost)
{
    if (cost > 255) cost = 255;
    if (flags_needed(t->g, key)) E(0xe10f1000);                 // mrs r1, cpsr
    E(0xe2533000 | cost);                                       // subs r3, r3, #cost
    u32 *at = t->out;
    jump_to(t, at + 1, 12, false);                              // bgt next
    E(0xe59f0000);                                              // ldr r0, key
    jump_to(t, (void *)trans_edge, AL, true);
    E(key);
}

// To the key in r0.
static void indirect(trans_t *t, unsigned cost)
{
    if (cost > 255) cost = 255;
    E(0xe10f1000);
    E(0xe2433000 | cost);                                       // sub r3, r3, #cost
    jump_to(t, (void *)trans_jump_flags, AL, false);
}

static void punt(trans_t *t, u32 a)
{
    constant(t, R0, a | t->thumb);
    if (t->cost) E(0xe2433000 | (t->cost > 255 ? 255 : t->cost));
    jump_to(t, (void *)trans_punt, AL, false);
}

// --- Instructions -----------------------------------------------------------

// Each returns true if the block goes on after it. a: address, next: of the
// following instruction, pc: what r15 reads as.
typedef struct {
    u32 op, a, next, pc;
    bool live;
} item_t;

static bool process(trans_t *t, const item_t *x)
{
    u32 op = x->op, cond = op >> 28;
    unsigned code = op >> 21 & 15, n = op >> 16 & 15, d = op >> 12 & 15, m = op & 15, s = op >> 8 & 15;
    bool immediate = op & 0x02000000, by_register = !immediate && op & 16, set = op & 0x00100000;
    bool test = code >= 8 && code < 12, move = code == 13 || code == 15;
    if (test) d = 0;
    if ((d == 15 && set) || (by_register && (n == 15 || m == 15 || s == 15))) { punt(t, x->a); return false; }
    // Constants from the program counter
    if (immediate && n == 15 && !set && !move && (code == 4 || code == 2) && cond == AL && d != 15)
    {
        unsigned turn = op >> 7 & 30;
        u32 v = op & 255;
        if (turn) v = v >> turn | v << (32 - turn);
        v = code == 4 ? x->pc + v : x->pc - v;
        constant(t, low(d) ? d + 4 : R0, v);
        if (!low(d)) put_high(t, R0, d, AL);
        return true;
    }
    u32 *skip = NULL;
    if (cond != AL && (d == 15 || (set && !test && !low(d))))
    {
        skip = t->out++;
        op = (op & 0x0fffffff) | AL << 28;
    }
    u32 out = op & 0xfff00fe0;
    if (immediate) out = op & 0xfff00fff;
    if (!move) out |= source(t, n, R0, x->pc) << 16;
    if (!immediate)
    {
        out |= source(t, m, R1, x->pc);
        if (by_register) out = (out & ~0xf00u) | source(t, s, R2, x->pc) << 8 | 0x10;
    }
    unsigned to = low(d) ? d + 4 : R0;
    if (!test) out |= to << 12;
    E(out);
    if (d == 15)
    {
        if (t->thumb) E(0xe3800001);                            // orr r0, r0, #1
        else E(0xe3c00003);                                     // bic r0, r0, #3
        indirect(t, t->cost + 2 * t->g->cost[x->a >> 24][t->thumb]);
    }
    else if (!low(d) && !test) put_high(t, R0, d, op >> 28);
    if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
    return d != 15 || skip;
}

static bool multiply(trans_t *t, const item_t *x)
{
    u32 op = x->op;
    unsigned d = op >> 16 & 15, n = op >> 12 & 15, s = op >> 8 & 15, m = op & 15;
    if (op & 0x01000000 || d == 15 || s == 15 || m == 15 || (n == 15 && op & 0x00a00000)) { punt(t, x->a); return false; }
    bool wide = op & 0x00800000, add = op & 0x00200000;
    u32 cond = op >> 28, *skip = NULL;
    if (cond != AL)
    {
        skip = t->out++;
        op = (op & 0x0fffffff) | AL << 28;
    }
    // The factors in scratch registers, away from the results.
    unsigned hm = source(t, m, R1, 0), hs = source(t, s, R2, 0);
    if (hm != R1) E(0xe1a01000 | hm);
    if (!wide)
    {
        unsigned hn = add ? source(t, n, R0, 0) : 0, to = low(d) ? d + 4 : R0;
        E((op & 0xfff000f0) | to << 16 | hn << 12 | hs << 8 | R1);
        if (!low(d)) put_high(t, R0, d, AL);
    }
    else
    {
        // d is the high word, n the low one.
        unsigned hi = low(d) ? d + 4 : R0, lo = low(n) ? n + 4 : LR;
        if (hi == lo) { t->out -= hm != R1; punt(t, x->a); if (skip) *skip = branch(skip, t->out, cond ^ 1, false); return skip; }
        if (add)
        {
            if (!low(d)) get_high(t, R0, d);
            if (!low(n)) get_high(t, LR, n);
        }
        E((op & 0xfff000f0) | hi << 16 | lo << 12 | hs << 8 | R1);
        if (!low(d)) put_high(t, R0, d, AL);
        if (!low(n)) put_high(t, LR, n, AL);
    }
    if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
    return true;
}

// reg = reg op offset, as add or sub. The offset is the operand field of the
// transfer, or 12 bits of constant.
static void add_offset(trans_t *t, unsigned to, unsigned from, bool up, bool constant_offset, u32 off, unsigned hm)
{
    u32 form = (up ? 0xe0800000 : 0xe0400000) | from << 16 | to << 12;
    if (!constant_offset) E(form | (off & 0xfe0) | hm);
    else if (off < 256) E(form | 0x02000000 | off);
    else
    {
        E(form | 0x02000000 | 0xc00 | off >> 8);
        if (off & 255) E((up ? 0xe2800000 : 0xe2400000) | to << 16 | to << 12 | (off & 255));
    }
}

static bool transfer(trans_t *t, const item_t *x)
{
    u32 op = x->op, cond = op >> 28;
    unsigned n = op >> 16 & 15, d = op >> 12 & 15, m = op & 15, size;
    bool half = !(op >> 26 & 1), up = op & 0x00800000, pre = op & 0x01000000, load = op & 0x00100000, sign = false;
    bool back = !pre || op & 0x00200000, fixed;
    u32 off;
    if (half)
    {
        fixed = op & 0x00400000;
        off = fixed ? (op >> 4 & 0xf0) | m : 0;
        size = op & 0x20 ? 2 : 1;
        sign = op & 0x40;
        if (!load && sign) { punt(t, x->a); return false; }
    }
    else
    {
        fixed = !(op & 0x02000000);
        off = fixed ? op & 0xfff : op & 0xff0;
        size = op & 0x00400000 ? 1 : 4;
        if (!fixed && op & 16) { punt(t, x->a); return false; }
    }
    if ((back && n == 15) || (!fixed && (m == 15 || (back && m == n))) || (d == 15 && (!load || size != 4)) ||
        (!load && back && d == n)) { punt(t, x->a); return false; }
    u32 *skip = NULL;
    if (cond != AL) skip = t->out++;

    if (n == 15 && fixed && size == 4)
    {
        // A constant next to the code
        u32 at = up ? x->pc + off : x->pc - off;
        uintptr_t page = at < 0x10000000 ? t->g->page[at >> PAGE_BITS].read : 0;
        if (load && page && !(at & 3) && d != 15)
        {
            unsigned to = low(d) ? d + 4 : R0;
            if (at >> 24 >= 8) constant(t, to, *(const u32 *)(page + at));
            else
            {
                load_literal(t, R0, page + at);
                E(0xe5900000 | to << 12);
            }
            if (!low(d)) put_high(t, R0, d, AL);
            if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
            return true;
        }
    }
    unsigned hn = source(t, n, R0, x->pc), hm = fixed ? 0 : source(t, m, R1, 0);
    bool zero = fixed && !off;
    if (pre && !zero) add_offset(t, R0, hn, up, fixed, off, hm);
    else if (hn != R0) E(0xe1a00000 | hn);
    // Loads may replace the base, so it moves first. Nothing is repeated later.
    if (back && !zero && d != n)
    {
        if (pre)
        {
            if (low(n)) E(0xe1a00000 | (n + 4) << 12 | R0);
            else put_high(t, R0, n, AL);
        }
        else if (low(n)) add_offset(t, n + 4, n + 4, up, fixed, off, hm);
        else
        {
            add_offset(t, R2, R0, up, fixed, off, hm);
            put_high(t, R2, n, AL);
        }
    }
    if (load)
    {
        unsigned to = low(d) ? d + 4 : R0;
        read_memory(t, to, size, sign, x->live);
        if (d == 15)
        {
            E(t->thumb ? 0xe3800001 : 0xe3c00003);
            indirect(t, t->cost + 2 * t->g->cost[x->a >> 24][t->thumb]);
        }
        else if (!low(d)) put_high(t, R0, d, AL);
    }
    else
    {
        unsigned from = source(t, d, LR, 0);
        write_memory(t, from, size, x->live, x->next | t->thumb);
    }
    if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
    return d != 15 || skip;
}

static void punt_exit(trans_t *t, u32 cond, u32 a, bool live)
{
    u32 *at = t->out++;
    *at = cond << 28;
    new_exit(t, (exit_t){at, at + 1, a | t->thumb, X_PUNT, 0, 0, 0, live, 0});
}

static bool transfer_many(trans_t *t, const item_t *x)
{
    u32 op = x->op, cond = op >> 28, list = op & 0xffff;
    unsigned n = op >> 16 & 15, count = __builtin_popcount(list);
    bool up = op & 0x00800000, pre = op & 0x01000000, back = op & 0x00200000, load = op & 0x00100000;
    if (op & 0x00400000 || n == 15 || !list || (!load && list & 0x8000) ||
        (!load && back && list >> n & 1 && list & ((1u << n) - 1))) { punt(t, x->a); return false; }
    // The interpreter would look at the condition again.
    bool live = x->live || cond != AL;
    u32 *skip = NULL;
    if (cond != AL) skip = t->out++;
    unsigned hn = source(t, n, R0, 0);
    int first = up ? pre ? 4 : 0 : pre ? -4 * (int)count : 4 - 4 * (int)count;
    if (first)
    {
        add_offset(t, R0, hn, first > 0, true, first > 0 ? first : -first, 0);
        hn = R0;
    }
    E(0xe3c0023f | hn << 16);                                   // bic r0, hn, #0xf0000003
    E(0xe1a01000 | (PAGE_BITS << 7) | 0x20);                    // mov r1, r0, lsr #15
    if (load)
    {
        E(0xe79c1181);                                          // ldr r1, [r12, r1, lsl #3]
        if (live) save_flags(t, LR);
        E(0xe3510000);                                          // cmp r1, #0
        punt_exit(t, 0, x->a, live);
        E(0xe0811000);                                          // add r1, r1, r0
    }
    else
    {
        E(0xe08c1181);                                          // add r1, r12, r1, lsl #3
        E(0xe5911004);                                          // ldr r1, [r1, #4]
        E(0xe59d2000 | T_MAP);                                  // ldr r2, [sp, #T_MAP]
        if (live) save_flags(t, LR);
        E(0xe0811000);                                          // add r1, r1, r0
        E(0xe7d20001 | (MAP_SHIFT << 7) | 0x20);                // ldrb r0, [r2, r1, lsr #6]
        if (count > 1)
        {
            E(0xe2822000 | ((count - 1) * 4 + 63) >> 6);        // The granule after it, if it can be reached
            E(0xe7d22001 | (MAP_SHIFT << 7) | 0x20);            // ldrb r2, [r2, r1, lsr #6]
            E(0xe1900002);                                      // orrs r0, r0, r2
        }
        else E(0xe3500000);
        punt_exit(t, 1, x->a, live);
    }
    if (live) load_flags(t, LR);
    if (back)
    {
        int move = up ? 4 * (int)count : -4 * (int)count;
        unsigned to = low(n) ? n + 4 : R0;
        if (load || !(list >> n & 1))
        {
            hn = source(t, n, R0, 0);
            add_offset(t, to, hn, move > 0, true, move > 0 ? move : -move, 0);
            if (!low(n)) put_high(t, R0, n, AL);
        }
    }
    u32 lows = list & 0xff, highs = list >> 8 & 0x7f;
    bool more = highs || list & 0x8000;
    if (lows) E((load ? 0xe8910000 : 0xe8810000) | (more ? 0x00200000 : 0) | lows << 4);
    for (unsigned i = 0; i < 7; i++)
        if (highs >> i & 1)
        {
            if (load)
            {
                E(0xe4910004);                                  // ldr r0, [r1], #4
                put_high(t, R0, i + 8, AL);
            }
            else
            {
                get_high(t, R0, i + 8);
                E(0xe4810004);
            }
        }
    if (!load && back && list >> n & 1)     // The first register of the list, stored as it was
    {
        int move = up ? 4 * (int)count : -4 * (int)count;
        unsigned to = low(n) ? n + 4 : R0;
        hn = source(t, n, R0, 0);
        add_offset(t, to, hn, move > 0, true, move > 0 ? move : -move, 0);
        if (!low(n)) put_high(t, R0, n, AL);
    }
    if (list & 0x8000)
    {
        E(0xe5910000);                                          // ldr r0, [r1]
        E(t->thumb ? 0xe3800001 : 0xe3c00003);
        indirect(t, t->cost + 2 * t->g->cost[x->a >> 24][t->thumb]);
    }
    if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
    return !(list & 0x8000) || skip;
}

static bool leave(trans_t *t, const item_t *x, u32 target)
{
    u32 cond = x->op >> 28;
    unsigned cost = t->cost + 2 * t->g->cost[x->a >> 24][t->thumb];
    if (x->op & 0x01000000 && !t->thumb)        // BL
    {
        u32 *skip = cond != AL ? t->out++ : NULL;
        constant(t, R0, x->next);
        put_high(t, R0, 14, AL);
        edge(t, target, cost);
        if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
        return skip;
    }
    if (cond == AL)
    {
        edge(t, target, cost);
        return false;
    }
    if ((target & ~1u) <= x->a)                 // Loops: taken as a rule
    {
        u32 *skip = t->out++;
        edge(t, target, cost);
        *skip = branch(skip, t->out, cond ^ 1, false);
        return true;
    }
    u32 *at = t->out++;
    *at = cond << 28;
    new_exit(t, (exit_t){at, NULL, target, X_EDGE, 0, 0, 0, 0, cost > 255 ? 255 : cost});
    return true;
}

static bool exchange(trans_t *t, const item_t *x)
{
    unsigned m = x->op & 15;
    u32 cond = x->op >> 28, *skip = cond != AL ? t->out++ : NULL;
    if (m == 15) constant(t, R0, x->pc & ~3u);
    else
    {
        unsigned h = source(t, m, R0, 0);
        // To ARM code the low two bits do not count, to Thumb code bit 0 stays.
        E(0xe10f1000);                                          // mrs r1, cpsr
        E(0xe3100001 | h << 16);                                // tst h, #1
        E(0x03c00003 | h << 16);                                // biceq r0, h, #3
        if (h != R0) E(0x11a00000 | h);                         // movne r0, h
        unsigned cost = t->cost + 2 * t->g->cost[x->a >> 24][t->thumb];
        E(0xe2433000 | (cost > 255 ? 255 : cost));
        jump_to(t, (void *)trans_jump_flags, AL, false);
        if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
        return skip;
    }
    indirect(t, t->cost + 2 * t->g->cost[x->a >> 24][t->thumb]);
    if (skip) *skip = branch(skip, t->out, cond ^ 1, false);
    return skip;
}

static bool one(trans_t *t, const item_t *x, u32 target)
{
    u32 op = x->op;
    if (op >> 28 == 15) return true;
    switch (op >> 25 & 7)
    {
    case 0:
        if ((op & 0x90) == 0x90) return op & 0x60 ? transfer(t, x) : multiply(t, x);
        if ((op & 0x0ffffff0) == 0x012fff10) return exchange(t, x);
        // fall through
    case 1:
        if ((op & 0x01900000) == 0x01000000) break;
        return process(t, x);
    case 2: case 3: return transfer(t, x);
    case 4: return transfer_many(t, x);
    case 5: return leave(t, x, target);
    }
    punt(t, x->a);
    return false;
}

static void finish(trans_t *t)
{
    for (unsigned i = 0; i < t->exits; i++)
    {
        const exit_t *x = t->exit + i;
        // Punts already carry their condition, the others test for a hit.
        u32 cond = x->kind == X_READ ? 0 : x->kind == X_WRITE ? 1 : *x->at >> 28;
        *x->at = branch(x->at, t->out, cond, false);
        switch (x->kind)
        {
        case X_EDGE: edge(t, x->key, x->cost); break;
        case X_PUNT:
            if (x->live) load_flags(t, LR);
            constant(t, R0, x->key);
            jump_to(t, (void *)trans_punt, AL, false);
            break;
        case X_READ:
            if (x->live) E(0xe58de000 | T_FLAGS);               // str lr, [sp, #T_FLAGS]
            jump_to(t, x->size == 4 ? (void *)trans_read32 : x->size == 2 ? (void *)trans_read16 : (void *)trans_read8, AL, true);
            if (x->sign) E((x->size == 2 ? 0xe1a00840 : 0xe1a00c40) & ~0x70u);          // lsl
            if (x->sign) E((x->size == 2 ? 0xe1a00840 : 0xe1a00c40) | x->reg << 12);    // asr
            else E(0xe1a00000 | x->reg << 12);
            if (x->live) E(0xe59de000 | T_FLAGS);
            jump_to(t, x->back, AL, false);
            break;
        case X_WRITE:
            if (x->live) E(0xe58d2000 | T_FLAGS);               // str r2, [sp, #T_FLAGS]
            E(0xe1a01000 | x->reg);                             // mov r1, from
            jump_to(t, x->size == 4 ? (void *)trans_write32 : x->size == 2 ? (void *)trans_write16 : (void *)trans_write8, AL, true);
            if (t->in_ram && x->key)
            {
                // r0: the write changed code, maybe the rest of this block.
                E(0xe3500000);
                u32 *over = t->out++;
                if (x->live)
                {
                    E(0xe59d2000 | T_FLAGS);
                    load_flags(t, R2);
                }
                constant(t, R0, x->key);
                jump_to(t, (void *)trans_jump, AL, false);
                *over = branch(over, t->out, 0, false);
            }
            if (x->live) E(0xe59d2000 | T_FLAGS);
            jump_to(t, x->back, AL, false);
            break;
        }
    }
    // Literals. A value used twice is stored once.
    for (unsigned i = 0; i < t->literals; i++)
    {
        unsigned k = 0;
        while (k < i && t->literal[k] != t->literal[i]) k++;
        u32 *at = k < i ? t->user[k] + 2 + (*t->user[k] & 0xfff) / 4 : t->out;
        if (k == i) E(t->literal[i]);
        *t->user[i] |= (u32)(at - t->user[i] - 2) * 4;
    }
}

static unsigned hash(u32 key) { return (key ^ key >> JUMP_BITS) >> 1 & (HEADS - 1); }

static void empty(trans_t *t)
{
    t->top = t->code;
    t->blocks = t->rams = 0;
    t->generation++;
    t->flush = false;
    memset(t->head, 0, sizeof(t->head));
    memset(t->jump, 0xff, HEADS * sizeof(*t->jump));
    memset(t->kills, 0, sizeof(t->kills));
    // Marks of code in RAM. The trap page keeps its own.
    memset(t->g->map_base, 0, GRANULES);
}

static u32 *translate(trans_t *t, u32 key)
{
    gba_t *g = t->g;
    bool thumb = key & 1;
    u32 a = key & ~1u, step = thumb ? 2 : 4, first;
    unsigned region = a >> 24, n = 0;
    if (a == g->hook || !fetch(g, a, thumb, &first)) return NULL;
    if (t->blocks == BLOCKS || t->rams == RAM_BLOCKS || t->code + CODE_WORDS - t->top < ROOM) empty(t);
    t->thumb = thumb;
    t->in_ram = region < 8;
    u32 granule = 0;
    if (t->in_ram)
    {
        granule = (u32)((g->page[a >> PAGE_BITS].write + a - (uintptr_t)g->ram) >> MAP_SHIFT);
        int64_t now = gba_now(g);
        if (now - t->second > GBA_CLOCK / 2)
        {
            t->second = now;
            for (unsigned i = 0; i < GRANULES; i++) t->kills[i] >>= 1;
        }
        if (granule >= GRANULES || t->kills[granule] > 120) return NULL;
    }
    const uint8_t fetch_cost = g->cost[region][thumb];
    t->start = a;
    t->literals = t->exits = 0;
    t->cost = 0;

    // Fetch until the program certainly goes elsewhere.
    bool ended = false;
    for (u32 at = a; n < MOST; n++, at += step)
    {
        u32 op;
        if (at >> PAGE_BITS != a >> PAGE_BITS || at == g->hook || !fetch(g, at, thumb, &op)) break;
        t->op[n] = op;
        u32 wide = thumb ? widen(op) : op;
        if (thumb && op >> 11 == 31) { n++; ended = true; break; }
        if (wide >> 28 != AL) continue;
        unsigned kind = wide >> 25 & 7;
        if (kind == 5 || kind == 7 || sets_pc(wide)) { n++; ended = true; break; }
    }
    if (!n) return NULL;

    // Which flags matter after each instruction, from the end.
    unsigned live = ended ? ALL : flags_needed(g, (a + n * step) | thumb);
    for (unsigned i = n; i--;)
    {
        u32 at = a + i * step, op = t->op[i], wide = thumb ? widen(op) : op;
        if (thumb && wide == NONE)
        {
            t->live[i] = live = ALL;
            continue;
        }
        if ((wide >> 25 & 7) == 5)
        {
            u32 to = thumb ? wide >> 28 == AL ? at + 4 + (u32)((int32_t)(op << 21) >> 20) : at + 4 + (u32)((int32_t)(op << 24) >> 23) :
                     at + 8 + (u32)((int32_t)(op << 8) >> 6);
            unsigned there = flags_needed(g, to | thumb);
            live = wide >> 28 == AL ? there : live | there;
        }
        else if (sets_pc(wide)) live = ALL;     // Whoever comes next may want them
        t->live[i] = live;
        live = (live & ~flags_written(wide)) | flags_read(wide);
    }

    t->out = t->top;
    if (t->in_ram)
    {
        // Entered here again after the code changed, see trans_dirty.
        E(0xe59f0000);                                          // ldr r0, key
        jump_to(t, (void *)trans_jump_flags, AL, false);
        E(key);
    }
    u32 *entry = t->out;
    if (flags_needed(g, key)) E(0xe128f001);                    // msr cpsr_f, r1
    bool on = true;
    unsigned i = 0;
    for (; i < n && on; i++)
    {
        u32 at = a + i * step, op = t->op[i], wide = thumb ? widen(op) : op, to = 0;
        if (t->out - t->top + 12 * t->exits + t->literals > 800 || t->exits > EXITS - 4) break;
        item_t x = {wide, at, at + step, at + 2 * step, t->live[i]};
        t->cost += fetch_cost + (thumb ? thumb_extra(op) : arm7_extra(op));
        if (thumb)
        {
            if (op >> 11 == 9 || op >> 11 == 20) x.pc &= ~3u;
            if (op >> 11 == 30)
            {
                u32 high = at + 4 + (u32)((int32_t)(op << 21) >> 9);
                if (i + 1 < n && t->op[i+1] >> 11 == 31)
                {
                    constant(t, R0, (at + 4) | 1);
                    put_high(t, R0, 14, AL);
                    edge(t, ((high + (t->op[i+1] & 0x7ff) * 2) & ~1u) | 1, t->cost + 3 * fetch_cost);
                    on = false;
                    i++;
                    break;
                }
                constant(t, R0, high);
                put_high(t, R0, 14, AL);
                continue;
            }
            if (op >> 11 == 31 || op >> 11 == 29)
            {
                t->cost -= fetch_cost;
                punt(t, at);
                on = false;
                break;
            }
            to = wide >> 28 == AL ? at + 4 + (u32)((int32_t)(op << 21) >> 20) : at + 4 + (u32)((int32_t)(op << 24) >> 23);
            to |= 1;
        }
        else to = at + 8 + (u32)((int32_t)(op << 8) >> 6);
        on = one(t, &x, to);
    }
    if (on) edge(t, (a + i * step) | thumb, t->cost);
    finish(t);

    block_t *b = t->block + t->blocks++;
    *b = (block_t){key, entry, a + i * step, t->head[hash(key)]};
    t->head[hash(key)] = t->blocks;
    if (t->in_ram)
    {
        t->ram[t->rams++] = t->blocks - 1;
        u32 last = granule + ((b->end - 1) >> MAP_SHIFT) - (a >> MAP_SHIFT);
        for (u32 k = granule; k <= last && k < GRANULES; k++) g->map_base[k] = MAP_CODE;
    }
    // Blocks begin on a cache line.
    while ((uintptr_t)t->out & 31) E(0xe1a00000);
    sync(t->top, t->out);
    t->top = t->out;
    return entry;
}

static u32 *find(trans_t *t, u32 key)
{
    if (t->flush) empty(t);
    jump_t *j = t->jump + hash(key);
    if (j->key == key) return j->entry;
    u32 *entry = NULL;
    for (unsigned i = t->head[hash(key)]; i; i = t->block[i-1].next)
        if (t->block[i-1].key == key)
        {
            entry = t->block[i-1].entry;
            break;
        }
    if (!entry) entry = translate(t, key);
    if (entry) *j = (jump_t){key, entry};
    return entry;
}

// From glue.s. site: the word after the branch that led here, or NULL.
void *trans_resolve(trans_t *t, u32 key, u32 *site)
{
    unsigned generation = t->generation;
    u32 *entry = find(t, key);
    if (entry && site && generation == t->generation)
    {
        site[-3] = branch(site - 3, entry, 12, false);
        sync(site - 3, site - 2);
    }
    return entry;
}

u32 trans_store(gba_t *g, u32 a, u32 v, unsigned size)
{
    g->trans->changed = false;
    gba_write_slow(g, a, v, size);
    return g->trans->changed;
}

void trans_dirty(trans_t *t, u32 index)
{
    if (!t) return;
    gba_t *g = t->g;
    t->changed = true;
    if (index >= GRANULES) return;
    if (t->kills[index] < 255) t->kills[index]++;
    g->map_base[index] = 0;
    unsigned kept = 0;
    for (unsigned i = 0; i < t->rams; i++)
    {
        block_t *b = t->block + t->ram[i];
        u32 from = b->key & ~1u;
        u32 first = (u32)((g->page[from >> PAGE_BITS].write + from - (uintptr_t)g->ram) >> MAP_SHIFT);
        u32 last = first + ((b->end - 1) >> MAP_SHIFT) - (from >> MAP_SHIFT);
        if (index < first || index > last)
        {
            t->ram[kept++] = t->ram[i];
            continue;
        }
        // Out of the tables. Whoever still jumps to it looks up the key again.
        uint16_t *link = t->head + hash(b->key);
        while (*link && *link != t->ram[i] + 1) link = &t->block[*link - 1].next;
        if (*link) *link = b->next;
        jump_t *j = t->jump + hash(b->key);
        if (j->key == b->key) j->key = ~0u;
        *b->entry = branch(b->entry, b->entry - 3, AL, false);
        sync(b->entry, b->entry + 1);
        b->key = ~0u;
    }
    t->rams = kept;
}

void trans_flush(trans_t *t) { if (t) t->flush = true; }

void trans_run(trans_t *t, gba_t *g)
{
    while (g->cycles > 0)
    {
        u32 *entry = find(t, g->r[15] | (g->cpsr & FLAG_T ? 1 : 0));
        if (!entry)
        {
            arm7_run(g, ~0u, 16);
            continue;
        }
        if (trans_enter(g, entry, t, t->jump)) arm7_run(g, ~0u, 1);
    }
}

void trans_close(trans_t *t)
{
    if (!t) return;
    free(t->code);
    free(t->block);
    free(t->jump);
    free(t);
}

trans_t *trans_open(gba_t *g)
{
    trans_t *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->g = g;
    t->code = aligned_alloc(32, CODE_WORDS * 4);
    t->block = malloc(BLOCKS * sizeof(*t->block));
    t->jump = aligned_alloc(32, HEADS * sizeof(*t->jump));
    if (!t->code || !t->block || !t->jump)
    {
        trans_close(t);
        return NULL;
    }
    empty(t);
    return t;
}

#endif
