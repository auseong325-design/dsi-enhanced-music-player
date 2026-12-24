// Memory map, interrupts, timers, DMA and the event loop.
#include <stdlib.h>
#include <string.h>
#include "gba.h"

enum { IF_VBLANK = 1, IF_HBLANK = 2, IF_MATCH = 4, IF_TIMER = 8, IF_DMA = 256 };
enum { DISPSTAT = 0x004, SOUNDCNT_H = 0x082, SOUNDCNT_X = 0x084, DMA0 = 0x0b0, TIMER0 = 0x100, KEYINPUT = 0x130,
       IE = 0x200, IF = 0x202, WAITCNT = 0x204, IME = 0x208, POSTFLG = 0x300 };
enum { IRQ_RETURN = 0x138, HANDLER = 0x03007ffc, IRQ_FLAGS = 0x03007ff8 };
#define IO(reg) g->io[(reg) >> 1]
#define NEVER INT64_MAX

static const uint8_t prescale[4] = {0, 6, 8, 10};

// --- Processor state --------------------------------------------------------

static unsigned bank_of(uint32_t cpsr)
{
    switch (cpsr & 31)
    {
    case 17: return 1;
    case 18: return 2;
    case 19: return 3;
    case 23: return 4;
    case 27: return 5;
    default: return 0;
    }
}

void gba_set_cpsr(gba_t *g, uint32_t v)
{
    unsigned a = bank_of(g->cpsr), b = bank_of(v);
    if (a != b)
    {
        g->bank[a][0] = g->r[13];
        g->bank[a][1] = g->r[14];
        g->r[13] = g->bank[b][0];
        g->r[14] = g->bank[b][1];
    }
    if (g->cpsr & ~v & FLAG_I) gba_break(g);
    g->cpsr = v;
}

uint32_t gba_spsr(gba_t *g) { return g->bank[bank_of(g->cpsr)][2]; }
void gba_set_spsr(gba_t *g, uint32_t v) { g->bank[bank_of(g->cpsr)][2] = v; }

static void raise(gba_t *g, unsigned bits)
{
    if (~IO(IF) & bits) g->dirty++;
    IO(IF) |= bits;
}

static bool pending(const gba_t *g)
{
    return IO(IE) & IO(IF);
}

// What the BIOS does before and after the program's handler.
static void interrupt(gba_t *g)
{
    uint32_t handler = gba_r32(g, HANDLER) & ~3u, old = g->cpsr;
    g->halted = false;
    if (!handler)
    {
        IO(IF) = 0;
        return;
    }
    gba_set_cpsr(g, (old & ~(uint32_t)(31 | FLAG_T)) | 18 | FLAG_I);
    gba_set_spsr(g, old);
    static const uint8_t saved[5] = {0, 1, 2, 3, 12};
    uint32_t sp = g->r[13] - 24;
    for (unsigned i = 0; i < 5; i++) gba_w32(g, sp + 4 * i, g->r[saved[i]]);
    gba_w32(g, sp + 20, g->r[15] + 4);
    g->r[13] = sp;
    g->r[0] = 0x04000000;
    g->r[14] = IRQ_RETURN;
    g->r[15] = handler;
    g->idle = false;
    g->slice = 0;
}

static void check_wait(gba_t *g)
{
    uint32_t flags = gba_r16(g, IRQ_FLAGS);
    if (flags & g->wait)
    {
        gba_w16(g, IRQ_FLAGS, flags & ~g->wait);
        g->wait = 0;
    }
    else
    {
        g->halted = true;
        gba_break(g);
    }
}

void gba_special(gba_t *g)
{
    uint32_t pc = g->r[15];
    if (pc == IRQ_RETURN && !(g->cpsr & FLAG_T))
    {
        static const uint8_t saved[5] = {0, 1, 2, 3, 12};
        uint32_t sp = g->r[13];
        for (unsigned i = 0; i < 5; i++) g->r[saved[i]] = gba_r32(g, sp + 4 * i);
        uint32_t back = gba_r32(g, sp + 20) - 4, old = gba_spsr(g);
        g->r[13] = sp + 24;
        gba_set_cpsr(g, old);
        g->r[15] = back & (old & FLAG_T ? ~1u : ~3u);
        g->cycles -= 20;
        if (g->wait && (old & 31) != 18) check_wait(g);
        return;
    }
    if (pc == g->hook && g->hook)
    {
        g->pass = !mp2k_hook(g->mp2k, g);
        return;
    }
    // Nothing to run there. The music stops, the player goes on.
    g->dead = true;
    gba_break(g);
}

