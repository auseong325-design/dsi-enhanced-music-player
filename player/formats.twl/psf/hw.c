// Memory, counters, DMA, interrupts, and the loop that runs it all.
#include <stdlib.h>
#include <string.h>
#include "psx.h"

typedef uint32_t u32;

#define NEVER INT64_MAX
enum { LINES_NTSC = 263, LINES_PAL = 314, LINE_NTSC = 2153, LINE_PAL = 2168 };

// --- Interrupts -------------------------------------------------------------

void psx_yield(psx_t *p)
{
    p->time -= p->cycles;
    p->cycles = 0;
}

void psx_irq(psx_t *p, u32 bit)
{
    p->i_stat |= bit;
    p->idle = false;
    if (bit & p->i_mask) psx_yield(p);
}

void psx_exception(psx_t *p, u32 code)
{
    p->sr = (p->sr & ~63u) | (p->sr & 15) << 2;
    p->cause = (p->cause & ~0x7cu) | code << 2;
    p->epc = p->pc;
    p->pc = 0x80000080;
    p->slice = 0;                                   // Afterwards it may wait for the next one
}

// --- Counters ---------------------------------------------------------------

static u32 divider(const psx_t *p, unsigned i)
{
    u32 mode = p->counter[i].mode;
    if (i == 2) return mode & 0x200 ? 8 : 1;
    if (!(mode & 0x100)) return 1;
    return i == 0 ? 5 : p->frame == LINES_PAL * LINE_PAL ? LINE_PAL : LINE_NTSC;
}

static bool stopped(const psx_t *p, unsigned i)
{
    unsigned sync = p->counter[i].mode & 7;
    return i == 2 && (sync == 1 || sync == 7);
}

// Brings count and base up to date, and notes what was reached on the way.
static void counter_sync(psx_t *p, unsigned i, int64_t now)
{
    counter_t *c = p->counter + i;
    if (stopped(p, i))
    {
        c->base = now;
        return;
    }
    u32 step = divider(p, i), passed;
    int64_t late = now - c->base;
    if (late < 0) return;
    if (late >> 32) late &= 0xffffffff;             // Longer than anyone looks away
    passed = (u32)late / step;
    c->base = now - (u32)late % step;
    if (!passed) return;
    u32 total = c->count + passed, limit = c->mode & 8 && c->target ? c->target : 0x10000;
    if (total < c->count) total = ~0u;
    if (c->count <= c->target ? total >= c->target : total >= 0x10000 + c->target) c->mode |= 0x800;
    if (total >= 0xffff && (limit == 0x10000 || c->count > c->target)) c->mode |= 0x1000;
    if (c->count > limit) total = total < 0x10000 ? total : (total - 0x10000) % limit;
    else total %= limit;
    c->count = total;
}

static void counter_plan(psx_t *p, unsigned i)
{
    counter_t *c = p->counter + i;
    c->fire = NEVER;
    if (c->done || !(c->mode & 0x30) || stopped(p, i)) return;
    u32 best = ~0u;
    if (c->mode & 0x10)
    {
        best = c->target > c->count ? c->target - c->count : 0x10000 - c->count + c->target;
        if (c->mode & 8 && c->target == c->count && c->target) best = c->target;
    }
    if (c->mode & 0x20 && (!(c->mode & 8) || c->count > c->target))
    {
        u32 over = c->count < 0xffff ? 0xffff - c->count : 0x10000;
        if (over < best) best = over;
    }
    if (best != ~0u) c->fire = c->base + (int64_t)best * divider(p, i);
}

static u32 counter_read(psx_t *p, unsigned i, unsigned reg)
{
    counter_t *c = p->counter + i;
    if (reg == 2) return c->target;
    if (p->log) p->log->odd = true;                 // Changes by itself
    counter_sync(p, i, psx_now(p));
    if (reg == 0) return c->count;
    u32 v = c->mode;
    c->mode &= ~0x1800u;
    return v;
}

