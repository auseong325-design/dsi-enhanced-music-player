#include <string.h>
#include "c64.h"

// Bits of the status register
enum { C = 1, Z = 2, I = 4, D = 8, B = 16, V = 64, N = 128 };
enum {
    HOME = 0,                       // A return to this address ends a call
    FAR = 1 << 30, FASTEST = 64,    // Clocks between two calls at least
    SENSE = 2,                      // Clocks that a request has to be there before an instruction ends
};

static inline int32_t since(uint32_t now, uint32_t then) { return (int32_t)(now - then); }
static inline uint32_t frame_clocks(const c64_t *c) { return c->ntsc ? 263 * 65 : 312 * 63; }

// --- Interrupts and timers -------------------------------------------------------------

static bool counts(const cia_t *t, int i) { return i ? (t->control[1] & 0x61) == 1 : (t->control[0] & 0x21) == 1; }
static bool chained(const cia_t *t) { return (t->control[1] & 0x41) == 0x41; }

// Handles the underflows of a timer up to now. Returns how many.
static uint32_t underflows(cia_t *t, int i, uint32_t now)
{
    if (!counts(t, i) || since(now, t->next[i]) < 0) return 0;
    uint32_t behind = now - t->next[i], period = t->latch[i] + 1u, n = 1;
    t->flags |= 1 << i;
    if (t->control[i] & 8)
    {
        t->control[i] &= ~1;
        t->count[i] = t->latch[i];
        return 1;
    }
    if (behind >= 8 * period) n += behind / period;
    else for (; behind >= period; behind -= period) n++;
    t->next[i] += n * period;
    return n;
}

static __attribute__((noinline)) void cia_turn(cia_t *t, uint32_t now)
{
    uint32_t n = underflows(t, 0, now);
    underflows(t, 1, now);
    for (int i = 0; i < 2; i++) if (!counts(t, i)) t->next[i] = now + FAR;      // Nothing to do
    if (!n || !chained(t)) return;
    if (n <= t->count[1]) { t->count[1] -= n; return; }
    n -= t->count[1] + 1;
    t->flags |= 2;
    t->count[1] = t->latch[1];
    if (t->control[1] & 8) t->control[1] &= ~1;
    else t->count[1] -= n % (t->latch[1] + 1u);
}

static inline void cia_update(cia_t *t, uint32_t now)
{
    if (since(now, t->next[0]) >= 0 || since(now, t->next[1]) >= 0) cia_turn(t, now);
}

// Clocks until a timer asks for an interrupt.
static int32_t cia_wait(const cia_t *t, uint32_t now)
{
    int32_t wait = FAR, more;
    if (t->mask & 1 && counts(t, 0)) wait = since(t->next[0], now);
    if (!(t->mask & 2)) return wait;
    if (counts(t, 1) && (more = since(t->next[1], now)) < wait) wait = more;
    if (chained(t) && counts(t, 0))
    {
        uint64_t end = (uint64_t)t->count[1] * (t->latch[0] + 1u) + (t->next[0] - now);
        if (end < (uint32_t)wait) wait = end;
    }
    return wait;
}

static unsigned timer_value(const cia_t *t, int i, uint32_t now)
{
    if (!counts(t, i)) return t->count[i];
    int32_t left = since(t->next[i], now) - 1;
    return left < 0 ? 0 : left > t->latch[i] ? t->latch[i] : left;
}

// One of the two sources of the IRQ is on or off since the clock at.
static void irq(c64_t *c, unsigned source, bool on, uint32_t at)
{
    if (!on) c->irq &= ~source;
    else if (!c->call)
    {
        if (!c->irq) c->irq_at = at + SENSE;
        c->irq |= source;
    }
}

// After a change of a CIA: its request, new since the clock at, and the time of the next one.
static __attribute__((noinline)) void cia_look(c64_t *c, int i, uint32_t at)
{
    cia_t *t = &c->cia[i];
    bool on = t->flags & t->mask & 3;
    t->alarm = c->now + (on ? FAR : cia_wait(t, c->now));
    if (!i) irq(c, 1, on, at);
    else if (!on) c->nmi &= ~1;
    else if (!(c->nmi & 1)) c->nmi = 3, c->nmi_at = at + SENSE;     // Bit 0: the line, 1: to be served
}

static uint32_t raster_line(const c64_t *c) { return c->vic[0x12] | (c->vic[0x11] & 128) << 1; }

// The next time the beam is at the line, or at the top if there is no such line.
static void raster_plan(c64_t *c, uint32_t now)
{
    uint32_t line = raster_line(c);
    c->raster = c->frame + (line < c64_lines(c) ? line * c64_line(c) : 0);
    if (since(now, c->raster) >= 0) c->raster += frame_clocks(c);
}

static __attribute__((noinline)) void raster_event(c64_t *c, uint32_t now)
{
    while (since(now, c->frame + frame_clocks(c)) >= 0) c->frame += frame_clocks(c);
    if (raster_line(c) < c64_lines(c))
    {
        c->vic_flags |= 1;
        irq(c, 2, c->vic[0x1a] & 1, c->raster);
    }
    raster_plan(c, now);
}

// Brings all sources of interrupts to c->now.
static void events(c64_t *c)
{
    uint32_t now = c->now;
    if (since(now, c->raster) >= 0) raster_event(c, now);
    for (int i = 0; i < 2; i++)
    {
        uint32_t at = c->cia[i].alarm;
        if (since(now, at) < 0) continue;
        cia_update(&c->cia[i], now);
        cia_look(c, i, at);
    }
}

// The clock up to which nothing interrupts the CPU.
static __attribute__((noinline)) void set_limit(c64_t *c)
{
    uint32_t now = c->now;
    int32_t wait = since(c->end, now), more;
    if (c->call) more = since(c->play_at, now);
    else if (c->irq) more = c->p & I ? FAR : since(c->irq_at, now);
    else
    {
        more = since(c->cia[0].alarm, now) + SENSE;
        int32_t raster = since(c->raster, now) + SENSE;
        if (c->vic[0x1a] & 1 && raster < more) more = raster;
    }
    if (more < wait) wait = more;
    more = c->nmi & 2 ? since(c->nmi_at, now) : since(c->cia[1].alarm, now) + SENSE;
    if (more < wait) wait = more;
    c->limit = now + (wait > 0 ? wait : 0);
}

// --- Input and output ---------------------------------------------------------------------

static void banks(c64_t *c, const uint8_t *rom)
{
    unsigned bank = (c->port_out | ~c->port_dir) & 7;
    uintptr_t ram = (uintptr_t)c->ram;
    c->ram[0] = c->port_dir;
    c->ram[1] = (c->port_out & c->port_dir) | (~c->port_dir & 0x17);
    uintptr_t *map = c->map;
    for (int i = 0; i < 16; i++) map[17 - i] = ram;
    map[1] = map[0] = ram - 0x10000;
    if (rom)
    {
        uintptr_t basic = (uintptr_t)rom, kernal = basic + 0x1000 - 0xe000;
        if ((bank & 3) == 3) map[17 - 10] = basic - 0xa000, map[17 - 11] = basic - 0xb000;
        if (bank & 2) map[17 - 14] = map[17 - 15] = kernal;
        if (bank & 3 && !(bank & 4)) map[17 - 13] = basic - 0xd000;
    }
    bool io = bank & 4 && bank & 3;
    if (io) map[17 - 13] = 0;
    c->io = io ? 0xd000 : 0x20000;
}