// --- Timers -----------------------------------------------------------------

static bool cascade(const gba_timer_t *t, unsigned i) { return i && t->control & 4; }

uint32_t gba_timer_period(const gba_t *g, unsigned i)
{
    const gba_timer_t *t = g->timer + i;
    return (0x10000u - t->reload) << prescale[t->control & 3];
}

// Time of the k-th overflow from now on.
static int64_t overflow_time(const gba_t *g, unsigned i, uint32_t k)
{
    const gba_timer_t *t = g->timer + i;
    if (!(t->control & 0x80)) return NEVER;
    if (cascade(t, i))
    {
        uint64_t ticks = 0x10000u - t->from + (uint64_t)(k - 1) * (0x10000u - t->reload);
        return ticks > 0xffffffff ? NEVER : overflow_time(g, i - 1, (uint32_t)ticks);
    }
    int64_t first = t->base + ((int64_t)(0x10000u - t->from) << prescale[t->control & 3]);
    return first + (int64_t)(k - 1) * gba_timer_period(g, i);
}

static bool fifo_dma(const gba_t *g, unsigned side, unsigned *channel)
{
    for (unsigned c = 1; c < 3; c++)
        if ((g->io[(DMA0 + 12 * c + 10) >> 1] & 0xb000) == 0xb000 && g->dma[c].to == 0x040000a0 + 4 * side)
        {
            *channel = c;
            return true;
        }
    return false;
}

static unsigned fifo_timer(const gba_t *g, unsigned side) { return IO(SOUNDCNT_H) >> (side ? 14 : 10) & 1; }

static void fifo_push(gba_t *g, unsigned side, uint32_t v, unsigned bytes)
{
    fifo_t *f = g->fifo + side;
    // Writing to a full one empties it. Drivers use that to start afresh.
    const unsigned at = (f->head + f->count) & 31;
    if (f->count + bytes > sizeof(f->data)) f->count = 0;
    else if (bytes == 4 && !(at & 3))
    {
        *(uint32_t *)(f->data + at) = v;
        f->count += 4;
    }
    else
        for (; bytes; bytes--, v >>= 8) f->data[(f->head + f->count++) & 31] = (int8_t)v;
}

static void fifo_pop(gba_t *g, unsigned side, uint32_t n, int64_t time)
{
    fifo_t *f = g->fifo + side;
    int8_t out[32] __attribute__((aligned(4)));
    const uint32_t have = n < f->count ? n : f->count, head = f->head;
    if (!have) return;
    f->head = (head + have) & 31;
    f->count -= have;
    if (g->mute) return;
    // An empty FIFO repeats its last value, which the sound side does by itself.
    if (head & 3) for (uint32_t i = 0; i < have; i++) out[i] = f->data[(head + i) & 31];
    else for (uint32_t i = 0; i < have; i += 4) *(uint32_t *)(out + i) = *(const uint32_t *)(f->data + ((head + i) & 31));
    if (n > have) time -= (int64_t)(n - have) * gba_timer_period(g, fifo_timer(g, side));
    sound_fifo(g->sound, side, out, have, time);
}