static void counter_write(psx_t *p, unsigned i, unsigned reg, u32 v)
{
    counter_t *c = p->counter + i;
    int64_t now = psx_now(p);
    v &= 0xffff;
    counter_sync(p, i, now);
    if (reg == 2) c->target = v;
    else
    {
        if (reg == 1) c->mode = (v & 0x3ff) | 0x400;
        c->count = reg ? 0 : v;
        c->base = now;
        c->done = false;
    }
    counter_plan(p, i);
    if (c->fire < p->time) psx_yield(p);            // Within this slice
}

// --- DMA --------------------------------------------------------------------

static void dma_flags(psx_t *p)
{
    bool old = p->dicr >> 31, on = p->dicr & 0x8000 || (p->dicr & 0x800000 && p->dicr >> 24 & p->dicr >> 16 & 0x7f);
    p->dicr = (p->dicr & 0x7fffffff) | (u32)on << 31;
    if (on && !old) psx_irq(p, IRQ_DMA);
}

static void dma_start(psx_t *p, unsigned c)
{
    u32 *d = p->dma[c], sync = d[2] >> 9 & 3;
    if (!(d[2] & 0x01000000) || !(p->dpcr >> (4 * c + 3) & 1) || p->dma_end[c]) return;
    if (sync == 0 && !(d[2] & 0x10000000)) return;
    u32 words = d[1] & 0xffff ? d[1] & 0xffff : 0x10000, at = d[0] & (PSX_RAM - 4);
    if (sync == 1) words *= d[1] >> 16 ? d[1] >> 16 : 1;
    if (sync == 2) words = 16;                      // A list for the screen
    if (words > PSX_RAM / 4) words = PSX_RAM / 4;
    if (c == 4)
    {
        bool from = d[2] & 1;
        spu_run(p->spu, psx_now(p));
        for (u32 left = words * 4; left;)
        {
            u32 n = PSX_RAM - at < left ? PSX_RAM - at : left;
            if (!from) psx_wrote(p, at, n);
            spu_dma(p->spu, at, n, !from);
            at = (at + n) & (PSX_RAM - 1);
            left -= n;
        }
        if (sync == 1) d[0] = (d[0] & 0xff000000) | at;
    }
    else if (c == 6)
        for (u32 i = 0; i < words; i++, at = (at - 4) & (PSX_RAM - 4))
        {
            psx_wrote(p, at, 4);
            *(u32 *)(p->ram + at) = i + 1 < words ? (at - 4) & (PSX_RAM - 4) : 0xffffff;
        }
    p->dma_end[c] = psx_now(p) + (c == 4 ? words * 4 : 64 + (words >> 2));
    if (p->dma_end[c] < p->time) psx_yield(p);
}

static void dma_done(psx_t *p, unsigned c)
{
    p->dma_end[c] = 0;
    p->dma[c][2] &= ~0x11000000u;
    if (p->dicr >> (16 + c) & 1)
    {
        p->dicr |= 1u << (24 + c);
        dma_flags(p);
    }
}

// --- Ports ------------------------------------------------------------------

static u32 port_read(psx_t *p, u32 at)              // at: of a word, from 0x1f801000
{
    if (at < 0x80)
    {
        if (at == 0x70) return p->i_stat;
        if (at == 0x74) return p->i_mask;
        if (at == 0x40 || at == 0x50) return 0xff;
        if (at == 0x44 || at == 0x54) return 7;     // Ready, but nobody is there
        return p->port[at >> 1] | (u32)p->port[(at >> 1) + 1] << 16;
    }
    if (at < 0xf0) return (at & 15) < 12 ? p->dma[(at >> 4) - 8][at >> 2 & 3] : 0;
    if (at == 0xf0) return p->dpcr;
    if (at == 0xf4) return p->dicr;
    if (at >= 0x100 && at < 0x130) return (at & 15) < 12 ? counter_read(p, at >> 4 & 3, at >> 2 & 3) : 0;
    if (at == 0x800) return 0x18;
    if (at == 0x814) return 0x1c802000 | p->gpu;
    return 0;
}