// The chip at an address in the I/O area. 255: none
static unsigned sid_at(const c64_t *c, unsigned address)
{
    unsigned page = address >> 8 & 15, slot = address >> 5 & 31;
    return c->slot[page < 14 ? slot : 32 + (slot & 15)];
}

static unsigned cia_read(c64_t *c, int i, unsigned reg, uint32_t t)
{
    cia_t *cia = &c->cia[i];
    unsigned v;
    switch (reg)
    {
    case 0: return i ? (cia->port[0] & cia->port[2] & 0x3f) | (~cia->port[2] & 0x3f) | 0xc0 : 0xff;
    case 1: return i ? cia->port[1] : 0xff;         // No key is down
    case 2: case 3: return cia->port[reg];
    case 4: case 5: case 6: case 7:
        cia_update(cia, t);
        v = timer_value(cia, (reg - 4) >> 1, t);
        return reg & 1 ? v >> 8 : v & 255;
    case 8: return t / 98525 % 10;                  // Time of day, only what moves
    case 9: v = t / 985248 % 60; return v / 10 << 4 | v % 10;
    case 12: return cia->serial;
    case 13:
        cia_update(cia, t);
        v = cia->flags;
        cia->flags = 0;
        if (!(v & cia->mask & 3)) return v;
        // A request that nobody saw yet is on its way all the same.
        if (i && !(c->nmi & 1)) c->nmi = 2, c->nmi_at = t + SENSE;
        c->now = t;
        cia_look(c, i, t);
        set_limit(c);
        return v | 128;
    case 14: case 15: return cia->control[reg - 14];
    }
    return 0;
}

static void cia_write(c64_t *c, int i, unsigned reg, unsigned v, uint32_t t)
{
    cia_t *cia = &c->cia[i];
    int k = (reg - 4) >> 1;
    if (reg < 4) { cia->port[reg] = v; return; }
    c->now = t;
    cia_update(cia, t);
    if (reg < 8)
    {
        if (reg & 1)
        {
            cia->latch[k] = (cia->latch[k] & 255) | v << 8;
            if (!(cia->control[k] & 1)) cia->count[k] = cia->latch[k];
        }
        else cia->latch[k] = (cia->latch[k] & 0xff00) | v;
    }
    else if (reg == 12) cia->serial = v;
    else if (reg == 13)
    {
        if (v & 128) cia->mask |= v & 31;
        else cia->mask &= ~v;
    }
    else if (reg >= 14)
    {
        k = reg - 14;
        bool ran = counts(cia, k);
        unsigned left = timer_value(cia, k, t);
        cia->control[k] = v & ~16;
        if (v & 16) left = cia->latch[k];
        cia->count[k] = left;
        if (counts(cia, k) && (!ran || v & 16)) cia->next[k] = t + left + 3;
    }
    cia_look(c, i, t);
    set_limit(c);
}

static __attribute__((noinline)) unsigned io_read(c64_t *c, unsigned address, uint32_t t)
{
    unsigned reg = address & 63;
    switch (address >> 8 & 15)
    {
    case 0: case 1: case 2: case 3:
        if (reg == 0x12 || reg == 0x11)
        {
            uint32_t at = t - c->frame;
            while (at >= frame_clocks(c)) at -= frame_clocks(c);
            unsigned line = c->ntsc ? at / 65 : at / 63;
            return reg == 0x12 ? line & 255 : (c->vic[0x11] & 127) | (line >> 1 & 128);
        }
        if (reg == 0x19)
        {
            c->now = t;
            events(c);
            set_limit(c);
            return c->vic_flags | 0x70 | (c->vic_flags & c->vic[0x1a] ? 128 : 0);
        }
        if (reg == 0x1a) return c->vic[reg] | 0xf0;
        return reg == 0x1e || reg == 0x1f ? 0 : reg < 0x2f ? c->vic[reg] : 255;
    case 8: case 9: case 10: case 11:
        return c->color[address & 1023] | 0xf0;
    case 12: case 13:
        return cia_read(c, address >> 8 & 1, address & 15, t);
    }
    unsigned i = sid_at(c, address);
    if (i >= (unsigned)c->chips) return 0;
    reg = address & 31;
    if (reg < 0x19 || reg > 0x1c) return c->bus;
    sid_flush(c->sid);
    return c->bus = sid_read(c->sid->sid + i, t, reg);
}

// The chips do what they are told later, when their code is in the cache.
static inline void sid_order(c64_t *c, unsigned chip, unsigned reg, unsigned v, uint32_t t)
{
    desk_t *d = c->sid;
    c->bus = v;
    if (chip >= (unsigned)c->chips || reg > 24) return;
    if (d->queued == QUEUE) sid_flush(d);
    d->queue[d->queued++] = (order_t){t, chip << 16 | reg << 8 | v};
}

static __attribute__((noinline)) void io_write(c64_t *c, unsigned address, unsigned v, uint32_t t)
{
    unsigned reg = address & 63;
    switch (address >> 8 & 15)
    {
    case 0: case 1: case 2: case 3:
        c->now = t;
        if (reg != 0x19 && c->vic[reg] == v) return;
        if (reg != 0x19 && reg != 0x1a && reg != 0x11 && reg != 0x12) { c->vic[reg] = v; return; }
        events(c);
        if (reg == 0x19) c->vic_flags &= ~v;
        else c->vic[reg] = v;
        if (reg < 0x19) raster_plan(c, t);
        irq(c, 2, c->vic_flags & c->vic[0x1a] & 1, t);
        set_limit(c);
        return;
    case 8: case 9: case 10: case 11:
        c->color[address & 1023] = v & 15;
        return;
    case 12: case 13:
        cia_write(c, address >> 8 & 1, address & 15, v, t);
        return;
    }
    sid_order(c, sid_at(c, address), address & 31, v, t);
}

static void port_write(c64_t *c, unsigned address, unsigned v)
{
    if (address) c->port_out = v;
    else c->port_dir = v;
    banks(c, c->rom);
}

// --- Rare instructions ------------------------------------------------------------------------

static unsigned peek(c64_t *c, unsigned address, uint32_t t)
{
    uintptr_t from = c->map[17 - (address >> 12)];
    return from ? *(const uint8_t *)(from + address) : io_read(c, address, t);
}

// Some players of samples jump into the registers of a CIA: a JMP that takes its address from a
// timer, or an RTI whose look at the next byte answers the interrupt. Returns the place of these
// bytes less the address.
static __attribute__((noinline)) uintptr_t window(c64_t *c, unsigned at, uint32_t t)
{
    unsigned first = io_read(c, at, t), code = first | io_read(c, (at + 1) & 0xffff, t + 1) << 8;
    // Only a long instruction gets to the third byte.
    if ((first & 12) == 12) code |= io_read(c, (at + 2) & 0xffff, t + 2) << 16;
    c->window[0] = code;
    return (uintptr_t)c->window - at;
}

static unsigned fetch(const c64_t *c, unsigned address)
{
    uintptr_t from = c->map[17 - (address >> 12)];
    return from ? *(const uint8_t *)(from + address) : c->ram[address];
}