static void timers_sync(gba_t *g, int64_t now)
{
    uint32_t carry = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        gba_timer_t *t = g->timer + i;
        uint32_t n = 0;
        if (!(t->control & 0x80)) { carry = 0; continue; }
        if (cascade(t, i))
        {
            t->from += carry;
            if (t->from >= 0x10000)
            {
                uint32_t span = 0x10000 - t->reload, late = t->from - 0x10000;
                n = 1 + late / span;
                t->from = t->reload + late % span;
            }
        }
        else
        {
            int64_t first = t->base + ((int64_t)(0x10000u - t->from) << prescale[t->control & 3]);
            if (now >= first)
            {
                uint32_t period = gba_timer_period(g, i);
                int64_t late = now - first;
                n = late < period ? 1 : 1 + (late >> 32 ? (uint32_t)(late / period) : (uint32_t)late / period);
                t->base = first + (int64_t)(n - 1) * period;
                t->from = t->reload;
            }
        }
        if (n)
        {
            if (t->control & 0x40) raise(g, IF_TIMER << i);
            if (i < 2 && !g->native)
                for (unsigned side = 0; side < 2; side++)
                    if (fifo_timer(g, side) == i)
                    {
                        unsigned c;
                        fifo_pop(g, side, n, t->base);
                        if (g->fifo[side].count <= 16 && fifo_dma(g, side, &c))
                        {
                            gba_dma_t *d = g->dma + c;
                            unsigned how = g->io[(DMA0 + 12 * c + 10) >> 1] >> 7 & 3;
                            for (unsigned k = 0; k < 4; k++)
                            {
                                fifo_push(g, side, gba_r32(g, d->from), 4);
                                d->from += how == 0 ? 4 : how == 1 ? -4 : 0;
                            }
                            if (g->io[(DMA0 + 12 * c + 10) >> 1] & 0x4000) raise(g, IF_DMA << c);
                        }
                    }
        }
        carry = n;
    }
}

static uint32_t timer_value(gba_t *g, unsigned i)
{
    const gba_timer_t *t = g->timer + i;
    timers_sync(g, gba_now(g));
    g->dirty++;     // A loop that watches the clock is not idle
    if (!(t->control & 0x80) || cascade(t, i)) return t->from & 0xffff;
    return (t->from + (uint32_t)((gba_now(g) - t->base) >> prescale[t->control & 3])) & 0xffff;
}

static void timer_control(gba_t *g, unsigned i, uint32_t v)
{
    gba_timer_t *t = g->timer + i;
    timers_sync(g, gba_now(g));
    bool was = t->control & 0x80;
    if (was && !cascade(t, i))
    {
        t->from += (uint32_t)((gba_now(g) - t->base) >> prescale[t->control & 3]);
        t->from &= 0xffff;
    }
    t->base = gba_now(g);
    t->control = v & 0xc7;
    if (!was && v & 0x80) t->from = t->reload;
}

// --- DMA --------------------------------------------------------------------

static void dma_run(gba_t *g, unsigned c)
{
    gba_dma_t *d = g->dma + c;
    uint16_t *control = g->io + ((DMA0 + 12 * c + 10) >> 1);
    unsigned v = *control, size = v & 0x400 ? 4 : 2;
    static const int8_t step[4] = {1, -1, 0, 1};
    int from = step[v >> 7 & 3] * (int)size, to = step[v >> 5 & 3] * (int)size;
    uint32_t n = d->count, a = d->from, b = d->to;
    // The processor waits meanwhile. Between two slices the clock itself moves.
    uint32_t cost = n * (size == 4 ? 4 : 2);
    if (g->cycles > 0) g->cycles -= cost;
    else g->time += cost;
    if (size == 4) for (; n; n--, a += from, b += to) gba_w32(g, b, gba_r32(g, a));
    else for (; n; n--, a += from, b += to) gba_w16(g, b, gba_r16(g, a));
    d->from = a;
    if ((v >> 5 & 3) != 3) d->to = b;
    if (v & 0x4000) raise(g, IF_DMA << c);
    if (!(v & 0x200) || !(v >> 12 & 3)) *control &= 0x7fff;
}

static uint32_t dma_count(const gba_t *g, unsigned c)
{
    uint32_t n = g->io[(DMA0 + 12 * c + 8) >> 1] & (c == 3 ? 0xffff : 0x3fff);
    return n ? n : c == 3 ? 0x10000 : 0x4000;
}