static void port_write(psx_t *p, u32 at, u32 v, u32 mask)
{
    if (at < 0x80)
    {
        if (at == 0x70) p->i_stat &= v | ~mask;
        else if (at == 0x74)
        {
            p->i_mask = (p->i_mask & ~mask) | (v & mask & 0x7ff);
            if (p->i_stat & p->i_mask) psx_yield(p);
        }
        else
        {
            if (mask & 0xffff) p->port[at >> 1] = v;
            if (mask >> 16) p->port[(at >> 1) + 1] = v >> 16;
        }
    }
    else if (at < 0xf0)
    {
        unsigned c = (at >> 4) - 8, k = at >> 2 & 3;
        if (k == 3) return;
        p->dma[c][k] = (p->dma[c][k] & ~mask) | (v & mask);
        if (k == 2)
        {
            if (!(v & mask & 0x01000000) && mask >> 24) p->dma_end[c] = 0;
            dma_start(p, c);
        }
    }
    else if (at == 0xf0)
    {
        p->dpcr = (p->dpcr & ~mask) | (v & mask);
        for (unsigned c = 0; c < 7; c++) dma_start(p, c);
    }
    else if (at == 0xf4)
    {
        // Flags are cleared by ones.
        p->dicr = (p->dicr & 0x7f000000 & ~(v & mask)) | (p->dicr & 0xffffff & ~mask) | (v & mask & 0xff803f);
        dma_flags(p);
    }
    else if (at >= 0x100 && at < 0x130 && (at & 15) < 12) counter_write(p, at >> 4 & 3, at >> 2 & 3, v);
}

u32 psx_read_slow(psx_t *p, u32 a, unsigned size)
{
    u32 all = size == 4 ? ~0u : size == 2 ? 0xffff : 0xff;
    a &= 0x1fffffff & ~(size - 1);
    if (a < 0x800000) return *(const u32 *)(p->ram + (a & (PSX_RAM - 4))) >> (a & 3) * 8 & all;
    if (a >> 10 == 0x1f800000 >> 10) return *(const u32 *)(p->scratch + (a & 0x3fc)) >> (a & 3) * 8 & all;
    if (a >> 12 != 0x1f801) return 0;
    a &= 0xfff;
    if (a >= 0xc00)
    {
        spu_run(p->spu, psx_now(p));
        if (p->log && (a & 15) == 12 && a < 0xd80) p->log->odd = true;      // An envelope moves by itself
        u32 v = spu_read(p->spu, a & 0x3fe);
        if (size == 4) v |= spu_read(p->spu, (a & 0x3fe) + 2) << 16;
        return v >> (a & 1) * 8 & all;
    }
    return port_read(p, a & ~3u) >> (a & 3) * 8 & all;
}

// Notes that a part of the RAM changes.
static void changes(psx_t *p, u32 at, u32 n)
{
    uint8_t *map = psx_map(p);
    for (u32 line = at >> LINE_BITS; line <= (at + n - 1) >> LINE_BITS; line++)
    {
        if (map[line] & MAP_CLEAN)
        {
            if (p->touch) p->touch(p, line);
            map[line] &= ~MAP_CLEAN;
        }
        if (map[line] & MAP_CODE)
        {
            u32 from = line << LINE_BITS, to = from + (1 << LINE_BITS);
            if (from < at) from = at;
            if (to > at + n) to = at + n;
            if (!mips_dirty(p->trans, from, to - from)) map[line] &= ~MAP_CODE;
        }
    }
}

void psx_wrote(psx_t *p, u32 at, u32 n) { if (n) changes(p, at, n); }