static void poke(c64_t *c, unsigned address, unsigned v, uint32_t t)
{
    if (address - c->io < 0x1000) { io_write(c, address, v, t); return; }
    c->ram[address] = v;
    if (address < 2) port_write(c, address, v);
}

static void set_nz(c64_t *c, unsigned v) { c->p = (c->p & ~(N | Z)) | (v & 128) | (v & 255 ? 0 : Z); }

static void add(c64_t *c, unsigned m)
{
    unsigned a = c->a, carry = c->p & C, sum = a + m + carry;
    unsigned p = c->p & ~(N | V | Z | C);
    if (!(sum & 255)) p |= Z;
    if (c->p & D)
    {
        unsigned low = (a & 15) + (m & 15) + carry;
        if (low > 9) low = ((low + 6) & 15) + 16;
        sum = (a & 0xf0) + (m & 0xf0) + low;
        p |= (sum & N) | (~(a ^ m) & (a ^ sum) & 128) >> 1;
        if (sum > 0x9f) sum += 0x60;
    }
    else p |= (sum & N) | (~(a ^ m) & (a ^ sum) & 128) >> 1;
    c->p = p | (sum > 255 ? C : 0);
    c->a = sum;
}

static void subtract(c64_t *c, unsigned m)
{
    unsigned a = c->a, borrow = ~c->p & C, sum = a - m - borrow;
    unsigned p = c->p & ~(N | V | Z | C);
    p |= (sum & N) | (sum & 255 ? 0 : Z) | ((a ^ m) & (a ^ sum) & 128) >> 1 | (sum < 256 ? C : 0);
    if (c->p & D)
    {
        int low = (int)(a & 15) - (int)(m & 15) - (int)borrow, high = (int)(a >> 4) - (int)(m >> 4);
        if (low < 0) low -= 6, high--;
        if (high < 0) high -= 6;
        sum = (high << 4) | (low & 15);
    }
    c->p = p;
    c->a = sum;
}

static void compare(c64_t *c, unsigned r, unsigned m)
{
    set_nz(c, r - m);
    c->p = (c->p & ~C) | (r >= m);
}

// The instructions without a name in the manual, and the first two above in decimal mode.
// Registers are those of c, pc after the opcode. Returns the clocks.
static __attribute__((noinline)) int odd(c64_t *c, unsigned op, uint32_t t)
{
    // Clocks and kind of the address by the low five bits
    enum { IMM, ZP, ZPX, ZPY, ABS, ABX, ABY, INX, INY, IMP };
    uint8_t *ram = c->ram;
    unsigned mode = op & 31, at = 0, m = 0, group = op >> 5;
    bool lax = group == 5, sax = group == 4, rmw = (op & 3) == 3 && !lax && !sax;
    int clocks;
    uint8_t code[2] = {fetch(c, c->pc), fetch(c, (c->pc + 1) & 0xffff)};
    static const uint8_t modes[32] = {
        IMM, INX, IMM, INX, ZP, ZP, ZP, ZP, IMP, IMM, IMP, IMM, ABS, ABS, ABS, ABS,
        IMP, INY, IMP, INY, ZPX, ZPX, ZPX, ZPX, IMP, ABY, IMP, ABY, ABX, ABX, ABX, ABX};
    unsigned kind = modes[mode], base = 0, index = 0;
    if ((op & 0xdf) == 0x97 || op == 0xb7) kind = ZPY;
    if (op == 0x9e || op == 0x9f || op == 0xbf || op == 0xbe) kind = ABY;
    if (op == 0x9b || op == 0xbb) kind = ABY;
    switch (kind)
    {
    case IMM: at = c->pc++; clocks = 2; break;
    case ZP: at = code[0], c->pc++; clocks = 3; break;
    case ZPX: at = (code[0] + c->x) & 255, c->pc++; clocks = 4; break;
    case ZPY: at = (code[0] + c->y) & 255, c->pc++; clocks = 4; break;
    case ABS: at = code[0] | code[1] << 8, c->pc += 2; clocks = 4; break;
    case ABX: base = code[0] | code[1] << 8, index = c->x, c->pc += 2; clocks = 4; break;
    case ABY: base = code[0] | code[1] << 8, index = c->y, c->pc += 2; clocks = 4; break;
    case INX: at = (code[0] + c->x) & 255, at = ram[at] | ram[(at + 1) & 255] << 8, c->pc++; clocks = 6; break;
    case INY: base = ram[code[0]] | ram[(code[0] + 1) & 255] << 8, index = c->y, c->pc++; clocks = 5; break;
    default: clocks = 2; break;
    }
    bool indexed = kind == ABX || kind == ABY || kind == INY, crossed = indexed && ((base & 255) + index) > 255;
    if (indexed) at = (base + index) & 0xffff;
    bool store = sax && op != 0x8b;
    if (indexed && (rmw || (store && (op & 3) != 0) || op == 0x9c)) clocks++;
    else if (crossed) clocks++;
    if (rmw && (op & 31) != 11 && op != 0xeb) clocks += 2;
    // Reads
    bool reads = kind != IMP && !store;
    if (reads) m = kind == IMM ? code[0] : peek(c, at, t + clocks - (rmw && kind != IMM ? 3 : 1));
    unsigned a = c->a;
    switch (op)
    {
    case 0x0b: case 0x2b:                           // ANC
        c->a = a & m;
        set_nz(c, c->a);
        c->p = (c->p & ~C) | c->a >> 7;
        return clocks;
    case 0x4b:                                      // ALR
        a &= m;
        c->a = a >> 1;
        set_nz(c, c->a);
        c->p = (c->p & ~C) | (a & 1);
        return clocks;
    case 0x6b:                                      // ARR
    {
        unsigned r = (a & m) >> 1 | (c->p & C) << 7, old = a & m;
        set_nz(c, r);
        c->p &= ~(C | V);
        c->p |= (r ^ r << 1) & V;
        if (c->p & D)
        {
            unsigned out = r;
            if ((old & 15) + (old & 1) > 5) out = (out & 0xf0) | ((out + 6) & 15);
            if ((old & 0xf0) + (old & 16) > 0x50) out = (out + 0x60) & 255, c->p |= C;
            r = out;
        }
        else c->p |= r >> 6 & 1;
        c->a = r;
        return clocks;
    }
    case 0x8b: c->a = (a | 0xee) & c->x & m; set_nz(c, c->a); return clocks;        // ANE
    case 0xab: c->a = c->x = (a | 0xee) & m; set_nz(c, c->a); return clocks;        // LXA
    case 0xcb:                                      // SBX
    {
        unsigned r = a & c->x;
        compare(c, r, m);
        c->x = r - m;
        return clocks;
    }
    case 0xeb: subtract(c, m); return clocks;
    case 0xbb: c->a = c->x = c->s = m & c->s; set_nz(c, c->a); return clocks;       // LAS
    case 0x9b: case 0x9c: case 0x9e: case 0x9f: case 0x93:      // TAS, SHY, SHX, SHA
    {
        unsigned v = op == 0x9c ? c->y : op == 0x9e ? c->x : a & c->x;
        if (op == 0x9b) c->s = v;
        v &= (base >> 8) + 1;
        if (crossed) at = (at & 255) | v << 8;
        poke(c, at & 0xffff, v, t + clocks - 1);
        return clocks;
    }
    }
    if ((op & 3) == 1 || (op & 3) == 0 || (op & 3) == 2)
    {
        // ADC and SBC in decimal mode. The others only read.
        if ((op & 0xe3) == 0x61) add(c, m);
        else if ((op & 0xe3) == 0xe1) subtract(c, m);
        return clocks;
    }
    if (sax) { poke(c, at, a & c->x, t + clocks - 1); return clocks; }
    if (lax) { c->a = c->x = m; set_nz(c, m); return clocks; }
    poke(c, at, m, t + clocks - 2);
    unsigned carry = c->p & C;
    switch (group)
    {
    case 0: case 1: c->p = (c->p & ~C) | m >> 7; m = (m << 1 | (group ? carry : 0)) & 255; break;
    case 2: case 3: c->p = (c->p & ~C) | (m & 1); m = m >> 1 | (group == 3 ? carry << 7 : 0); break;
    case 6: m = (m - 1) & 255; break;
    case 7: m = (m + 1) & 255; break;
    }
    poke(c, at, m, t + clocks - 1);
    switch (group)
    {
    case 0: c->a |= m; set_nz(c, c->a); break;
    case 1: c->a &= m; set_nz(c, c->a); break;
    case 2: c->a ^= m; set_nz(c, c->a); break;
    case 3: add(c, m); break;
    case 6: compare(c, a, m); break;
    case 7: subtract(c, m); break;
    }
    return clocks;
}