static void dma_event(gba_t *g, unsigned timing)
{
    for (unsigned c = 0; c < 4; c++)
        if ((g->io[(DMA0 + 12 * c + 10) >> 1] & 0xb000) == (0x8000 | timing << 12))
        {
            g->dma[c].count = dma_count(g, c);
            dma_run(g, c);
        }
}

static void dma_control(gba_t *g, unsigned c, uint32_t v)
{
    uint16_t *io = g->io + ((DMA0 + 12 * c) >> 1);
    bool was = io[5] & 0x8000;
    io[5] = v;
    if (was || !(v & 0x8000)) return;
    gba_dma_t *d = g->dma + c;
    unsigned align = v & 0x400 ? 3 : 1;
    d->from = (io[0] | (uint32_t)io[1] << 16) & 0x0fffffff & ~align;
    d->to = (io[2] | (uint32_t)io[3] << 16) & 0x0fffffff & ~align;
    d->count = dma_count(g, c);
    if (!(v >> 12 & 3)) dma_run(g, c);
}

// --- Registers --------------------------------------------------------------

static void set_costs(gba_t *g)
{
    unsigned v = IO(WAITCNT);
    static const uint8_t slow[3] = {2, 4, 8};
    for (unsigned i = 0; i < 16; i++) g->cost[i][0] = g->cost[i][1] = 1;
    g->cost[2][0] = 6;
    g->cost[2][1] = 3;
    g->cost[5][0] = g->cost[6][0] = 2;
    for (unsigned i = 0; i < 3; i++)
    {
        unsigned s = 1 + (v & (0x10 << 3 * i) ? 1 : slow[i]);
        g->cost[8 + 2*i][1] = g->cost[9 + 2*i][1] = s;
        g->cost[8 + 2*i][0] = g->cost[9 + 2*i][0] = 2 * s;
    }
}

static int64_t line_time(const gba_t *g, unsigned line)
{
    return g->vblank - (VBLANK_LINE + 228) * LINE_CYCLES + line * LINE_CYCLES;
}

static uint32_t beam(const gba_t *g, uint32_t *dot)
{
    // Cycles since line 160 of the running or last frame.
    uint32_t at = (uint32_t)(gba_now(g) - (g->vblank - FRAME_CYCLES)) % FRAME_CYCLES;
    uint32_t line = at / LINE_CYCLES;
    *dot = at - line * LINE_CYCLES;
    line += VBLANK_LINE;
    return line >= 228 ? line - 228 : line;
}

static void video_events(gba_t *g)
{
    int64_t now = gba_now(g);
    unsigned v = IO(DISPSTAT), line = v >> 8;
    bool used = v & 16;
    for (unsigned c = 0; c < 4; c++) used |= (g->io[(DMA0 + 12 * c + 10) >> 1] & 0xb000) == 0xa000;
    if (!used) g->hblank = NEVER;
    else if (g->hblank == NEVER)
    {
        int64_t t = g->vblank - FRAME_CYCLES + 1006;
        g->hblank = t + ((now - t) / LINE_CYCLES + 1) * LINE_CYCLES;
    }
    if (!(v & 32) || line >= 228) g->match = NEVER;
    else
        for (g->match = line_time(g, line); g->match <= now;) g->match += FRAME_CYCLES;
}

static uint32_t io_read(gba_t *g, uint32_t reg)
{
    uint32_t dot, line;
    switch (reg)
    {
    case DISPSTAT:
        line = beam(g, &dot);
        g->video = true;
        return (IO(DISPSTAT) & 0xff38) | (line >= VBLANK_LINE && line < 227) | (dot >= 1006) << 1 |
               (line == IO(DISPSTAT) >> 8) << 2;
    case DISPSTAT + 2:
        g->video = true;
        return beam(g, &dot);
    case KEYINPUT: return 0x3ff;
    case TIMER0: case TIMER0 + 4: case TIMER0 + 8: case TIMER0 + 12: return timer_value(g, (reg - TIMER0) >> 2);
    }
    if (reg >= 0x60 && reg < 0xa0)
        return sound_read(g->sound, reg) | sound_read(g->sound, reg + 1) << 8;
    if (reg >= DMA0 && reg < DMA0 + 48 && (reg - DMA0) % 12 != 10) return 0;
    return IO(reg);
}

