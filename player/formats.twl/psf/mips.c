// Translates blocks of R3000A code to ARMv5TE. Seven ARM registers are a cache
// of the emulated ones within a block, constants are followed. An address
// that is used more than once in a block is checked once ("anchor"). Whatever
// is rare goes to the interpreter ("punt").
#include <stdlib.h>
#include <string.h>
#include "psx.h"

#ifndef __arm__

// Elsewhere the interpreter does all the work.
mips_t *mips_open(psx_t *p) { return NULL; }
void mips_close(mips_t *t) {}
void mips_run(mips_t *t, psx_t *p) {}
void mips_flush(mips_t *t) {}
bool mips_dirty(mips_t *t, uint32_t at, uint32_t n) { return false; }

#else

#ifdef __NDS__
#include <nds/arm9/cache.h>
#endif

typedef uint32_t u32;

enum {
    CODE_WORDS = 64 * 1024, BLOCKS = 4096, HEADS = 1 << M_JUMP_BITS,
    MOST = 48,                  // Instructions per block
    INLINE = 640,               // Words until a block has to end, in reach of its literals
    ROOM = 2048,                // Words that one block can need
    LITERALS = 128, EXITS = 64, BESIDE = 64,
    R_NUMBER = 35, R_ANCHOR = 36, ANCHORS = 2, REGS = R_ANCHOR + ANCHORS,
    FIRST = 4, LAST = 10, NONE = 0xff,
};
enum { AND, EOR, SUB, RSB, ADD, CMP = 10, CMN, ORR, MOV, BIC, MVN };
enum { EQ, NE, HS, LO, MI, PL, GE = 10, LT, GT, LE, AL };
enum { R0, R1, R2, CYC, SELF = 11, RAM = 12, LR = 14 };
enum { LSL = 0, LSR = 0x20, ASR = 0x40 };
#define NUMBER 0x02000000u      // The second operand is a constant

typedef struct {
    u32 key, *entry;
    u32 end;                    // Address after the last instruction
    uint16_t next;              // Same hash, index + 1
    uint8_t dead, failed;       // failed: how often an anchor was wrong at this time
    u32 when;
} block_t;

typedef struct { u32 key, *entry; } jump_t;

typedef struct {
    u32 *at, *back;             // Branch to fill in, and where to go on
    u32 key;
    uint16_t cost;
    uint8_t kind, address, value, size;
    bool sign, host;            // host: the address is one of ours, less key
    uint8_t guest[LAST + 1 - FIRST];    // To write back, or NONE
} exit_t;
enum { X_EDGE, X_READ, X_WRITE, X_FAIL };

// The host address of an emulated register sits in R_ANCHOR + index while it is
// in host[]. What lies between low and high is known to be RAM.
typedef struct {
    uint8_t g;
    bool stores;                // Nobody watches it
    int32_t moved;              // What was added to the register since then
    int32_t low, high;
} anchor_t;

struct mips {
    psx_t *p;
    u32 *code, *top;
    block_t *block;
    unsigned blocks, generation;
    uint16_t head[HEADS];
    bool flush, dead;           // dead: there are discarded blocks
    u32 mask[LINES];            // Which 32 bytes of a line were translated
    uint8_t kills[LINES];       // How often code there changed lately
    u32 beside[BESIDE];         // Words next to code that were written lately
    int64_t second;
    jump_t *jump;
    // The block in the works
    u32 *out;
    u32 literal[LITERALS], *user[LITERALS];
    unsigned literals;
    exit_t exit[EXITS];
    unsigned exits, cost, clock;
    uint8_t host[REGS];         // 0: not in a register
    bool dirty[REGS], known[REGS];
    u32 value[REGS];
    uint8_t guest[LAST + 1];
    unsigned used[LAST + 1];
    anchor_t anchor[ANCHORS];
    const u32 *here, *last;     // This instruction, and the end of what can follow
    u32 pc;                     // Where the interpreter would have to begin
    unsigned paid;              // Cost up to there
    bool careful;               // No anchors
    u32 wary[256 / 32];         // Blocks that must not have them, by hash
    // Without a translation
    enum { ONE, WALK, STRETCH } way;    // How far the interpreter goes
    u32 seen[HEADS / 32];       // Addresses that ran lately, by hash
    u32 slice;
    int budget;                 // Instructions that may be translated in this slice of time
};

// Returns non-zero if the interpreter should take the next instruction.
extern u32 mips_enter(psx_t *p, void *entry);
extern void mips_punt(void);
extern void mips_fail(void);
extern void mips_edge(void);
extern void mips_jump(void);
extern void mips_read32(void);
extern void mips_read16(void);
extern void mips_read8(void);
extern void mips_write32(void);
extern void mips_write16(void);
extern void mips_write8(void);
extern void mips_part(void);
extern void mips_divide(void);

_Static_assert(offsetof(psx_t, r) == P_R && offsetof(psx_t, pc) == P_PC && offsetof(psx_t, cycles) == P_CYCLES &&
               offsetof(psx_t, ram) == P_RAM && offsetof(psx_t, trans) == P_TRANS && offsetof(psx_t, jump) == P_JUMP, "mips_glue.s");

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

static u32 branch(const u32 *from, const void *to, u32 cond, bool link)
{
    return cond << 28 | (link ? 0x0b000000 : 0x0a000000) | (((const u32 *)to - from - 2) & 0xffffff);
}

static void jump_to(mips_t *t, const void *to, u32 cond, bool link)
{
    u32 *at = t->out++;
    *at = branch(at, to, cond, link);
}

static void op(mips_t *t, unsigned code, unsigned d, unsigned n, u32 operand)
{
    E(0xe0000000 | code << 21 | (code == CMP || code == CMN ? 0x00100000 : 0) | n << 16 | d << 12 | operand);
}

static void copy(mips_t *t, unsigned d, unsigned m) { if (d != m) op(t, MOV, d, 0, m); }