// Reads, changes and writes a register, which sees the old value first.
static __attribute__((noinline)) void change(c64_t *c, unsigned op, unsigned at, uint32_t t)
{
    unsigned m = io_read(c, at, t - 3), carry = c->p & C, out = carry;
    io_write(c, at, m, t - 2);
    switch (op >> 5)
    {
    case 0: case 1: out = m >> 7; m = (m << 1 | (op >> 5 ? carry : 0)) & 255; break;
    case 2: case 3: out = m & 1; m = m >> 1 | (op >> 5 == 3 ? carry << 7 : 0); break;
    case 6: m = (m - 1) & 255; break;
    case 7: m = (m + 1) & 255; break;
    }
    set_nz(c, m);
    c->p = (c->p & ~C) | out;
    io_write(c, at, m, t - 1);
}

// The clock when `left` are left, less one, and back
#define CLOCK(left) (c->limit + ~(left))
static __attribute__((noinline)) unsigned get(c64_t *c, unsigned at, int clocks)
{
    uint32_t t = CLOCK(c->left);
    unsigned v = io_read(c, at, t + clocks - 1);
    c->left = CLOCK(t);
    return v;
}

static __attribute__((noinline)) void put(c64_t *c, unsigned at, unsigned v, int clocks)
{
    uint32_t t = CLOCK(c->left);
    if (at >> 10 == 0xd400 >> 10) { sid_order(c, c->slot[at >> 5 & 31], at & 31, v, t + clocks - 1); return; }
    io_write(c, at, v, t + clocks - 1);
    c->left = CLOCK(t);
}

// --- Waiting ------------------------------------------------------------------------------------

// The loop from `from` to `to` ran once and changed no register. If it only waits,
// returns the clock up to which nothing changes for it, else now.
static __attribute__((noinline)) uint32_t waits(c64_t *c, unsigned from, unsigned to, uint32_t now)
{
    uint32_t until = c->limit;
    if (to - from > 24) return now;
    for (unsigned at = from; at < to;)
    {
        unsigned op = fetch(c, at), low = fetch(c, (at + 1) & 0xffff), high = fetch(c, (at + 2) & 0xffff);
        unsigned address = 0x10000, size;
        switch (op)
        {
        case 0xea: case 0x18: case 0x38: case 0xb8: size = 1; break;                        // NOP CLC SEC CLV
        case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xb0: case 0xd0: case 0xf0: // Branches
        case 0xa9: case 0xa2: case 0xa0: case 0xc9: case 0xe0: case 0xc0: case 0x29: case 0x09: case 0x49:
            size = 2; break;
        case 0xa5: case 0xa6: case 0xa4: case 0xc5: case 0xe4: case 0xc4: case 0x24: case 0x25: case 0x05: case 0x45:
            size = 2, address = low; break;
        case 0xad: case 0xae: case 0xac: case 0xcd: case 0xec: case 0xcc: case 0x2c: case 0x2d: case 0x0d: case 0x4d:
            size = 3, address = low | high << 8; break;
        case 0x4c: size = 3; break;
        default: return now;
        }
        at += size;
        if (address - c->io >= 0x1000) continue;
        uint32_t next = now;
        if (address == 0xd011 || address == 0xd012)
        {
            uint32_t past = now - c->frame, line = c64_line(c);
            next = now + line - past % line;
        }
        else if (address == 0xd019 && !(c->vic_flags & 1)) next = c->raster;
        else if ((address == 0xdc0d || address == 0xdd0d) && !c->cia[address >> 8 & 1].flags)
        {
            const cia_t *cia = &c->cia[address >> 8 & 1];
            next = now + FAR;
            for (int i = 0; i < 2; i++) if (counts(cia, i) && since(cia->next[i], next) < 0) next = cia->next[i];
        }
        else if (address == 0xdc00 || address == 0xdc01 || (address >= 0xd800 && address < 0xdc00)) continue;
        if (since(next, until) < 0) until = next;
    }
    return until;
}

// --- The CPU --------------------------------------------------------------------------------------

#define ROW(h) &&o_##h##0, &&o_##h##1, &&o_##h##2, &&o_##h##3, &&o_##h##4, &&o_##h##5, &&o_##h##6, &&o_##h##7, \
    &&o_##h##8, &&o_##h##9, &&o_##h##a, &&o_##h##b, &&o_##h##c, &&o_##h##d, &&o_##h##e, &&o_##h##f

// The byte comes first, as it takes the longest to be there.
#define NEXT(clocks) \
    { \
        unsigned next_ = *pc++; \
        const void *const *jump_ = c->jump; \
        left -= clocks; \
        if (left < 0) goto out; \
        goto *jump_[next_]; \
    }
#define OP(code, clocks, WORK) o_##code: WORK NEXT(clocks)
// Time of the clock n of this instruction
#define AT(n) (CLOCK(left) + (n))
// map[17 - block], right in front of the memory
#define MAP(address) (((const uintptr_t *)ram)[~(int)((address) >> 12)])
// The next instruction is at an address, after some clocks that NEXT counts.
#define PLACE(target, clocks) \
    { \
        unsigned go_ = target; \
        uintptr_t base_ = MAP(go_); \
        if (!base_) { at = go_; m = clocks; goto enter; } \
        c->base = base_; \
        pc = (const uint8_t *)(base_ + go_); \
    }
#define HERE ((unsigned)((uintptr_t)pc - c->base) & 0xffff)