static void io_write(gba_t *g, uint32_t reg, uint32_t v)
{
    v &= 0xffff;
    g->dirty++;
    if (reg >= 0x60 && reg < 0xa0)
    {
        sound_write(g->sound, reg, v & 255);
        sound_write(g->sound, reg + 1, v >> 8);
        if (reg == SOUNDCNT_H)
        {
            timers_sync(g, gba_now(g));
            if (v & 0x800) g->fifo[0].count = 0;
            if (v & 0x8000) g->fifo[1].count = 0;
            IO(reg) = v & 0x770f;
            gba_break(g);
        }
        if (reg == SOUNDCNT_X)
        {
            IO(reg) = v & 0x80;
            gba_break(g);
        }
        return;
    }
    if (reg >= 0xa0 && reg < 0xa8)
    {
        fifo_push(g, reg >> 2 & 1, v, 2);
        return;
    }
    if (reg >= TIMER0 && reg < TIMER0 + 16)
    {
        unsigned i = (reg - TIMER0) >> 2;
        if (reg & 2) timer_control(g, i, v);
        else
        {
            timers_sync(g, gba_now(g));
            g->timer[i].reload = v;
        }
        if (reg & 2) IO(reg) = v & 0xc7;
        gba_break(g);
        return;
    }
    if (reg >= DMA0 && reg < DMA0 + 48 && (reg - DMA0) % 12 == 10)
    {
        timers_sync(g, gba_now(g));
        dma_control(g, (reg - DMA0) / 12, v);
        video_events(g);
        gba_break(g);
        return;
    }
    switch (reg)
    {
    case DISPSTAT:
        IO(reg) = v & 0xff38;
        video_events(g);
        gba_break(g);
        return;
    case DISPSTAT + 2: case KEYINPUT: return;
    case IF:
        IO(IF) &= ~v;
        return;
    case WAITCNT:
        if (IO(WAITCNT) == v) return;
        IO(WAITCNT) = v;
        set_costs(g);
        trans_flush(g->trans);
        return;
    case IE: case IME:
        IO(reg) = v;
        gba_break(g);
        return;
    }
    IO(reg) = v;
}

uint32_t gba_read_slow(gba_t *g, uint32_t a, unsigned size)
{
    if (a >> 24 == 4 && (a & 0xffffff) < 0x400)
    {
        a &= 0x3ff;
        if (size == 4) return io_read(g, a) | io_read(g, a + 2) << 16;
        uint32_t v = io_read(g, a & ~1u);
        return size == 2 ? v : v >> (a & 1 ? 8 : 0) & 255;
    }
    // Cartridge RAM without a save, and nothing at all elsewhere.
    return a >> 24 >= 14 ? size == 4 ? 0xffffffff : (1u << 8 * size) - 1 : 0;
}

void gba_write_slow(gba_t *g, uint32_t a, uint32_t v, unsigned size)
{
    unsigned region = a >> 24;
    if (region == 2 || region == 3 || region == 6)
    {
        uintptr_t p = g->page[a >> PAGE_BITS].write + a;
        trans_dirty(g->trans, (uint32_t)((p >> MAP_SHIFT) - ((uintptr_t)g->ram >> MAP_SHIFT)));
        return;
    }
    if (region != 4 || (a & 0xffffff) >= 0x400) return;
    a &= 0x3ff;
    if (a >= 0xa0 && a < 0xa8)
    {
        g->dirty++;
        fifo_push(g, a >> 2 & 1, v, size);
    }
    else if (size == 4)
    {
        io_write(g, a, v);
        io_write(g, a + 2, v >> 16);
    }
    else if (size == 2) io_write(g, a, v);
    else if (a >= 0x60 && a < 0xa0 && (a & ~1u) != SOUNDCNT_H && (a & ~1u) != SOUNDCNT_X)
    {
        g->dirty++;
        sound_write(g->sound, a, v & 255);
    }
    else if (a == 0x301)
    {
        g->dirty++;
        g->halted = !(v & 0x80);
        if (v & 0x80) g->dead = true;   // Stop mode
        gba_break(g);
    }
    else if ((a & ~1u) == IF) io_write(g, IF, a & 1 ? (v & 255) << 8 : v & 255);
    else
    {
        uint32_t old = IO(a & ~1u);
        io_write(g, a & ~1u, a & 1 ? (old & 0xff) | (v & 255) << 8 : (old & 0xff00) | (v & 255));
    }
}