// A constant as operand, or 0.
static u32 encode(u32 v)
{
    for (unsigned r = 0; r < 16; r++)
    {
        u32 x = r ? v << 2*r | v >> (32 - 2*r) : v;
        if (x < 256) return NUMBER | r << 8 | x;
    }
    return 0;
}

// The lowest part of a constant that fits.
static u32 slice(u32 v) { return v ? v & (0xffu << (__builtin_ctz(v) & ~1)) : 0; }

static void constant(mips_t *t, unsigned r, u32 v)
{
    u32 e = encode(v), part = slice(v);
    if (e) op(t, MOV, r, 0, e);
    else if ((e = encode(~v))) op(t, MVN, r, 0, e);
    else if ((e = encode(v - part)))
    {
        op(t, MOV, r, 0, e);
        op(t, ORR, r, r, encode(part));
    }
    else
    {
        t->literal[t->literals] = v;
        t->user[t->literals++] = t->out;
        E(0xe59f0000 | r << 12);
    }
}

// d = n + v, in up to four steps
static void add(mips_t *t, unsigned d, unsigned n, u32 v)
{
    bool down = !encode(v) && (encode(-v) || (int32_t)v < 0);
    if (down) v = -v;
    if (!v) copy(t, d, n);
    while (v)
    {
        u32 part = encode(v) ? v : slice(v);
        op(t, down ? SUB : ADD, d, n, encode(part));
        n = d;
        v -= part;
    }
}

// --- Registers --------------------------------------------------------------

static void store_register(mips_t *t, unsigned r, unsigned g) { E(0xe58b0000 | r << 12 | (P_R + 4 * g)); }

static void drop(mips_t *t, unsigned r)
{
    unsigned g = t->guest[r];
    if (g == NONE) return;
    if (t->dirty[g] && !t->known[g])
    {
        store_register(t, r, g);
        t->dirty[g] = false;
    }
    t->host[g] = 0;
    t->guest[r] = NONE;
}

// Takes the register that was not used for the longest time.
static unsigned take(mips_t *t, unsigned g)
{
    unsigned best = FIRST;
    for (unsigned r = FIRST; r <= LAST; r++)
    {
        if (t->guest[r] == NONE) { best = r; break; }
        if (t->used[r] < t->used[best]) best = r;
    }
    drop(t, best);
    t->guest[best] = g;
    t->host[g] = best;
    t->used[best] = ++t->clock;
    return best;
}

// ARM register with the value of an emulated one. At most four per instruction.
static unsigned use(mips_t *t, unsigned g)
{
    unsigned r = t->host[g];
    if (r)
    {
        t->used[r] = ++t->clock;
        return r;
    }
    r = take(t, g);
    if (t->known[g]) constant(t, r, t->value[g]);
    else E(0xe59b0000 | r << 12 | (P_R + 4 * g));
    return r;
}

// ARM register for a new value.
static unsigned define(mips_t *t, unsigned g)
{
    unsigned r = t->host[g];
    if (r) t->used[r] = ++t->clock;
    else r = take(t, g);
    t->known[g] = false;
    t->dirty[g] = true;
    return r;
}

static void set(mips_t *t, unsigned g, u32 v)
{
    if (!g || (t->known[g] && t->value[g] == v)) return;
    if (t->host[g])
    {
        t->guest[t->host[g]] = NONE;
        t->host[g] = 0;
    }
    t->known[g] = t->dirty[g] = true;
    t->value[g] = v;
}

// Constants go to memory, so that the ends of the block need not know them.
static void settle(mips_t *t)
{
    for (unsigned g = 1; g < R_TEMP; g++)
        if (t->known[g] && t->dirty[g])
        {
            unsigned r = t->host[g];
            if (!r) constant(t, r = R0, t->value[g]);
            store_register(t, r, g);
            t->dirty[g] = false;
        }
}

static void write_back(mips_t *t)
{
    settle(t);
    for (unsigned r = FIRST; r <= LAST; r++)
    {
        unsigned g = t->guest[r];
        if (g == NONE || !t->dirty[g] || g >= R_TEMP) continue;
        store_register(t, r, g);
        t->dirty[g] = false;
    }
}

// --- Ends of blocks ---------------------------------------------------------

static void pay(mips_t *t, unsigned cost)
{
    if (cost > 255) op(t, SUB, CYC, CYC, encode(cost & ~255u));
    E(0xe2530000 | CYC << 12 | (cost & 255));               // subs, for the next branch
}

static void edge(mips_t *t, u32 key, unsigned cost)
{
    pay(t, cost);
    jump_to(t, t->out + 1, GT, false);                      // To be linked
    E(0xe59f0000);                                          // ldr r0, key
    jump_to(t, (void *)mips_edge, AL, true);
    E(key);
}

static void punt(mips_t *t, u32 pc)
{
    write_back(t);
    if (t->cost) pay(t, t->cost);
    constant(t, R0, pc);
    jump_to(t, (void *)mips_punt, AL, false);
}

static exit_t *new_exit(mips_t *t, unsigned kind)
{
    exit_t *x = t->exit + t->exits++;
    memset(x, 0, sizeof(*x));
    x->kind = kind;
    x->cost = t->cost;
    x->at = t->out;
    return x;
}

// --- Instructions -----------------------------------------------------------

#define RS (w >> 21 & 31)
#define RT (w >> 16 & 31)
#define RD (w >> 11 & 31)
#define SA (w >> 6 & 31)
#define IMM ((u32)(int32_t)(int16_t)w)

static void slow_read(mips_t *t, unsigned size) { jump_to(t, size == 4 ? (void *)mips_read32 : size == 2 ? (void *)mips_read16 : (void *)mips_read8, AL, true); }
static void slow_write(mips_t *t, unsigned size) { jump_to(t, size == 4 ? (void *)mips_write32 : size == 2 ? (void *)mips_write16 : (void *)mips_write8, AL, true); }

static void extend(mips_t *t, unsigned d, unsigned m, unsigned size, bool sign)
{
    if (!sign) return copy(t, d, m);
    unsigned n = size == 2 ? 16 : 24;
    op(t, MOV, d, 0, n << 7 | LSL | m);
    op(t, MOV, d, 0, n << 7 | ASR | d);
}