// Addresses. The I/O area is a matter for the labels input and output below.
#define IMM m = *pc++;
#define ZP at = *pc++;
#define ZPX at = (*pc++ + x) & 255;
#define ZPY at = (*pc++ + y) & 255;
#define ABS at = pc[0] | pc[1] << 8; pc += 2;
#define ABX at = pc[0] + x; left -= at >> 8; at += pc[1] << 8; pc += 2;
#define ABY at = pc[0] + y; left -= at >> 8; at += pc[1] << 8; pc += 2;
#define INX m = (*pc++ + x) & 255; at = ram[m] | ram[(m + 1) & 255] << 8;
#define INY m = *pc++; at = ram[m] + y; left -= at >> 8; at += ram[(m + 1) & 255] << 8;
// The same for stores, which always take the clock for another page
#define ABX_W at = (pc[0] + (pc[1] << 8) + x) & 0xffff; pc += 2;
#define ABY_W at = (pc[0] + (pc[1] << 8) + y) & 0xffff; pc += 2;
#define INY_W m = *pc++; at = (ram[m] + (ram[(m + 1) & 255] << 8) + y) & 0xffff;

#define READ_ZP m = ram[at];
#define READ(clocks) \
    { \
        uintptr_t from_ = MAP(at); \
        if (!from_) { m = clocks; goto input; } \
        m = *(const uint8_t *)(from_ + at); \
    }
#define WRITE(value, clocks) \
    { \
        if (at - c->io < 0x1000) { m = value | (clocks) << 8; goto output; } \
        ram[at] = value; \
        PORT(value, clocks) \
    }
#define WRITE_ZP(value, clocks) { ram[at] = value; PORT(value, clocks) }
// The first two bytes change what the CPU sees.
#define PORT(value, clocks) if (at < 2) { left -= clocks; m = value; goto port; }

#define ORA nz = a |= m;
#define AND nz = a &= m;
#define EOR nz = a ^= m;
#define LDA nz = a = m;
#define LDX nz = x = m;
#define LDY nz = y = m;
#define COMPARE(r) { unsigned r_ = r - m; cy = r_ >> 31 ^ 1; nz = r_ & 255; }
#define CMP COMPARE(a)
#define CPX COMPARE(x)
#define CPY COMPARE(y)
#define BIT nz = (m & 128) << 1 | (a & m); c->over = m << 1;
#define ADC(clocks) { if (c->p & D) { left -= clocks; goto decimal_add; } unsigned r_ = a + m + cy; c->over = ~(a ^ m) & (a ^ r_); cy = r_ >> 8; nz = a = r_ & 255; }
#define SBC(clocks) { if (c->p & D) { left -= clocks; goto decimal_subtract; } unsigned r_ = a - m - 1 + cy; c->over = (a ^ m) & (a ^ r_); cy = r_ >> 31 ^ 1; nz = a = r_ & 255; }

// Read, change, write
#define CHANGE_ZP(clocks, WORK) { m = ram[at]; WORK ram[at] = m; PORT(m, clocks) }
#define CHANGE(clocks, WORK) \
    { \
        uintptr_t from_ = MAP(at); \
        if (!from_) { left -= clocks; goto change; } \
        m = *(const uint8_t *)(from_ + at); \
        WORK \
        ram[at] = m; \
        PORT(m, clocks) \
    }
#define ASL cy = m >> 7; nz = m = m << 1 & 255;
#define ROL { unsigned r_ = m << 1 | cy; cy = r_ >> 8; nz = m = r_ & 255; }
#define LSR cy = m & 1; nz = m = m >> 1;
#define ROR { unsigned r_ = m | cy << 8; cy = m & 1; nz = m = r_ >> 1; }
#define INC nz = m = (m + 1) & 255;
#define DEC nz = m = (m - 1) & 255;

#define BRANCH(code, yes) \
    o_##code: \
    { \
        int by_ = (int8_t)*pc++; \
        if (!(yes)) NEXT(2) \
        from = (uintptr_t)pc; \
        pc += by_; \
        if ((from ^ (uintptr_t)pc) >> 8) goto far; \
        if (by_ < 0) goto back; \
        NEXT(3) \
    }

#define PUSH(v) ram[0x100 + c->s--] = v;
#define PULL ram[0x100 + ++c->s]
#define PUSH_PC(v) { unsigned s_ = c->s; c->s = s_ - 2; ram[0x100 + s_] = (v) >> 8; ram[0x100 + ((s_ - 1) & 255)] = v; }
#define PULL_PC(to) { unsigned s_ = c->s; c->s = s_ + 2; to = ram[0x100 + ((s_ + 1) & 255)] | ram[0x100 + ((s_ + 2) & 255)] << 8; }
#define FLAGS (c->p & (I | D)) | (nz & 0x180 ? N : 0) | (nz & 255 ? 0 : Z) | cy | (c->over >> 1 & V)
#define SET_FLAGS(v) { unsigned f_ = v; c->p = f_; cy = f_ & C; c->over = f_ << 1; nz = f_ & Z ? (f_ & N) << 1 : f_ & N ? N : 1; }
#define SAVE { c->pc = HERE; c->a = a; c->x = x; c->y = y; c->p = FLAGS; }
#define LOAD { a = c->a; x = c->x; y = c->y; SET_FLAGS(c->p) PLACE(c->pc, 0) }

// The compiler does not see which of the 256 parts matter. These stay in their registers.
#ifdef __arm__
#define IN(name) __asm__(name)
#else
#define IN(name)
#endif
#define c ((c64_t *)(ram - offsetof(c64_t, ram)))