void psx_write_slow(psx_t *p, u32 a, u32 v, unsigned size)
{
    a &= 0x1fffffff & ~(size - 1);
    uint8_t *to;
    if (a < 0x800000)
    {
        a &= PSX_RAM - 1;
        changes(p, a, size);
        to = p->ram + a;
    }
    else if (a >> 10 == 0x1f800000 >> 10) to = p->scratch + (a & 0x3ff);
    else
    {
        if (a >> 12 != 0x1f801) return;
        p->dirty++;
        a &= 0xfff;
        if (a >= 0xc00)
        {
            if (a & 1) return;
            spu_write(p->spu, a & 0x3fe, v & 0xffff);
            if (size == 4) spu_write(p->spu, (a & 0x3fe) + 2, v >> 16);
            return;
        }
        u32 shift = (a & 3) * 8, mask = (size == 4 ? ~0u : size == 2 ? 0xffff : 0xff) << shift;
        port_write(p, a & ~3u, v << shift, mask);
        return;
    }
    if (size == 4) *(u32 *)to = v;
    else if (size == 2) *(uint16_t *)to = (uint16_t)v;
    else *to = (uint8_t)v;
}

// --- Time -------------------------------------------------------------------

static void events(psx_t *p)
{
    int64_t now = p->time;
    if (now >= p->vblank)
    {
        p->vblank += p->frame;
        p->gpu ^= 0x80000000;
        psx_irq(p, IRQ_VBLANK);
    }
    for (unsigned i = 0; i < 3; i++)
        if (now >= p->counter[i].fire)
        {
            counter_t *c = p->counter + i;
            counter_sync(p, i, now);
            if (!(c->mode & 0x40)) c->done = true;
            if (c->mode & 0x80)
            {
                c->mode ^= 0x400;                   // Every second one arrives
                if (!(c->mode & 0x400)) psx_irq(p, IRQ_TIMER << i);
            }
            else psx_irq(p, IRQ_TIMER << i);
            counter_plan(p, i);
        }
    for (unsigned c = 0; c < 7; c++) if (p->dma_end[c] && now >= p->dma_end[c]) dma_done(p, c);
    if (spu_waiting(p->spu)) spu_run(p->spu, now);
}

static int64_t next_event(const psx_t *p)
{
    int64_t next = p->vblank;
    for (unsigned i = 0; i < 3; i++) if (p->counter[i].fire < next) next = p->counter[i].fire;
    for (unsigned c = 0; c < 7; c++) if (p->dma_end[c] && p->dma_end[c] < next) next = p->dma_end[c];
    if (spu_waiting(p->spu) && p->time + 32 * SPU_CYCLES < next) next = p->time + 32 * SPU_CYCLES;
    return next;
}

// Watches the loop at the program counter for two rounds. If nothing changes
// between them, or only counts down like a timeout, the time until the next
// event can be skipped. Returns the cycles that were skipped.
static int64_t skip_loop(psx_t *p, int64_t left)
{
    enum { REACH = 64, MARGIN = 16 };
    u32 start = p->pc, from = p->last_pc;
    p->last_pc = start;
    if (start - from + 256 > 512) return 0;
    r3000_run(p, start, REACH);                     // May still settle something
    if (p->pc != start || p->cycles <= 0) return 0;
    psx_log_t log[2];
    u32 before[2][34], dirty = p->dirty;
    int32_t period = 0;
    for (unsigned k = 0; k < 2; k++)
    {
        log[k].loads = log[k].stores = 0;
        log[k].odd = false;
        memcpy(before[k], p->r, sizeof(before[k]));
        period = p->cycles;
        p->log = log + k;
        r3000_run(p, start, REACH);
        p->log = NULL;
        period -= p->cycles;
        if (p->pc != start || p->cycles <= 0 || log[k].odd) return 0;
    }
    if (dirty != p->dirty || p->dead || log[0].loads != log[1].loads || log[0].stores != log[1].stores ||
        memcmp(log[0].load, log[1].load, 4 * log[0].loads) || memcmp(log[0].store, log[1].store, 4 * log[0].stores)) return 0;
    // Values that count down by the same amount every round
    u32 rounds = ~0u;
    bool counts = false;
    for (unsigned i = 0; i < 34 + log[1].stores; i++)
    {
        u32 a, b, c;
        if (i < 34) a = before[0][i], b = before[1][i], c = p->r[i];
        else a = log[0].before[i-34], b = log[1].before[i-34], c = psx_read(p, log[1].store[i-34], 4);
        if (b == c && a == b) continue;
        u32 step = b - c;
        if (a - b != step || step > 0x10000 || (int32_t)c <= 0) return 0;
        counts = true;
        u32 n = c / step;
        if (n < MARGIN) return 0;
        if (n - MARGIN / 2 < rounds) rounds = n - MARGIN / 2;
    }
    left -= 3 * period;
    if (left <= 0 || period <= 0) return 0;
    if (!counts) return left;
    u32 fit = (u32)(left / period);
    if (rounds > fit) rounds = fit;
    if (!rounds) return 0;
    for (unsigned i = 0; i < 34 + log[1].stores; i++)
        if (i < 34) p->r[i] -= (before[1][i] - p->r[i]) * rounds;
        else
        {
            u32 v = psx_read(p, log[1].store[i-34], 4);
            psx_write(p, log[1].store[i-34], v - (log[1].before[i-34] - v) * rounds, 4);
        }
    return (int64_t)rounds * period;
}