// Load or store with a register or a constant as offset. offset: the second
// operand of the instruction, shift included, or -4095..4095
static void transfer(mips_t *t, u32 cond, bool load, unsigned size, bool sign, unsigned r, unsigned base, bool plus_register, int32_t offset)
{
    u32 w = cond << 28 | base << 16 | r << 12, up = plus_register || offset >= 0 ? 0x01800000 : 0x01000000, n = plus_register ? offset : abs(offset);
    if (size == 4 || (size == 1 && !(load && sign)))
        E(w | up | 0x04000000 | (plus_register ? NUMBER : 0) | (size == 1 ? 0x00400000 : 0) | (load ? 0x00100000 : 0) | n);
    else
        E(w | up | 0x90 | (plus_register ? n : 0x00400000 | (n & 0xf0) << 4 | (n & 15)) | (load ? 0x00100000 : 0) | (load && sign ? 0x40 : 0) | (size == 2 ? 0x20 : 0));
}

// Writes this register?
static bool writes(u32 w, unsigned g)
{
    unsigned c = w >> 26, f = w & 63;
    if (!g) return false;
    if (c == 0) return RD == g && !(f == 8 || (f >= 0x18 && f <= 0x1b) || f == 0x11 || f == 0x13);
    return (c >= 8 && c < 0x28 && RT == g) || (c == 3 && g == 31);
}

static bool adds(u32 w, unsigned g) { return (w >> 26 | 1) == 9 && RS == g && RT == g; }

static void dirty_registers(mips_t *t, exit_t *x)
{
    for (unsigned r = FIRST; r <= LAST; r++)
    {
        unsigned g = t->guest[r];
        x->guest[r - FIRST] = g != NONE && t->dirty[g] && g < R_TEMP ? g : NONE;
    }
}

// An anchor for this access, made now if enough others follow. Or -1.
static int anchor(mips_t *t, u32 w, bool load)
{
    enum { MOST_APART = 1024 };     // Two lines at most
    const unsigned base = RS;
    const int32_t offset = (int16_t)w;
    if (t->careful) return -1;
    for (unsigned k = 0; k < ANCHORS; k++)
    {
        const anchor_t *a = t->anchor + k;
        if (!t->host[R_ANCHOR + k] || a->g != base) continue;
        const int32_t at = a->moved + offset;
        if (at >= a->low && at <= a->high && (load || a->stores)) return k;
    }
    // What comes with the same base
    if (offset <= -2048 || offset >= 2048) return -1;
    int32_t moved = 0, low = offset, high = offset;
    unsigned loads = 0, stores = 0;
    for (const u32 *p = t->here; p < t->last; p++)
    {
        const u32 v = *p;
        const unsigned c = v >> 26;
        if (c >= 0x20 && c < 0x2c && (v >> 21 & 31) == base && c != 0x22 && c != 0x26 && c != 0x27 && c != 0x2a)
        {
            const int32_t at = moved + (int16_t)v;
            if (at > low - MOST_APART && at < low + MOST_APART && at > high - MOST_APART && at < high + MOST_APART)
            {
                if (c < 0x28) loads++;
                else stores++;
                if (at < low) low = at;
                if (at > high) high = at;
            }
        }
        if (adds(v, base)) moved += (int16_t)v;
        else if (writes(v, base)) break;
    }
    if (7 + (stores ? 12 : 0) >= 5 * loads + 10 * stores) return -1;

    unsigned k = 0;
    if (t->host[R_ANCHOR] && (!t->host[R_ANCHOR + 1] || t->used[t->host[R_ANCHOR + 1]] < t->used[t->host[R_ANCHOR]])) k = 1;
    if (t->host[R_ANCHOR + k]) drop(t, t->host[R_ANCHOR + k]);
    settle(t);
    // Both ends in RAM, without the highest three bits
    const unsigned g = use(t, base);
    op(t, MOV, R0, 0, 3 << 7 | LSL | g);
    add(t, R1, R0, low * 8);
    if (high != low)
    {
        add(t, R2, R0, high * 8);
        op(t, ORR, LR, R1, R2);
    }
    op(t, CMP, 0, high != low ? LR : R1, encode(PSX_RAM * 8u));
    exit_t *x = new_exit(t, X_FAIL);
    dirty_registers(t, x);
    x->key = t->pc;
    x->cost = t->paid;
    t->out++;
    if (stores)
    {
        op(t, ADD, R1, RAM, (3 + LINE_BITS) << 7 | LSR | R1);
        E(0xe5500000 | R1 << 16 | R1 << 12 | LINES);                    // ldrb r1, [r1, #-LINES]
        if (high != low)
        {
            op(t, ADD, R2, RAM, (3 + LINE_BITS) << 7 | LSR | R2);
            E(0xe5500000 | R2 << 16 | R2 << 12 | LINES);
            op(t, ORR, R1, R1, R2);
        }
        op(t, CMP, 0, R1, NUMBER | 1);
        exit_t *y = new_exit(t, X_FAIL);
        u32 *at = y->at;
        *y = *x;
        y->at = at;
        t->out++;
    }
    const unsigned r = take(t, R_ANCHOR + k);
    op(t, ADD, r, RAM, 3 << 7 | LSR | R0);
    t->anchor[k] = (anchor_t){base, stores, 0, low, high};
    return k;
}