static void cpu(c64_t *machine)
{
    static const void *const table[256] = {
        ROW(0), ROW(1), ROW(2), ROW(3), ROW(4), ROW(5), ROW(6), ROW(7),
        ROW(8), ROW(9), ROW(a), ROW(b), ROW(c), ROW(d), ROW(e), ROW(f)};
    // One register for the memory and everything in front of it. It must not be r11, which
    // may be the frame pointer: what is written through that is taken for local.
    register uint8_t *ram IN("r10") = machine->ram;
    register const uint8_t *pc IN("r9");
    register int left IN("r11");
    register unsigned a IN("r4"), x IN("r5"), y IN("r6"), nz IN("r7"), cy IN("r8");
    unsigned m = 0, at = 0;
    uintptr_t from = 0;
    c->jump = table;
    left = CLOCK(c->now);
    LOAD
    NEXT(0)

    // What players use most comes first and close together, as measured with seventeen songs. It
    // stays in the cache of 8 KiB then.
    BRANCH(f0, !(nz & 255))
    OP(bd, 4, ABX READ(4) LDA)
    OP(ad, 4, ABS READ(4) LDA)
    BRANCH(d0, nz & 255)
    OP(8d, 4, ABS WRITE(a, 4))
    OP(b9, 4, ABY READ(4) LDA)
    OP(9d, 5, ABX_W WRITE(a, 5))
    OP(29, 2, IMM AND)
    OP(a5, 3, ZP READ_ZP LDA)
    OP(a9, 2, IMM LDA)
    OP(99, 5, ABY_W WRITE(a, 5))
    OP(85, 3, ZP WRITE_ZP(a, 3))
    OP(c9, 2, IMM CMP)

    o_20:                                           // JSR
    {
        at = (HERE + 1) & 0xffff;
        m = pc[0] | pc[1] << 8;
        PUSH_PC(at)
        PLACE(m, 6)
        NEXT(6)
    }
    o_60:                                           // RTS
    {
        PULL_PC(m)
        m = (m + 1) & 0xffff;
        PLACE(m, 6)
        if (m == HOME) { c->idle = true; left -= 6; goto stop; }
        NEXT(6)
    }
    o_4c:                                           // JMP
        from = (uintptr_t)pc + 2;
        m = pc[0] | pc[1] << 8;
        PLACE(m, 3)
        if ((uintptr_t)pc >= from) NEXT(3)

    // A jump back from `from` to pc, 3 clocks. Loops that wait are left out in whole turns.
    back:
    {
        uint32_t regs = a | x << 8 | y << 16;
        if (c->loop_regs != regs)
        {
            c->loop_regs = regs;
            c->loop_pc = HOME;
            NEXT(3)
        }
        goto again;
    }

    OP(a8, 2, nz = y = a;)
    OP(18, 2, cy = 0;)
    OP(0a, 2, m = a; ASL a = m;)
    OP(ae, 4, ABS READ(4) LDX)
    BRANCH(30, nz & 0x180)
    OP(e9, 2, IMM SBC(2))
    BRANCH(10, !(nz & 0x180))
    OP(a2, 2, IMM LDX)
    OP(8e, 4, ABS WRITE(x, 4))
    OP(a6, 3, ZP READ_ZP LDX)
    OP(48, 3, PUSH(a))
    OP(68, 4, nz = a = PULL;)
    OP(4a, 2, m = a; LSR a = m;)
    OP(38, 2, cy = 1;)
    OP(6d, 4, ABS READ(4) ADC(4))
    BRANCH(90, !cy)
    OP(a0, 2, IMM LDY)
    OP(ac, 4, ABS READ(4) LDY)
    OP(bc, 4, ABX READ(4) LDY)
    OP(ca, 2, nz = x = (x - 1) & 255;)
    OP(c8, 2, nz = y = (y + 1) & 255;)
    OP(ce, 6, ABS CHANGE(6, DEC))
    OP(69, 2, IMM ADC(2))
    o_40:                                           // RTI
    {
        unsigned p = PULL;
        PULL_PC(m)
        SET_FLAGS(p)
        left -= 6;
        if (c->irq && !(p & I)) c->limit = AT(0), left = -1;
        PLACE(m, 0)
        if (m == HOME) { c->idle = true; goto stop; }
        NEXT(0)
    }
    OP(b1, 5, INY READ(5) LDA)
    OP(a4, 3, ZP READ_ZP LDY)
    OP(ea, 2, )
    BRANCH(b0, cy)
    OP(8c, 4, ABS WRITE(y, 4))
    OP(86, 3, ZP WRITE_ZP(x, 3))
    OP(de, 7, ABX_W CHANGE(7, DEC))
    OP(aa, 2, nz = x = a;)
    OP(98, 2, nz = a = y;)
    OP(84, 3, ZP WRITE_ZP(y, 3))
    OP(8a, 2, nz = a = x;)
    OP(2d, 4, ABS READ(4) AND)
    OP(88, 2, nz = y = (y - 1) & 255;)
    OP(dd, 4, ABX READ(4) CMP)
    OP(e0, 2, IMM CPX)
    OP(c6, 5, ZP CHANGE_ZP(5, DEC))
    OP(7d, 4, ABX READ(4) ADC(4))
    OP(78, 2, c->p |= I;)
    OP(fe, 7, ABX_W CHANGE(7, INC))
    OP(cd, 4, ABS READ(4) CMP)
    OP(e6, 5, ZP CHANGE_ZP(5, INC))
    OP(6e, 6, ABS CHANGE(6, ROR))
    OP(c5, 3, ZP READ_ZP CMP)
    OP(f9, 4, ABY READ(4) SBC(4))
    OP(e8, 2, nz = x = (x + 1) & 255;)
    OP(0e, 6, ABS CHANGE(6, ASL))
    OP(65, 3, ZP READ_ZP ADC(3))
    OP(91, 6, INY_W WRITE(a, 6))
    o_6c:                                           // JMP through a pointer. Its high byte comes from the same page.
    {
        ABS
        unsigned low = peek(c, at, AT(3)), high = peek(c, (at & 0xff00) | ((at + 1) & 255), AT(4));
        PLACE(low | high << 8, 5)
        NEXT(5)
    }

    // The rest by kind
    OP(a1, 6, INX READ(6) LDA)
    OP(b5, 4, ZPX READ_ZP LDA)
    OP(b6, 4, ZPY READ_ZP LDX)
    OP(be, 4, ABY READ(4) LDX)
    OP(b4, 4, ZPX READ_ZP LDY)
    OP(81, 6, INX WRITE(a, 6))
    OP(95, 4, ZPX WRITE_ZP(a, 4))
    OP(96, 4, ZPY WRITE_ZP(x, 4))
    OP(94, 4, ZPX WRITE_ZP(y, 4))

    OP(01, 6, INX READ(6) ORA)
    OP(05, 3, ZP READ_ZP ORA)
    OP(09, 2, IMM ORA)
    OP(0d, 4, ABS READ(4) ORA)
    OP(11, 5, INY READ(5) ORA)
    OP(15, 4, ZPX READ_ZP ORA)
    OP(19, 4, ABY READ(4) ORA)
    OP(1d, 4, ABX READ(4) ORA)
    OP(21, 6, INX READ(6) AND)
    OP(25, 3, ZP READ_ZP AND)
    OP(31, 5, INY READ(5) AND)
    OP(35, 4, ZPX READ_ZP AND)
    OP(39, 4, ABY READ(4) AND)
    OP(3d, 4, ABX READ(4) AND)
    OP(41, 6, INX READ(6) EOR)
    OP(45, 3, ZP READ_ZP EOR)
    OP(49, 2, IMM EOR)
    OP(4d, 4, ABS READ(4) EOR)
    OP(51, 5, INY READ(5) EOR)
    OP(55, 4, ZPX READ_ZP EOR)
    OP(59, 4, ABY READ(4) EOR)
    OP(5d, 4, ABX READ(4) EOR)
    OP(61, 6, INX READ(6) ADC(6))
    OP(71, 5, INY READ(5) ADC(5))
    OP(75, 4, ZPX READ_ZP ADC(4))
    OP(79, 4, ABY READ(4) ADC(4))
    OP(c1, 6, INX READ(6) CMP)
    OP(d1, 5, INY READ(5) CMP)
    OP(d5, 4, ZPX READ_ZP CMP)
    OP(d9, 4, ABY READ(4) CMP)
    OP(e1, 6, INX READ(6) SBC(6))
    OP(e5, 3, ZP READ_ZP SBC(3))
    OP(ed, 4, ABS READ(4) SBC(4))
    OP(f1, 5, INY READ(5) SBC(5))
    OP(f5, 4, ZPX READ_ZP SBC(4))
    OP(fd, 4, ABX READ(4) SBC(4))
    OP(e4, 3, ZP READ_ZP CPX)
    OP(ec, 4, ABS READ(4) CPX)
    OP(c0, 2, IMM CPY)
    OP(c4, 3, ZP READ_ZP CPY)
    OP(cc, 4, ABS READ(4) CPY)
    OP(24, 3, ZP READ_ZP BIT)
    OP(2c, 4, ABS READ(4) BIT)

    OP(06, 5, ZP CHANGE_ZP(5, ASL))
    OP(16, 6, ZPX CHANGE_ZP(6, ASL))
    OP(1e, 7, ABX_W CHANGE(7, ASL))
    OP(26, 5, ZP CHANGE_ZP(5, ROL))
    OP(2e, 6, ABS CHANGE(6, ROL))
    OP(36, 6, ZPX CHANGE_ZP(6, ROL))
    OP(3e, 7, ABX_W CHANGE(7, ROL))
    OP(46, 5, ZP CHANGE_ZP(5, LSR))
    OP(4e, 6, ABS CHANGE(6, LSR))
    OP(56, 6, ZPX CHANGE_ZP(6, LSR))
    OP(5e, 7, ABX_W CHANGE(7, LSR))
    OP(66, 5, ZP CHANGE_ZP(5, ROR))
    OP(76, 6, ZPX CHANGE_ZP(6, ROR))
    OP(7e, 7, ABX_W CHANGE(7, ROR))
    OP(d6, 6, ZPX CHANGE_ZP(6, DEC))
    OP(ee, 6, ABS CHANGE(6, INC))
    OP(f6, 6, ZPX CHANGE_ZP(6, INC))
    OP(2a, 2, m = a; ROL a = m;)
    OP(6a, 2, m = a; ROR a = m;)

    BRANCH(50, !(c->over & 128))
    BRANCH(70, c->over & 128)
    OP(b8, 2, c->over = 0;)
    OP(d8, 2, c->p &= ~D;)
    OP(f8, 2, c->p |= D;)
    OP(ba, 2, nz = x = c->s;)
    OP(9a, 2, c->s = x;)
    OP(08, 3, m = FLAGS; PUSH(m | B | 32))
    o_28:
        m = PULL;
        SET_FLAGS(m)
        left -= 4;
        goto allow;
    o_58:
        c->p &= ~I;
        left -= 2;
    allow:
        // One more instruction runs before an interrupt that waits.
        if (c->irq && !(c->p & I) && left > 0) c->limit = AT(1), left = 0;
        NEXT(0)
    o_00:                                           // BRK
    {
        unsigned f = FLAGS;
        at = (HERE + 1) & 0xffff;
        PUSH_PC(at)
        PUSH(f | B | 32)
        c->p |= I;
        PLACE(fetch(c, 0xfffe) | fetch(c, 0xffff) << 8, 7)
        NEXT(7)
    }

    // These stop the CPU for good.
    o_02: o_12: o_22: o_32: o_42: o_52: o_62: o_72: o_92: o_b2: o_d2: o_f2:
        c->jam = c->idle = true;
        left = -1;
        goto stop;

    // The rest goes to a function.
    o_03: o_04: o_07: o_0b: o_0c: o_0f: o_13: o_14: o_17: o_1a: o_1b: o_1c: o_1f:
    o_23: o_27: o_2b: o_2f: o_33: o_34: o_37: o_3a: o_3b: o_3c: o_3f:
    o_43: o_44: o_47: o_4b: o_4f: o_53: o_54: o_57: o_5a: o_5b: o_5c: o_5f:
    o_63: o_64: o_67: o_6b: o_6f: o_73: o_74: o_77: o_7a: o_7b: o_7c: o_7f:
    o_80: o_82: o_83: o_87: o_89: o_8b: o_8f: o_93: o_97: o_9b: o_9c: o_9e: o_9f:
    o_a3: o_a7: o_ab: o_af: o_b3: o_b7: o_bb: o_bf:
    o_c2: o_c3: o_c7: o_cb: o_cf: o_d3: o_d4: o_d7: o_da: o_db: o_dc: o_df:
    o_e2: o_e3: o_e7: o_eb: o_ef: o_f3: o_f4: o_f7: o_fa: o_fb: o_fc: o_ff:
    {
        uint32_t t = AT(0);
        m = pc[-1];
        SAVE
        m = odd(c, m, t);
        left = CLOCK(t) - m;
        LOAD
        NEXT(0)
    }

    decimal_add:
        c->a = a;
        c->p = FLAGS;
        add(c, m);
        a = c->a;
        SET_FLAGS(c->p)
        NEXT(0)
    decimal_subtract:
        c->a = a;
        c->p = FLAGS;
        subtract(c, m);
        a = c->a;
        SET_FLAGS(c->p)
        NEXT(0)

    // A new value of the port at 0 or 1 in m
    port:
        port_write(c, at, m);
        m = HERE;
        PLACE(m, 0)
        NEXT(0)

    // The value is the low byte of m, the clocks are above it.
    output:
        c->left = left;
        put(c, at, m & 255, m >> 8);
        left = c->left - (m >> 8);
        NEXT(0)

    // An instruction of m clocks reads a register. Those of 4 clocks have an address of two bytes.
    input:
    {
        unsigned op = pc[m == 4 ? -3 : -2], clocks = m;
        c->left = left;
        m = get(c, at, clocks);
        left = c->left - clocks;
        if ((op & 0xe3) == 0xa1) { LDA NEXT(0) }
        switch (op)
        {
        case 0xae: case 0xbe: LDX break;
        case 0xac: case 0xbc: LDY break;
        case 0x2c: BIT break;
        case 0xec: CPX break;
        case 0xcc: CPY break;
        default:
            switch (op >> 5)
            {
            case 0: ORA break;
            case 1: AND break;
            case 2: EOR break;
            case 3: ADC(0) break;
            case 6: CMP break;
            case 7: SBC(0) break;
            }
        }
        NEXT(0)
    }

    // A register changes. The clocks are counted, the program is behind the address.
    change:
    {
        uint32_t t = AT(0);
        m = pc[-3];
        SAVE
        change(c, m, at, t);
        left = CLOCK(t);
        LOAD
        NEXT(0)
    }

    // The program goes on in the I/O area, at at in m clocks.
    enter:
    {
        uint32_t t = AT(m);
        uintptr_t base_ = window(c, at, t);
        left = CLOCK(t);
        c->base = base_;
        pc = (const uint8_t *)(base_ + at);
        NEXT(0)
    }

    // A branch to another page, 4 clocks
    far:
        left--;
        m = HERE;
        PLACE(m, 3)
        if ((uintptr_t)pc < from) goto back;
        NEXT(3)

    // The second turn of a loop with the same registers
    again:
    {
        unsigned to = HERE;
        uint32_t now = AT(3);
        uintptr_t end = from - c->base;
        if (end > 0xffff) NEXT(3)                   // From elsewhere
        if (c->loop_pc != to)
        {
            c->loop_pc = to;
            c->loop_at = now;
            c->loop_none = false;
        }
        else if (!c->loop_none)
        {
            uint32_t turn = now - c->loop_at, until = waits(c, to, end, now), n = until - now;
            if (until == now) c->loop_none = true;
            else if (since(until, now) > 0 && turn && n >= turn) left -= n / turn * turn;
            c->loop_at = AT(3);
        }
        NEXT(3)
    }

    out:
    __asm__("" : "+r"(ram), "+r"(pc));      // Else every part keeps copies for here
    pc--;
    stop:
    __asm__("" : "+r"(ram));
    c->now = AT(0);
    SAVE
}
#undef c