// --- Events -----------------------------------------------------------------

static void events(gba_t *g)
{
    int64_t now = g->time;
    timers_sync(g, now);
    if (now >= g->hblank)
    {
        if (IO(DISPSTAT) & 16) raise(g, IF_HBLANK);
        uint32_t dot;
        if (beam(g, &dot) < VBLANK_LINE) dma_event(g, 2);
        g->hblank = NEVER;
        video_events(g);
    }
    if (now >= g->match)
    {
        raise(g, IF_MATCH);
        g->match += FRAME_CYCLES;
    }
    while (now >= g->vblank)
    {
        g->vblank += FRAME_CYCLES;
        if (IO(DISPSTAT) & 8) raise(g, IF_VBLANK);
        dma_event(g, 1);
    }
}

static int64_t next_event(const gba_t *g)
{
    int64_t next = g->vblank;
    if (g->hblank < next) next = g->hblank;
    if (g->match < next) next = g->match;
    for (unsigned i = 0; i < 4; i++)
        if ((g->timer[i].control & 0xc0) == 0xc0)
        {
            int64_t t = overflow_time(g, i, 1);
            if (t < next) next = t;
        }
    unsigned c;
    if (!g->native && IO(SOUNDCNT_X) & 0x80)
        for (unsigned side = 0; side < 2; side++)
            if (fifo_dma(g, side, &c))
            {
                unsigned have = g->fifo[side].count;
                int64_t t = overflow_time(g, fifo_timer(g, side), have > 16 ? have - 16 : 1);
                if (t < next) next = t;
            }
    return next;
}

// Runs the interpreter from here until it comes back to the same place, twice:
// translated code leaves flags behind that nobody needs, and the first round may
// still settle memory. If nothing changed in the second, nothing will until the
// next event.
static bool idle_loop(gba_t *g)
{
    enum { REACH = 96 };
    uint32_t r[17], start = g->r[15], from = g->last_pc;
    g->last_pc = start;
    if (start - from + 256 > 512) return false;
    arm7_run(g, start, REACH);
    if (g->r[15] != start) return false;
    uint32_t dirty = g->dirty;
    memcpy(r, g->r, sizeof(r));
    g->video = false;
    arm7_run(g, start, REACH);
    return dirty == g->dirty && !memcmp(r, g->r, sizeof(r)) && !g->halted && !g->dead;
}

void gba_run(gba_t *g, int64_t until)
{
    enum { SHORT = 1024, LONG = 16384, LEAST = 32 };    // LEAST: a storm of interrupts still ends
    while (g->time < until)
    {
        events(g);
        if (pending(g))
        {
            if (g->halted) g->halted = false;
            if (IO(IME) & 1 && !(g->cpsr & FLAG_I)) interrupt(g);
        }
        int64_t next = next_event(g);
        if (next > until) next = until;
        if (next < g->time + LEAST) next = g->time + LEAST;
        int64_t left = next - g->time;
        if (g->idle && g->idle_dirty != g->dirty) g->idle = false;
        if (g->idle && g->video)
        {
            // A new line begins, or the horizontal blank.
            uint32_t dot;
            beam(g, &dot);
            int64_t t = g->time + (dot < 1006 ? 1006 : LINE_CYCLES) - dot;
            g->idle = false;
            g->slice = SHORT;
            if (t < next) left = t - g->time;
            g->time += left;
            g->stat_idle += (uint32_t)left;
            continue;
        }
        if (g->halted || g->dead || g->idle)
        {
            g->time = next;
            g->stat_idle += (uint32_t)left;
            continue;
        }
        uint32_t limit = g->slice ? g->slice : SHORT;
        int32_t cycles = left < limit ? (int32_t)left : (int32_t)limit;
        g->time += cycles;
        g->cycles = cycles;
        int64_t began = g->time - cycles;
        if (g->slice && cycles >= 256 && idle_loop(g))
        {
            g->idle = true;
            g->idle_dirty = g->dirty;
        }
        else if (g->cycles > 0)
        {
            if (g->trans) trans_run(g->trans, g);
            else arm7_run(g, ~0u, INT32_MAX);
        }
        g->slice = limit < LONG ? limit * 2 : LONG;
        g->time -= g->cycles;
        g->cycles = 0;
        g->stat_ran += (uint32_t)(g->time - began);
    }
    timers_sync(g, g->time);    // The sound wants every sample up to now
}