static void memory(mips_t *t, u32 w, bool load, unsigned size, bool sign)
{
    const bool small = size == 2 || (size == 1 && load && sign);
    if (t->known[RS])
    {
        const u32 a = t->value[RS] + IMM, o = a << 3;
        unsigned r = load ? RT ? define(t, RT) : R0 : use(t, RT);
        if (o >= PSX_RAM * 8u)
        {
            add(t, CYC, CYC, -t->cost);
            constant(t, R0, a);
            if (!load) copy(t, R1, r);
            if (load) slow_read(t, size);
            else slow_write(t, size);
            add(t, CYC, CYC, t->cost);
            if (load) extend(t, r, R0, size, sign);
            return;
        }
        // Rounded, so that the rest fits in the instruction
        const int32_t at = o >> 3 & ~(size - 1), reach = small ? 0x100 : 0x1000;
        int32_t high = (at + reach) & -2 * reach, rest = at - high;
        if (rest == -reach) high -= reach, rest += reach;
        const unsigned from = high ? R1 : RAM;
        if (high) add(t, R1, RAM, high);
        if (!load)
        {
            E(0xe55c0000 | R2 << 12 | (LINES - (at >> LINE_BITS)));     // ldrb r2, [ram, #-..]
            op(t, CMP, 0, R2, NUMBER | 1);
        }
        transfer(t, load ? AL : LO, load, size, sign, r, from, false, rest);
        if (load) return;
        exit_t *x = new_exit(t, X_WRITE);
        t->out++;
        x->back = t->out;
        x->address = from;
        x->key = rest;
        x->value = r;
        x->size = size;
        x->host = true;
        return;
    }
    const int k = anchor(t, w, load);
    if (k >= 0)
    {
        const int32_t at = t->anchor[k].moved + (int32_t)IMM;
        unsigned from = use(t, R_ANCHOR + k), r = load ? RT ? define(t, RT) : R2 : use(t, RT);
        const bool far = small && abs(at) > 255;
        if (far) add(t, R1, from, at);
        transfer(t, AL, load, size, sign, r, far ? R1 : from, false, far ? 0 : at);
        return;
    }
    unsigned base = use(t, RS), r = load ? RT ? define(t, RT) : R2 : use(t, RT), a = base;
    if (IMM) add(t, a = R1, base, IMM);
    op(t, MOV, R0, 0, 3 << 7 | LSL | a);
    op(t, CMP, 0, R0, encode(PSX_RAM * 8u));
    if (!load)
    {
        E(0x308c0000 | R2 << 12 | (3 + LINE_BITS) << 7 | LSR | R0);     // addlo r2, ram, r0, lsr #13
        E(0x35520000 | R2 << 12 | R2 << 16 | LINES);                    // ldrlob r2, [r2, #-LINES]
        E(0x33520001);                                                  // cmplo r2, #1
    }
    if (small)
    {
        op(t, MOV, R0, 0, 3 << 7 | LSR | R0);
        transfer(t, LO, load, size, sign, r, RAM, true, R0);
    }
    else transfer(t, LO, load, size, sign, r, RAM, true, 3 << 7 | LSR | R0);
    exit_t *x = new_exit(t, load ? X_READ : X_WRITE);
    t->out++;
    x->back = t->out;
    x->address = a;
    x->value = r;
    x->size = size;
    x->sign = load && sign;
}

// d = a op b, for operations with two registers.
static void both(mips_t *t, unsigned code, unsigned d, unsigned a, unsigned b)
{
    if (!d) return;
    if (t->known[a] && t->known[b])
    {
        u32 x = t->value[a], y = t->value[b];
        set(t, d, code == ADD ? x + y : code == SUB ? x - y : code == AND ? x & y : code == ORR ? x | y : x ^ y);
        return;
    }
    bool swap = false;
    if (t->known[a] && code != SUB)
    {
        unsigned c = a;
        a = b;
        b = c;
    }
    else if (t->known[a] && encode(t->value[a])) swap = true;
    if (swap)
    {
        unsigned m = use(t, b);
        op(t, RSB, define(t, d), m, encode(t->value[a]));
        return;
    }
    if (t->known[b])
    {
        u32 v = t->value[b], e = encode(v);
        if (!v && code != AND)
        {
            unsigned m = use(t, a);
            copy(t, define(t, d), m);
            return;
        }
        if (code == ADD || code == SUB)
        {
            unsigned n = use(t, a);
            v = code == SUB ? -v : v;
            if (encode(v) || encode(-v) || v + 0x10000 < 0x20000)
            {
                add(t, define(t, d), n, v);
                return;
            }
        }
        else if (e || (code == AND && encode(~v)))
        {
            unsigned n = use(t, a);
            op(t, e ? code : BIC, define(t, d), n, e ? e : encode(~v));
            return;
        }
        else if (v < 0x10000)
        {
            unsigned n = use(t, a), r = define(t, d);
            if (code == AND)
            {
                if (v == 0xffff)
                {
                    op(t, MOV, r, 0, 16 << 7 | LSL | n);
                    op(t, MOV, r, 0, 16 << 7 | LSR | r);
                    return;
                }
                constant(t, R0, v);
                op(t, AND, r, n, R0);
                return;
            }
            op(t, code, r, n, encode(v & 0xff));
            op(t, code, r, r, encode(v & 0xff00));
            return;
        }
    }
    unsigned n = use(t, a), m = use(t, b);
    op(t, code, define(t, d), n, m);
}

static void shift(mips_t *t, unsigned kind, unsigned d, unsigned b, unsigned n)
{
    if (!d) return;
    if (t->known[b])
    {
        u32 v = t->value[b];
        set(t, d, kind == LSL ? v << n : kind == LSR ? v >> n : (u32)((int32_t)v >> n));
        return;
    }
    unsigned m = use(t, b), r = define(t, d);
    if (n) op(t, MOV, r, 0, n << 7 | kind | m);
    else copy(t, r, m);
}

// Leaves the flags.
static void compare(mips_t *t, unsigned a, unsigned b)
{
    const u32 v = t->value[b];
    unsigned n = use(t, a);
    if (!t->known[b]) op(t, CMP, 0, n, use(t, b));
    else if (encode(v)) op(t, CMP, 0, n, encode(v));
    else if (encode(-v)) op(t, CMN, 0, n, encode(-v));
    else
    {
        constant(t, R0, v);
        op(t, CMP, 0, n, R0);
    }
}