// --- Around the CPU ---------------------------------------------------------------------------------

static void interrupt(c64_t *c, unsigned vector)
{
    const uint8_t frame[3] = {c->pc >> 8, c->pc, (c->p & ~B) | 32};
    for (int i = 0; i < 3; i++) c->ram[0x100 + c->s--] = frame[i];
    c->p |= I;
    c->pc = fetch(c, vector) | fetch(c, vector + 1) << 8;
    c->idle = false;
    c->loop_pc = HOME;
    c->now += 7;
}

void c64_call(c64_t *c, unsigned address, unsigned a, unsigned bank)
{
    c->port_dir = 0x2f;
    c->port_out = bank;
    banks(c, c->rom);
    c->ram[0x100 + c->s--] = (HOME - 1) >> 8 & 255;
    c->ram[0x100 + c->s--] = (HOME - 1) & 255;
    c->a = a;
    c->pc = address;
    c->idle = false;
    c->loop_pc = HOME;
}

void c64_run(c64_t *c, uint32_t end)
{
    c->end = end;
    while (since(end, c->now) > 0)
    {
        if (c->call && since(c->now, c->play_at) >= 0)
        {
            uint32_t period = c->timer ? c->cia[0].latch[0] + 1u : frame_clocks(c);
            c->play_at += period < FASTEST ? FASTEST : period;
            if (since(c->now, c->play_at) >= 0) c->play_at = c->now + FASTEST;
            c->due = true;
        }
        if (c->due && c->idle && !c->jam)
        {
            c->due = false;
            c->p |= I;
            c64_call(c, c->play, 0, c->bank_play);
        }
        if (c->jam) break;
        events(c);
        if (c->nmi & 2 && since(c->now, c->nmi_at) >= 0) c->nmi &= ~2, interrupt(c, 0xfffa);
        else if (c->irq && !(c->p & I) && since(c->now, c->irq_at) >= 0) interrupt(c, 0xfffe);
        else if (c->idle && c->p & I && !c->call) c->p &= ~I;       // A call has returned
        set_limit(c);
        if (c->idle) c->now = c->limit;
        else cpu(c);
    }
    if (c->jam && since(end, c->now) > 0) c->now = end;
}