// --- Set-up -----------------------------------------------------------------

void gba_map(gba_t *g)
{
    uint8_t *trap = g->ram + EWRAM + IWRAM + VRAM;
    for (uint32_t i = 0; i < PAGES; i++)
    {
        uintptr_t at = (uintptr_t)i << PAGE_BITS;
        uint8_t *p = NULL;
        unsigned region = i >> 9;
        if (region == 2) p = g->ram + (at & (EWRAM - 1));
        else if (region == 3) p = g->ram + EWRAM;
        else if (region == 6) p = g->ram + EWRAM + IWRAM + ((at & 0x1ffff) < VRAM ? at & 0x1ffff : (at & 0x1ffff) - 0x8000);
        g->page[i].write = (uintptr_t)(p ? p : trap) - at;
        if (region >= 8 && region < 14) p = g->rom[i % ROM_PAGES];
        g->page[i].read = p ? (uintptr_t)p - at : 0;
    }
}

bool gba_init(gba_t *g, uint8_t *const *rom)
{
    memset(g, 0, sizeof(*g));
    g->rom = rom;
    g->ram_block = calloc(1, RAM_BYTES + 2 * PAD);
    g->map_base = calloc(1, (RAM_BYTES >> MAP_SHIFT) + 2);
    g->page = malloc(PAGES * sizeof(*g->page));
    if (!g->ram_block || !g->map_base || !g->page || !(g->sound = sound_open(g))) return false;
    // Lets one shift find the byte of any host address.
    g->ram = (uint8_t *)(((uintptr_t)g->ram_block + PAD - 1) & ~(uintptr_t)(PAD - 1));
    g->map = (uintptr_t)g->map_base - ((uintptr_t)g->ram >> MAP_SHIFT);
    memset(g->map_base + ((EWRAM + IWRAM + VRAM) >> MAP_SHIFT), MAP_TRAP, PAGE >> MAP_SHIFT);
    return true;
}

void gba_reset(gba_t *g, uint32_t entry)
{
    memset(g->r, 0, sizeof(g->r));
    memset(g->bank, 0, sizeof(g->bank));
    memset(g->io, 0, sizeof(g->io));
    memset(g->timer, 0, sizeof(g->timer));
    memset(g->dma, 0, sizeof(g->dma));
    memset(g->fifo, 0, sizeof(g->fifo));
    g->cpsr = 31;
    g->r[13] = 0x03007f00;
    g->bank[2][0] = 0x03007fa0;
    g->bank[3][0] = 0x03007fe0;
    g->r[15] = entry & ~3u;
    g->halted = g->dead = g->idle = g->video = g->pass = false;
    g->wait = g->slice = 0;
    g->time = 0;
    g->cycles = 0;
    // The program starts at the top of a frame.
    g->vblank = VBLANK_LINE * LINE_CYCLES;
    g->hblank = g->match = NEVER;
    IO(0x088) = 0x200;
    IO(0x134) = 0x8000;
    IO(POSTFLG) = 1;
    set_costs(g);
    sound_reset(g->sound);
}

void gba_free(gba_t *g)
{
    trans_close(g->trans);
    mp2k_close(g->mp2k);
    sound_close(g->sound);
    free(g->page);
    free(g->map_base);
    free(g->ram_block);
}