static void less(mips_t *t, unsigned d, unsigned a, unsigned b, bool is_signed)
{
    if (t->known[a] && t->known[b])
    {
        set(t, d, is_signed ? (int32_t)t->value[a] < (int32_t)t->value[b] : t->value[a] < t->value[b]);
        return;
    }
    compare(t, a, b);
    unsigned r = define(t, d);
    op(t, MOV, r, 0, NUMBER);
    E((is_signed ? LT : LO) << 28 | 0x03a00001 | r << 12);
}

static void number(mips_t *t, unsigned code, unsigned d, unsigned a, u32 v)
{
    if (!d) return;
    t->known[R_NUMBER] = true;
    t->value[R_NUMBER] = v;
    both(t, code, d, a, R_NUMBER);
    if (!t->host[R_NUMBER]) return;
    t->guest[t->host[R_NUMBER]] = NONE;
    t->host[R_NUMBER] = 0;
}

// Instructions that this can not translate. In a delay slot, jumps count as nothing.
static bool rare(u32 w)
{
    unsigned c = w >> 26, f = w & 63;
    if (c == 0) return f == 0x0c || f == 0x0d;
    return c == 1 ? (w >> 17 & 15) == 8 : c == 0x10 || c == 0x12 || c == 0x1f;
}

static bool jumps(u32 w)
{
    unsigned c = w >> 26, f = w & 63;
    return c == 0 ? f == 8 || f == 9 : c < 8;
}

static unsigned price(u32 w)
{
    unsigned c = w >> 26, f = w & 63;
    if (c == 0) return f == 0x18 || f == 0x19 ? 7 : f == 0x1a || f == 0x1b ? 36 : 1;
    return c >= 0x20 && c <= 0x26 ? 3 : 1;
}

static void translate_one(mips_t *t, u32 w)
{
    switch (w >> 26)
    {
    case 0x00:
        switch (w & 63)
        {
        case 0x00: shift(t, LSL, RD, RT, SA); return;
        case 0x02: shift(t, LSR, RD, RT, SA); return;
        case 0x03: shift(t, ASR, RD, RT, SA); return;
        case 0x04: case 0x06: case 0x07:
        {
            const unsigned kind = (w & 63) == 4 ? LSL : (w & 63) == 6 ? LSR : ASR;
            if (!RD) return;
            if (t->known[RS])
            {
                shift(t, kind, RD, RT, t->value[RS] & 31);
                return;
            }
            unsigned s = use(t, RS), m = use(t, RT);
            op(t, AND, LR, s, NUMBER | 31);
            op(t, MOV, define(t, RD), 0, LR << 8 | 0x10 | kind | m);
            return;
        }
        case 0x10: case 0x12: both(t, ORR, RD, (w & 63) == 0x10 ? R_HI : R_LO, 0); return;
        case 0x11: case 0x13:
        {
            unsigned m = use(t, RS);
            copy(t, define(t, (w & 63) == 0x11 ? R_HI : R_LO), m);
            return;
        }
        case 0x18: case 0x19:
        {
            unsigned a = use(t, RS), b = use(t, RT), low = define(t, R_LO), high = define(t, R_HI);
            E(((w & 63) == 0x18 ? 0xe0c00090 : 0xe0800090) | high << 16 | low << 12 | b << 8 | a);
            return;
        }
        case 0x1a: case 0x1b:
        {
            unsigned a = use(t, RS), b = use(t, RT);
            copy(t, R0, a);
            copy(t, R1, b);
            op(t, MOV, R2, 0, NUMBER | ((w & 63) == 0x1a));
            jump_to(t, (void *)mips_divide, AL, true);
            copy(t, define(t, R_LO), R0);
            copy(t, define(t, R_HI), R1);
            return;
        }
        case 0x20: case 0x21: both(t, ADD, RD, RS, RT); return;
        case 0x22: case 0x23: both(t, SUB, RD, RS, RT); return;
        case 0x24: both(t, AND, RD, RS, RT); return;
        case 0x25: both(t, ORR, RD, RS, RT); return;
        case 0x26: both(t, EOR, RD, RS, RT); return;
        case 0x27:
            both(t, ORR, RD, RS, RT);
            if (RD && t->known[RD]) set(t, RD, ~t->value[RD]);
            else if (RD)
            {
                unsigned r = use(t, RD);
                op(t, MVN, define(t, RD), 0, r);
            }
            return;
        case 0x2a: case 0x2b:
            if (!RD) return;
            less(t, RD, RS, RT, (w & 63) == 0x2a);
            return;
        }
        return;
    case 0x08: case 0x09: number(t, ADD, RT, RS, IMM); return;
    case 0x0a: case 0x0b:
        t->known[R_NUMBER] = true;
        t->value[R_NUMBER] = IMM;
        if (RT) less(t, RT, RS, R_NUMBER, w >> 26 == 0x0a);
        return;
    case 0x0c: number(t, AND, RT, RS, w & 0xffff); return;
    case 0x0d: number(t, ORR, RT, RS, w & 0xffff); return;
    case 0x0e: number(t, EOR, RT, RS, w & 0xffff); return;
    case 0x0f: set(t, RT, w << 16); return;
    case 0x20: memory(t, w, true, 1, true); return;
    case 0x21: memory(t, w, true, 2, true); return;
    case 0x23: memory(t, w, true, 4, false); return;
    case 0x24: memory(t, w, true, 1, false); return;
    case 0x25: memory(t, w, true, 2, false); return;
    case 0x28: memory(t, w, false, 1, false); return;
    case 0x29: memory(t, w, false, 2, false); return;
    case 0x2b: memory(t, w, false, 4, false); return;
    case 0x22: case 0x26: case 0x2a: case 0x2e:
    {
        unsigned a = use(t, RS), v = use(t, RT);
        add(t, CYC, CYC, -t->cost);
        add(t, R0, a, IMM);
        copy(t, R1, v);
        op(t, MOV, R2, 0, NUMBER | w >> 26);
        jump_to(t, (void *)mips_part, AL, true);
        add(t, CYC, CYC, t->cost);
        if (w >> 26 < 0x28 && RT) copy(t, define(t, RT), R0);
        return;
    }
    }
}