void sid_flush(desk_t *d)
{
    for (int i = 0; i < d->queued; i++)
    {
        const order_t *o = d->queue + i;
        sid_write(d->sid + (o->what >> 16), o->clock, o->what >> 8 & 255, o->what & 255);
    }
    d->queued = 0;
}

unsigned c64_bank(unsigned address)
{
    return address < 0xa000 ? 0x37 : address < 0xd000 ? 0x36 : address >= 0xe000 ? 0x35 : 0x34;
}

// --- Memory at the start --------------------------------------------------------------------------

// What programs expect behind the addresses of the KERNAL. Everything else returns at once.
static const struct { uint16_t at; uint8_t size, code[21]; } stubs[] = {
    {0xff48, 19, {0x48, 0x8a, 0x48, 0x98, 0x48, 0xba, 0xbd, 0x04, 0x01, 0x29, 0x10, 0xf0, 0x03, 0x6c, 0x16, 0x03, 0x6c, 0x14, 0x03}},
    {0xfffa, 6, {0x43, 0xfe, 0xe2, 0xfc, 0x48, 0xff}},          // Vectors
    {0xea31, 6, {0x20, 0xea, 0xff, 0xea, 0xea, 0xea}},          // The interrupt: JSR $FFEA, then nothing up to
    {0xea7e, 9, {0xad, 0x0d, 0xdc, 0x68, 0xa8, 0x68, 0xaa, 0x68, 0x40}},
    {0xfe43, 4, {0x78, 0x6c, 0x18, 0x03}},                      // NMI
    {0xfe47, 11, {0x48, 0x8a, 0x48, 0x98, 0x48, 0xad, 0x0d, 0xdd, 0x4c, 0xbc, 0xfe}},
    {0xfebc, 6, {0x68, 0xa8, 0x68, 0xaa, 0x68, 0x40}},
    {0xfe66, 3, {0x4c, 0x81, 0xea}},                            // BRK
    {0xffea, 3, {0x4c, 0x9b, 0xf6}},                            // The clock in $A0 to $A2
    {0xf69b, 11, {0xe6, 0xa2, 0xd0, 0x06, 0xe6, 0xa1, 0xd0, 0x02, 0xe6, 0xa0, 0x60}},
    {0xffe1, 3, {0xa9, 0x01, 0x60}},                            // STOP: not pressed
    {0xffe4, 3, {0xa9, 0x00, 0x60}},                            // GETIN: no key
    {0xff84, 3, {0x4c, 0xa3, 0xfd}},                            // IOINIT
    {0xfda3, 14, {0xa9, 0x7f, 0x8d, 0x0d, 0xdc, 0x8d, 0x0d, 0xdd, 0xad, 0x0d, 0xdc, 0x4c, 0xdd, 0xfd}},
    {0xfddd, 21, {0xa9, 0x25, 0x8d, 0x04, 0xdc, 0xa9, 0x40, 0x8d, 0x05, 0xdc, 0xa9, 0x81, 0x8d, 0x0d, 0xdc, 0xa9, 0x11, 0x8d, 0x0e, 0xdc, 0x60}},
};

void c64_rom(uint8_t *rom)
{
    memset(rom, 0x60, ROM_SIZE);
    memset(rom + 0xea34 - 0xd000, 0xea, 0xea7e - 0xea34);
    for (unsigned i = 0; i < sizeof(stubs) / sizeof(*stubs); i++) memcpy(rom + stubs[i].at - 0xd000, stubs[i].code, stubs[i].size);
}

void c64_reset(c64_t *c, const uint8_t *rom, desk_t *sid, bool ntsc)
{
    memset(c, 0, sizeof(*c));
    c->rom = rom;
    c->sid = sid;
    c->ntsc = ntsc;
    // With the KERNAL switched off the interrupt still finds its way.
    for (int i = 0; i < 2; i++) memcpy(c->ram + stubs[i].at, stubs[i].code, stubs[i].size);
    static const uint8_t vectors[6] = {0x31, 0xea, 0x66, 0xfe, 0x47, 0xfe};
    memcpy(c->ram + 0x314, vectors, sizeof(vectors));
    memset(c->ram + 0x10000, 0, 8);
    c->ram[0x10000] = c->ram[0x10003] = 0x4c;
    c->ram[0x2a6] = !ntsc;
    c->port_dir = 0x2f;
    c->port_out = 0x37;
    banks(c, rom);
    c->s = 0xff;
    c->idle = true;
    memset(c->slot, 255, sizeof(c->slot));
    memset(c->slot, 0, 32);
    c->vic[0x11] = 0x1b;
    c->vic[0x12] = 0x37;
    c->vic[0x11] |= 128;
    c->vic[0x16] = 8;
    c->vic[0x18] = 0x15;
    c->vic[0x20] = 14;
    c->vic[0x21] = 6;
    raster_plan(c, 0);
    for (int i = 0; i < 2; i++)
    {
        cia_t *cia = &c->cia[i];
        cia->latch[0] = cia->latch[1] = cia->count[0] = cia->count[1] = 0xffff;
    }
    c->cia[1].port[0] = 3;
    c->cia[1].port[2] = 0x3f;
    unsigned tick = ntsc ? 0x4295 : 0x4025;
    c->cia[0].latch[0] = c->cia[0].count[0] = tick;
    c->cia[0].control[0] = 1;
    c->cia[0].next[0] = tick;
    c->end = c->now;
}