void psx_run(psx_t *p, int64_t until)
{
    enum { SHORT = 1024, LONG = 16384, STORM = 768, CALM = 4096 };
    // A storm of interrupts must not take forever, not even if nobody answers them.
    unsigned close = 0;
    int64_t last = p->time - CALM;
    while (p->time < until)
    {
        events(p);
        if (p->i_stat & p->i_mask && (p->sr & 0x401) == 0x401 && !p->dead && (close < STORM || p->time - last >= CALM))
        {
            if (p->time - last < 256) close++;
            last = p->time;
            p->idle = false;
            psx_exception(p, 0);
        }
        int64_t next = next_event(p);
        if (next > until) next = until;
        const int least = close < STORM ? 64 : CALM;
        if (next < p->time + least) next = p->time + least, close++;
        if (p->idle || p->dead)
        {
            p->stat_idle += (u32)(next - p->time);
            p->time = next;
            p->idle = false;                        // Whoever waits looks again
            continue;
        }
        int64_t left = next - p->time;
        u32 limit = p->slice ? p->slice : SHORT;
        int32_t cycles = left < limit ? (int32_t)left : (int32_t)limit;
        int64_t began = p->time;
        p->time += cycles;
        p->cycles = cycles;
        int64_t skipped = p->slice && cycles >= 512 ? skip_loop(p, left) : 0;
        if (skipped)
        {
            psx_yield(p);
            p->stat_ran += (u32)(p->time - began);
            p->stat_idle += (u32)skipped;
            p->time += skipped;
            continue;
        }
        if (p->cycles > 0)
        {
            if (p->trans) mips_run(p->trans, p);
            else r3000_run(p, ~0u, INT32_MAX);
        }
        p->slice = limit < LONG ? limit * 2 : LONG;
        psx_yield(p);
        p->stat_ran += (u32)(p->time - began);
    }
    spu_run(p->spu, p->time);
}

// --- Set-up -----------------------------------------------------------------

bool psx_init(psx_t *p)
{
    // The map lies in front, a word behind the end may be read.
    uint8_t *block = calloc(1, LINES + PSX_RAM + PAD);
    if (!block) return false;
    p->ram = block + LINES;
    return (p->spu = spu_open(p)) != NULL;
}

void psx_free(psx_t *p)
{
    mips_close(p->trans);
    spu_close(p->spu);
    if (p->ram) free(p->ram - LINES);
}

void psx_refresh(psx_t *p, unsigned hz)
{
    p->frame = hz == 50 ? LINES_PAL * LINE_PAL : LINES_NTSC * LINE_NTSC;
    p->vblank = p->time + p->frame;
}

void psx_reset(psx_t *p)
{
    memset(p->r, 0, offsetof(psx_t, ram));
    memset(&p->time, 0, offsetof(psx_t, spu) - offsetof(psx_t, time));
    psx_refresh(p, 60);
    p->sr = 0x40000401;
    p->dpcr = 0x07654321;
    p->port[0x60 >> 1] = 0x0b88;
    for (unsigned i = 0; i < 3; i++) p->counter[i].fire = NEVER;
    kernel_reset(p);
    spu_reset(p->spu);
}