// All that do not jump. The cost is counted already.
static void one(mips_t *t, const u32 *at)
{
    const u32 w = *at;
    t->here = at;
    translate_one(t, w);
    for (unsigned k = 0; k < ANCHORS; k++)
    {
        const unsigned r = t->host[R_ANCHOR + k], g = t->anchor[k].g;
        if (!r) continue;
        if (adds(w, g)) t->anchor[k].moved += (int16_t)w;
        else if (writes(w, g)) drop(t, r);
    }
}

// From mips_glue.s
u32 mips_word_part(psx_t *p, u32 a, u32 v, u32 code)
{
    const bool left = !(code & 4);
    const u32 n = (left ? ~a & 3 : a & 3) * 8, x = psx_read(p, a & ~3u, 4);
    if (code < 0x28) return left ? n ? x << n | (v & ((1u << n) - 1)) : x : n ? x >> n | (v & ~(~0u >> n)) : x;
    psx_write(p, a & ~3u, left ? n ? v >> n | (x & ~(~0u >> n)) : v : n ? v << n | (x & ((1u << n) - 1)) : v, 4);
    return v;
}

uint64_t mips_quotient(u32 a, u32 b, u32 is_signed)
{
    u32 low, high;
    if (!b) low = is_signed && (int32_t)a < 0 ? 1 : ~0u, high = a;
    else if (!is_signed) low = a / b, high = a - low * b;
    else if (a == 0x80000000 && b == ~0u) low = a, high = 0;
    else low = (u32)((int32_t)a / (int32_t)b), high = a - low * b;
    return (uint64_t)high << 32 | low;
}

// A jump and its delay slot. Returns false if the block ends here.
static bool leave(mips_t *t, u32 pc, const u32 *at)
{
    const u32 w = at[0], slot = at[1];
    const unsigned code = w >> 26;
    const u32 near = pc + 4 + IMM * 4;
    const bool nothing = jumps(slot);
    unsigned a = RS, b = code == 4 || code == 5 ? RT : 0;
    unsigned cond = code == 4 ? EQ : code == 5 ? NE : code == 6 ? LE : code == 7 ? GT : w >> 16 & 1 ? GE : LT;
    if (code == 0 || code == 2 || code == 3)
    {
        u32 to = ((pc + 4) & 0xf0000000) | (w & 0x3ffffff) << 2;
        if (!code)
        {
            const unsigned link = (w & 63) == 9 ? RD : 0;
            if (t->known[a]) to = t->value[a] & ~3u;
            else if (link == a || (!nothing && writes(slot, a)))
            {
                both(t, ORR, R_TEMP, a, 0);
                a = R_TEMP;
            }
            const bool sure = t->known[a];
            if (link && link == RS) t->careful = true;      // The jump could not be repeated
            set(t, link, pc + 8);
            t->cost += 1 + (nothing ? 1 : price(slot));
            if (!nothing) one(t, at + 1);
            if (!sure)
            {
                unsigned r = use(t, a);
                write_back(t);
                op(t, BIC, R0, r, NUMBER | 3);
                pay(t, t->cost);
                jump_to(t, (void *)mips_jump, AL, false);
                return false;
            }
        }
        else
        {
            if (code == 3) set(t, 31, pc + 8);
            t->cost += 1 + (nothing ? 1 : price(slot));
            if (!nothing) one(t, at + 1);
        }
        write_back(t);
        edge(t, to, t->cost);
        return false;
    }
    int sure = -1;
    if (t->known[a] && t->known[b])
    {
        int32_t x = t->value[a], y = t->value[b];
        sure = cond == EQ ? x == y : cond == NE ? x != y : cond == LE ? x <= 0 : cond == GT ? x > 0 : cond == GE ? x >= 0 : x < 0;
    }
    else if (a == b && code < 6 && code > 3) sure = cond == EQ;
    else if (!nothing && (writes(slot, a) || writes(slot, b)))
    {
        both(t, b ? SUB : ORR, R_TEMP, a, b);
        a = R_TEMP;
        b = 0;
    }
    t->cost += 1 + (nothing ? 1 : price(slot));
    if (!nothing) one(t, at + 1);
    if (sure == 1)
    {
        write_back(t);
        edge(t, near, t->cost);
        return false;
    }
    if (sure == 0) return true;
    settle(t);
    if (t->known[a])
    {
        a = b;
        b = RS;
    }
    compare(t, a, b);
    exit_t *x = new_exit(t, X_EDGE);
    x->key = near;
    x->size = cond;
    t->out++;
    dirty_registers(t, x);
    return true;
}

// Literals, and everything that lies outside of the usual way.
static void finish(mips_t *t)
{
    for (unsigned i = 0; i < t->literals; i++)
    {
        *t->user[i] |= 0x008f0000 | (u32)((t->out - t->user[i] - 2) * 4);
        E(t->literal[i]);
    }
    for (unsigned i = 0; i < t->exits; i++)
    {
        const exit_t *x = t->exit + i;
        *x->at = branch(x->at, t->out, x->kind == X_EDGE ? x->size : HS, false);
        if (x->kind == X_EDGE)
        {
            for (unsigned r = FIRST; r <= LAST; r++) if (x->guest[r - FIRST] != NONE) store_register(t, r, x->guest[r - FIRST]);
            edge(t, x->key, x->cost);
            continue;
        }
        if (x->kind == X_FAIL)
        {
            // The next one is the same, if this one is the first of a pair.
            if (i + 1 < t->exits && x[1].kind == X_FAIL && x[1].key == x->key)
            {
                *x[1].at = branch(x[1].at, t->out, HS, false);
                i++;
            }
            for (unsigned r = FIRST; r <= LAST; r++) if (x->guest[r - FIRST] != NONE) store_register(t, r, x->guest[r - FIRST]);
            if (x->cost) pay(t, x->cost);
            E(0xe59f0000);                                  // ldr r0, pc
            jump_to(t, (void *)mips_fail, AL, false);
            E(x->key);
            continue;
        }
        add(t, CYC, CYC, -x->cost);
        if (x->host)
        {
            op(t, SUB, R0, x->address, RAM);
            add(t, R0, R0, x->key);
        }
        else copy(t, R0, x->address);
        if (x->kind == X_WRITE)
        {
            copy(t, R1, x->value);
            slow_write(t, x->size);
        }
        else slow_read(t, x->size);
        add(t, CYC, CYC, x->cost);
        if (x->kind == X_READ) extend(t, x->value, R0, x->size, x->sign);
        jump_to(t, x->back, AL, false);
    }
}

// --- Blocks -----------------------------------------------------------------

static unsigned hash(u32 key) { return (key ^ key >> M_JUMP_BITS) >> 2 & (HEADS - 1); }

static void empty(mips_t *t)
{
    uint8_t *map = psx_map(t->p);
    t->top = t->code;
    t->blocks = 0;
    t->generation++;
    t->flush = t->dead = false;
    memset(t->head, 0, sizeof(t->head));
    memset(t->jump, 0xff, HEADS * sizeof(*t->jump));
    memset(t->mask, 0, sizeof(t->mask));
    memset(t->kills, 0, sizeof(t->kills));
    memset(t->wary, 0, sizeof(t->wary));
    memset(t->beside, 0xff, sizeof(t->beside));
    for (unsigned i = 0; i < LINES; i++) map[i] &= ~MAP_CODE;
}

static u32 *translate(mips_t *t, u32 key)
{
    psx_t *p = t->p;
    const u32 at = key & (PSX_RAM - 1), *w = (const u32 *)(p->ram + at);
    if (t->blocks == BLOCKS || t->code + CODE_WORDS - t->top < ROOM) empty(t);

    memset(t->host, 0, sizeof(t->host));
    memset(t->dirty, 0, sizeof(t->dirty));
    memset(t->known, 0, sizeof(t->known));
    memset(t->guest, NONE, sizeof(t->guest));
    t->known[0] = true;
    t->value[0] = 0;
    t->careful = t->wary[hash(key) >> 5 & 7] >> (hash(key) & 31) & 1;
    t->literals = t->exits = t->cost = t->clock = 0;

    // Entered here again after the code changed, see mips_dirty.
    t->out = t->top;
    E(0xe59f0000);                                          // ldr r0, key
    jump_to(t, (void *)mips_jump, AL, false);
    E(key);
    u32 *entry = t->out;
    const unsigned most = (PSX_RAM - at) / 4 < MOST ? (PSX_RAM - at) / 4 : MOST;
    unsigned i = 0;
    bool on = true;
    for (t->last = w; t->last < w + most - 1;)
    {
        const u32 v = *t->last++, c = v >> 26;
        if (rare(v)) break;
        if (c == 2 || c == 3 || (c == 0 && jumps(v))) { t->last++; break; }
    }
    while (on)
    {
        const u32 pc = key + 4 * i;
        if (i + 1 >= most || t->out - entry > INLINE || t->exits > EXITS - 4 || t->literals > LITERALS - 48)
        {
            // A jump at the end of the RAM is left to the interpreter.
            if (!i) return NULL;
            write_back(t);
            edge(t, pc, t->cost);
            break;
        }
        if (rare(w[i]) || (jumps(w[i]) && rare(w[i+1])))
        {
            punt(t, pc);
            i += 1 + jumps(w[i]);
            break;
        }
        t->pc = pc;
        t->paid = t->cost;
        if (jumps(w[i]))
        {
            on = leave(t, pc, w + i);
            i += 2;
        }
        else
        {
            t->cost += price(w[i]);
            one(t, w + i++);
        }
    }
    finish(t);
    t->budget -= i;

    block_t *b = t->block + t->blocks++;
    *b = (block_t){.key = key, .entry = entry, .end = key + 4 * i, .next = t->head[hash(key)]};
    t->head[hash(key)] = t->blocks;
    if (t->dead)
    {
        t->budget -= t->blocks >> 6;                        // Takes time as well
        for (unsigned k = 0; k + 1 < t->blocks; k++)
        {
            // Whoever jumps to the old one gets here.
            block_t *old = t->block + k;
            if (!old->dead || old->key != key) continue;
            *old->entry = branch(old->entry, entry, AL, false);
            sync(old->entry, old->entry + 1);
        }
    }
    uint8_t *map = psx_map(p);
    for (u32 k = at >> 5; k <= (at + b->end - key - 1) >> 5; k++)
    {
        t->mask[k >> (LINE_BITS - 5)] |= 1u << (k & 31);
        map[k >> (LINE_BITS - 5)] |= MAP_CODE;
    }
    for (unsigned k = 0; k < BESIDE; k++) if (t->beside[k] - at / 4 < i) t->beside[k] = ~0u;
    // Blocks begin on a cache line.
    while ((uintptr_t)t->out & 31) E(0xe1a00000);
    sync(t->top, t->out);
    t->top = t->out;
    return entry;
}

static void discard(mips_t *t, unsigned i)
{
    // Out of the tables. Whoever still jumps to it looks up the key again.
    block_t *b = t->block + i;
    uint16_t *link = t->head + hash(b->key);
    while (*link && *link != i + 1) link = &t->block[*link - 1].next;
    if (*link) *link = b->next;
    jump_t *j = t->jump + hash(b->key);
    if (j->key == b->key) j->key = ~0u;
    *b->entry = branch(b->entry, b->entry - 3, AL, false);
    sync(b->entry, b->entry + 1);
    b->dead = t->dead = true;
}

static u32 *look_up(mips_t *t, u32 key)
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
    if (entry) *j = (jump_t){key, entry};
    return entry;
}

// Is it time to translate this? Most of the code of a song runs once or all the
// time. And no program may keep us busy with ever new code.
static bool worth(mips_t *t, u32 key)
{
    psx_t *p = t->p;
    const u32 at = key & (PSX_RAM - 1), *w = (const u32 *)(p->ram + at);
    t->way = ONE;
    if (key & 3 || key << 3 >= PSX_RAM * 8u || rare(w[0]) || (jumps(w[0]) && rare(w[1]))) return false;
#ifndef MIPS_EAGER
    t->way = WALK;
    u32 *seen = t->seen + (hash(key) >> 5), bit = 1u << (hash(key) & 31);
    if (!(*seen & bit))
    {
        *seen |= bit;
        return false;
    }
#endif
    const int64_t now = psx_now(p);
    if (now < t->second || now - t->second > PSX_CLOCK / 2)
    {
        t->second = now;
        for (unsigned i = 0; i < LINES; i++) t->kills[i] >>= 1;
        memset(t->seen, 0, sizeof(t->seen));
    }
    if (t->slice != (u32)(now >> 18) + 1)
    {
        t->slice = (now >> 18) + 1;
        t->budget = 2048;
    }
    t->way = STRETCH;
#ifndef MIPS_EAGER
    if (t->budget <= 0) return false;
#endif
    return t->kills[at >> LINE_BITS] <= 60;
}

static u32 *find(mips_t *t, u32 key)
{
    u32 *entry = look_up(t, key);
    if (entry || !worth(t, key)) return entry;
    t->way = ONE;
    entry = translate(t, key);
    if (entry) t->jump[hash(key)] = (jump_t){key, entry};
    return entry;
}

// From mips_glue.s. site: the word after the branch that led here, or NULL.
// What is not there yet is up to mips_run.
void *mips_resolve(mips_t *t, u32 key, u32 *site)
{
    unsigned generation = t->generation;
    u32 *entry = look_up(t, key);
    if (entry && site && generation == t->generation)
    {
        site[-3] = branch(site - 3, entry, GT, false);
        sync(site - 3, site - 2);
    }
    return entry;
}

// Within one line.
bool mips_dirty(mips_t *t, u32 at, u32 n)
{
    if (!t) return false;
    const unsigned line = at >> LINE_BITS, first = at >> 5 & 31, last = (at + n - 1) >> 5 & 31;
    const u32 bits = (~0u << first) & (~0u >> (31 - last)), word = at / 4;
    if (!(t->mask[line] & bits)) return t->mask[line];
    if (t->beside[word % BESIDE] == word && (at & 3) + n <= 4) return true;
    // Variables often follow the code at once. Only when time is short, all
    // blocks near the place go, and with them the need to look at them again.
    const bool exact = t->budget > 0;
    t->budget -= t->blocks >> 6;
    const u32 near = (line << LINE_BITS) + first * 32, past = (line << LINE_BITS) + (last + 1) * 32;
    const u32 from = exact ? word * 4 : near, to = exact ? (at + n + 3) & ~3u : past;
    u32 still = 0;
    bool hit = false;
    for (unsigned i = 0; i < t->blocks; i++)
    {
        const block_t *b = t->block + i;
        const u32 start = b->key & (PSX_RAM - 1), end = start + (b->end - b->key);
        if (b->dead || start >= past || end <= near) continue;
        if (start < to && end > from)
        {
            discard(t, i);
            hit = true;
        }
        else for (u32 k = start > near ? start >> 5 : near >> 5; k < past >> 5 && k * 32 < end; k++) still |= 1u << (k & 31);
    }
    if (hit && t->kills[line] < 255) t->kills[line]++;
    else if (!hit && (at & 3) + n <= 4) t->beside[word % BESIDE] = word;
    t->mask[line] &= ~bits | still;
    return t->mask[line];
}

// Interprets until the program jumps.
static void walk(psx_t *p)
{
    unsigned left = MOST;
    for (u32 last = p->pc - 4; p->cycles > 0 && p->pc == last + 4 && left--;)
    {
        last = p->pc;
        r3000_run(p, ~0u, 1);
    }
}

// An anchor did not hold: the address is not in RAM, or somebody watches the
// lines. Interprets until the program leaves the block.
static void rescue(mips_t *t, psx_t *p)
{
    const u32 pc = p->pc, *code = (const u32 *)(p->ram + (pc & (PSX_RAM - 4))), when = psx_now(p) >> 23;
    u32 w = code[0];
    if (jumps(w)) w = code[1];
    // Lines that were not written since the last checkpoint are no surprise.
    const u32 a = (p->r[RS] + IMM) << 3;
    const bool expected = a < PSX_RAM * 8u && psx_map(p)[a >> (3 + LINE_BITS)] == MAP_CLEAN;
    for (unsigned i = 0; i < t->blocks; i++)
    {
        block_t *b = t->block + i;
        if (b->dead || pc < b->key || pc >= b->end) continue;
        if (b->when != when) b->when = when, b->failed = 0;
        if ((b->failed += expected ? 1 : 16) < 96) continue;
        t->wary[hash(b->key) >> 5 & 7] |= 1u << (hash(b->key) & 31);
        discard(t, i);
    }
    walk(p);
}

void mips_flush(mips_t *t) { if (t) t->flush = true; }

void mips_run(mips_t *t, psx_t *p)
{
    while (p->cycles > 0)
    {
        // With the cache isolated, nothing is stored.
        if (p->sr & 0x10000) r3000_run(p, ~0u, 64);
        else
        {
            u32 *entry = find(t, p->pc);
            const u32 left = entry ? mips_enter(p, entry) : 0;
            if (left == 2) rescue(t, p);
            else if (left) r3000_run(p, ~0u, 1);
            else if (!entry && t->way == WALK) walk(p);
            else if (!entry) r3000_run(p, ~0u, t->way == ONE ? 1 : 64);
        }
    }
}

void mips_close(mips_t *t)
{
    if (!t) return;
    free(t->code);
    free(t->block);
    free(t->jump);
    free(t);
}

mips_t *mips_open(psx_t *p)
{
    mips_t *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->p = p;
    t->code = aligned_alloc(32, CODE_WORDS * 4);
    t->block = malloc(BLOCKS * sizeof(*t->block));
    t->jump = aligned_alloc(32, HEADS * sizeof(*t->jump));
    if (!t->code || !t->block || !t->jump)
    {
        mips_close(t);
        return NULL;
    }
    p->jump = t->jump;
    empty(t);
    return t;
}

#endif
