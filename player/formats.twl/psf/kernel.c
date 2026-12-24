// The kernel calls that programs with music use, written from the public
// documentation. No code of the original is needed: every entry point in low
// memory holds a trap opcode, and lands in kernel_trap().
#include <string.h>
#include "psx.h"

typedef uint32_t u32;
typedef int32_t s32;

// Our layout of the first 64 KiB. Programs find these through the tables.
enum {
    TABLES = 0x100, TABLE_A = 0x200, TABLE_C = 0x674, TABLE_B = 0x874, HANDLER = 0xc80,
    STUBS = 0x1000, STACK = 0x5000, EXIT = 0x6000,
    TCB = 0xe000, TCBS = 4, TCB_SIZE = 0xc0, PCB = 0xe300, CHAINS = 0xe310, EVCB = 0xe400, EVENTS = 32, EVCB_SIZE = 0x1c,
    MEMORY = 0xe800, MEMORY_END = 0xff00,
};
enum { A0 = 4, A1, A2, A3, V0 = 2, V1 = 3, T1 = 9, GP = 28, SP = 29, FP = 30, RA = 31 };
// Traps. The calls have their number in the low byte.
enum {
    T_A = 0x100, T_B = 0x200, T_C = 0x300, T_DISPATCH = 0x400, T_EXCEPTION = 0x403,
    T_FIRST, T_SECOND, T_EVENT, T_TIMER, T_DEFAULT, T_RETURN,
};
enum { FREE = 0, OFF = 0x1000, BUSY = 0x2000, READY = 0x4000, CALLBACK = 0x1000 };

static u32 rd(psx_t *p, u32 a) { return psx_read(p, a & ~3u, 4); }
static void wr(psx_t *p, u32 a, u32 v) { psx_write(p, a & ~3u, v, 4); }
static u32 rb(psx_t *p, u32 a) { return psx_read(p, a, 1); }
static void wb(psx_t *p, u32 a, u32 v) { psx_write(p, a, v, 1); }

static u32 trap_at(u32 n) { return 0x80000000 | (STUBS + (n - T_A) * 4); }

static void call(psx_t *p, u32 to, u32 back)
{
    p->pc = to;
    p->r[RA] = trap_at(back);
}

// --- Threads ----------------------------------------------------------------

static u32 tcb(psx_t *p) { return rd(p, rd(p, TABLES + 8)); }

static void save(psx_t *p, u32 pc)
{
    u32 t = tcb(p);
    for (unsigned i = 0; i < 32; i++) wr(p, t + 8 + 4 * i, p->r[i]);
    wr(p, t + 0x88, pc);
    wr(p, t + 0x8c, p->r[R_HI]);
    wr(p, t + 0x90, p->r[R_LO]);
    wr(p, t + 0x94, p->sr);
    wr(p, t + 0x98, p->cause);
}

static void resume(psx_t *p)
{
    u32 t = tcb(p);
    for (unsigned i = 1; i < 32; i++) p->r[i] = rd(p, t + 8 + 4 * i);
    p->pc = rd(p, t + 0x88) & ~3u;
    p->r[R_HI] = rd(p, t + 0x8c);
    p->r[R_LO] = rd(p, t + 0x90);
    u32 sr = rd(p, t + 0x94);
    p->sr = (sr & ~15u) | (sr >> 2 & 15);
    psx_yield(p);
}

static u32 open_thread(psx_t *p, u32 pc, u32 sp, u32 gp)
{
    for (unsigned i = 0; i < TCBS; i++)
    {
        u32 t = TCB + i * TCB_SIZE;
        if (rd(p, t) == 0x4000) continue;
        wr(p, t, 0x4000);
        wr(p, t + 0x88, pc);
        wr(p, t + 8 + 4 * GP, gp);
        wr(p, t + 8 + 4 * SP, sp);
        wr(p, t + 8 + 4 * FP, sp);
        wr(p, t + 0x94, 0x40000404);
        return 0xff000000 | i;
    }
    return ~0u;
}

static bool change_thread(psx_t *p, u32 handle)
{
    u32 i = handle & 0xffff;
    if (i >= TCBS || rd(p, TCB + i * TCB_SIZE) != 0x4000) return false;
    p->r[V0] = 1;
    u32 sr = p->sr;
    p->sr = (sr & ~63u) | (sr & 15) << 2;
    save(p, p->r[RA]);
    wr(p, rd(p, TABLES + 8), 0x80000000 | (TCB + i * TCB_SIZE));
    resume(p);
    return true;
}

// --- Events -----------------------------------------------------------------

static u32 event(u32 handle)
{
    u32 i = handle & 0xffff;
    return handle >> 24 == 0xf1 && i < EVENTS ? EVCB + i * EVCB_SIZE : 0;
}

static u32 open_event(psx_t *p, u32 class, u32 spec, u32 mode, u32 function)
{
    for (unsigned i = 0; i < EVENTS; i++)
    {
        u32 e = EVCB + i * EVCB_SIZE;
        if (rd(p, e + 4)) continue;
        wr(p, e, class);
        wr(p, e + 4, OFF);
        wr(p, e + 8, spec);
        wr(p, e + 12, mode);
        wr(p, e + 16, function);
        return 0xf1000000 | i;
    }
    return ~0u;
}

// Goes on with event i, and to back when all are done. Functions of the
// program run in between: what is needed afterwards waits on their stack.
static void deliver(psx_t *p, u32 class, u32 spec, unsigned i, u32 back)
{
    for (; i < EVENTS; i++)
    {
        u32 e = EVCB + i * EVCB_SIZE;
        if (rd(p, e + 4) != BUSY || rd(p, e) != class || rd(p, e + 8) != spec) continue;
        u32 f = rd(p, e + 16);
        if (rd(p, e + 12) != CALLBACK) wr(p, e + 4, READY);
        else if (f)
        {
            u32 sp = p->r[SP] - 48;
            wr(p, sp + 32, class);
            wr(p, sp + 36, spec);
            wr(p, sp + 40, i + 1);
            wr(p, sp + 44, back);
            p->r[SP] = sp;
            call(p, f, T_EVENT);
            return;
        }
    }
    p->pc = back;
}

static void undeliver(psx_t *p, u32 class, u32 spec)
{
    for (u32 e = EVCB; e < EVCB + EVENTS * EVCB_SIZE; e += EVCB_SIZE)
        if (rd(p, e + 4) == READY && rd(p, e) == class && rd(p, e + 8) == spec && rd(p, e + 12) != CALLBACK) wr(p, e + 4, BUSY);
}

// --- Interrupts -------------------------------------------------------------

// The chains of handlers, four priorities. Runs until a function of the
// program has to be called, or the interrupt is over.
static void interrupt_step(psx_t *p)
{
    static const uint8_t bits[4] = {0, 6, 5, 4};
    static const uint8_t classes[11] = {1, 2, 3, 4, 5, 6, 6, 8, 11, 9, 10};
    kernel_t *k = &p->kernel;
    for (;;)
    {
        while (k->element)
        {
            u32 f = rd(p, k->element + 8);
            if (f && !k->phase)
            {
                k->phase = 1;
                call(p, f, T_FIRST);
                return;
            }
            k->phase = 0;
            k->element = ++k->links < 64 ? rd(p, k->element) : 0;
        }
        u32 pending = p->i_stat & p->i_mask;
        if (k->priority == 1)
            for (; k->index < 4; k->index++)
                if (pending >> bits[k->index] & 1)
                {
                    deliver(p, 0xf2000000 | (3 - k->index), 2, 0, trap_at(T_TIMER));
                    return;
                }
        if (k->priority == 3)
            for (; k->index < 11; k->index++)
                if (pending >> k->index & 1)
                {
                    if (k->acknowledge >> k->index & 1) p->i_stat &= ~(1u << k->index);
                    deliver(p, 0xf0000000 | classes[k->index], 0x1000, 0, trap_at(T_DEFAULT));
                    return;
                }
        k->index = k->phase = 0;
        if (++k->priority > 3) break;
        k->element = rd(p, rd(p, TABLES) + 8 * k->priority);
    }
    if (!k->hook)
    {
        resume(p);
        return;
    }
    u32 h = k->hook;
    p->r[RA] = p->pc = rd(p, h) & ~3u;
    p->r[SP] = rd(p, h + 4);
    p->r[FP] = rd(p, h + 8);
    for (unsigned i = 0; i < 8; i++) p->r[16 + i] = rd(p, h + 12 + 4 * i);
    p->r[GP] = rd(p, h + 0x2c);
    p->r[V0] = 1;
}

static void exception(psx_t *p)
{
    kernel_t *k = &p->kernel;
    unsigned code = p->cause >> 2 & 31;
    p->r[26] = 0;
    if (code == 8)
    {
        u32 on = p->sr & 0x404;
        p->pc = p->epc + 4;
        if (p->r[A0] == 1)
        {
            p->r[V0] = on == 0x404;
            p->sr &= ~0x404u;
        }
        else if (p->r[A0] == 2) p->sr |= 0x404;
        p->sr = (p->sr & ~15u) | (p->sr >> 2 & 15);
        psx_yield(p);
        return;
    }
    if (code)
    {
        // A trap after a division is no reason to stop.
        p->pc = p->epc + 4;
        p->sr = (p->sr & ~15u) | (p->sr >> 2 & 15);
        return;
    }
    save(p, p->epc);
    p->r[SP] = 0x80000000 | (STACK - 32);
    k->priority = k->phase = k->index = k->links = 0;
    k->element = rd(p, rd(p, TABLES));
    interrupt_step(p);
}

// --- Heap: blocks with a header of size and "in use" (bit 0) ---------------

static u32 allocate(psx_t *p, u32 n)
{
    kernel_t *k = &p->kernel;
    if (n > PSX_RAM) return 0;
    n = (n + 7) & ~7u;
    u32 at = k->heap, end = k->heap + k->heap_size, budget = 4096;
    while (at + 4 <= end && at >= k->heap && budget--)
    {
        u32 h = rd(p, at), size = h & ~3u;
        if (!(h & 1))
        {
            // Joins the free ones that follow
            for (u32 next = at + 4 + size; next + 4 <= end && size < n && budget; budget--)
            {
                u32 more = rd(p, next);
                if (more & 1 || more > k->heap_size) break;
                size += (more & ~3u) + 4;
                next = at + 4 + size;
            }
            if (size > end - at - 4) return 0;
            if (size >= n)
            {
                if (size >= n + 12)
                {
                    wr(p, at + 4 + n, size - n - 4);
                    size = n;
                }
                wr(p, at, size | 1);
                return at + 4;
            }
            wr(p, at, size);
        }
        at += 4 + size;
    }
    return 0;
}

static void release(psx_t *p, u32 at)
{
    kernel_t *k = &p->kernel;
    if (at - k->heap >= 4 && at - k->heap < k->heap_size) wr(p, at - 4, rd(p, at - 4) & ~1u);
}

static void init_heap(psx_t *p, u32 at, u32 size)
{
    kernel_t *k = &p->kernel;
    k->heap = (at + 3) & ~3u;
    size &= ~3u;
    k->heap_size = size > PSX_RAM ? PSX_RAM : size;
    if (k->heap_size >= 8) wr(p, k->heap, k->heap_size - 4);
    else k->heap_size = 0;
}

// --- Memory and strings -----------------------------------------------------

static void fill(psx_t *p, u32 to, u32 v, u32 n)
{
    if (n > PSX_RAM) return;
    p->cycles -= n;
    while (n--) wb(p, to++, v);
}

static void copy(psx_t *p, u32 to, u32 from, u32 n)
{
    if (n > PSX_RAM) return;
    p->cycles -= 2 * n;
    if (to > from && to < from + n) while (n--) wb(p, to + n, rb(p, from + n));
    else while (n--) wb(p, to++, rb(p, from++));
}

static u32 compare(psx_t *p, u32 a, u32 b, u32 n, bool text)
{
    for (; n; n--, a++, b++)
    {
        s32 d = (s32)rb(p, a) - (s32)rb(p, b);
        if (d) return (u32)d;
        if (text && !rb(p, a)) break;
        p->cycles -= 4;
    }
    return 0;
}

static u32 length(psx_t *p, u32 s)
{
    u32 n = 0;
    while (n < PSX_RAM && rb(p, s + n)) n++;
    p->cycles -= 3 * n;
    return n;
}

static u32 find(psx_t *p, u32 s, u32 c, bool last)
{
    u32 found = 0;
    for (u32 n = 0; n < PSX_RAM; n++, s++)
    {
        u32 v = rb(p, s);
        if (v == (c & 255))
        {
            found = s;
            if (!last) break;
        }
        if (!v) break;
    }
    return found;
}

// Characters at the start that are in the list, or are not.
static u32 span(psx_t *p, u32 s, u32 list, bool in)
{
    u32 n = 0;
    for (u32 c; n < PSX_RAM && (c = rb(p, s + n)); n++) if ((find(p, list, c, false) != 0) != in) break;
    return n;
}

static u32 upper(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
static u32 lower(u32 c) { return c - 'A' < 26 ? c + 32 : c; }

static u32 number(psx_t *p, u32 s, u32 end, u32 base)
{
    u32 v = 0, start = s;
    while (rb(p, s) == ' ' || rb(p, s) - 9 < 5) s++;
    bool minus = rb(p, s) == '-';
    if (minus || rb(p, s) == '+') s++;
    if ((!base || base == 16) && rb(p, s) == '0' && lower(rb(p, s + 1)) == 'x') s += 2, base = 16;
    if (!base) base = rb(p, s) == '0' ? 8 : 10;
    for (unsigned i = 0; i < 64; i++, s++)
    {
        u32 c = lower(rb(p, s)), d = c - '0' < 10 ? c - '0' : c - 'a' < 26 ? c - 'a' + 10 : 99;
        if (d >= base) break;
        v = v * base + d;
        start = s + 1;
    }
    if (end) wr(p, end, start);
    return minus ? 0 - v : v;
}

static u32 token(psx_t *p, u32 s, u32 list)
{
    kernel_t *k = &p->kernel;
    if (!s) s = k->token;
    if (!s) return 0;
    s += span(p, s, list, true);
    if (!rb(p, s))
    {
        k->token = 0;
        return 0;
    }
    u32 end = s + span(p, s, list, false);
    k->token = rb(p, end) ? end + 1 : 0;
    wb(p, end, 0);
    return s;
}

// --- Calls ------------------------------------------------------------------

static u32 random_number(psx_t *p)
{
    p->kernel.random = p->kernel.random * 0x41c64e6d + 0x3039;
    return p->kernel.random >> 16 & 0x7fff;
}

// Each returns true if it chose the next address itself.
static bool call_a(psx_t *p, u32 n)
{
    u32 *r = p->r, a = r[A0], b = r[A1], c = r[A2], v = 0;
    switch (n)
    {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x42: case 0x51: v = ~0u; break;     // No files
    case 0x06: case 0x3a: case 0x40: case 0xa0: p->dead = true; psx_yield(p); break;
    case 0x0a: v = a - '0' < 10 ? a - '0' : lower(a) - 'a' < 26 ? lower(a) - 'a' + 10 : 9999999; break;
    case 0x0c: case 0x0d: v = number(p, a, b, c); break;
    case 0x0e: case 0x0f: v = (s32)a < 0 ? 0 - a : a; break;
    case 0x10: case 0x11: v = number(p, a, 0, 10); break;
    case 0x13:                                              // setjmp
        wr(p, a, r[RA]);
        wr(p, a + 4, r[SP]);
        wr(p, a + 8, r[FP]);
        for (unsigned i = 0; i < 8; i++) wr(p, a + 12 + 4 * i, r[16 + i]);
        wr(p, a + 0x2c, r[GP]);
        break;
    case 0x14:                                              // longjmp
        p->pc = r[RA] = rd(p, a) & ~3u;
        r[SP] = rd(p, a + 4);
        r[FP] = rd(p, a + 8);
        for (unsigned i = 0; i < 8; i++) r[16 + i] = rd(p, a + 12 + 4 * i);
        r[GP] = rd(p, a + 0x2c);
        r[V0] = b;
        return true;
    case 0x15: copy(p, a + length(p, a), b, length(p, b) + 1); v = a; break;
    case 0x16:
    {
        u32 k = length(p, b), at = a + length(p, a);
        if (k > c) k = c;
        copy(p, at, b, k);
        wb(p, at + k, 0);
        v = a;
        break;
    }
    case 0x17: v = compare(p, a, b, PSX_RAM, true); break;
    case 0x18: v = compare(p, a, b, c < PSX_RAM ? c : PSX_RAM, true); break;
    case 0x19: copy(p, a, b, length(p, b) + 1); v = a; break;
    case 0x1a:
    {
        u32 k = length(p, b);
        if (c > PSX_RAM) c = 0;
        copy(p, a, b, k < c ? k : c);
        if (k < c) fill(p, a + k, 0, c - k);
        v = a;
        break;
    }
    case 0x1b: v = length(p, a); break;
    case 0x1c: case 0x1e: v = find(p, a, b, false); break;
    case 0x1d: case 0x1f: v = find(p, a, b, true); break;
    case 0x20: v = a + span(p, a, b, false); if (!rb(p, v)) v = 0; break;
    case 0x21: v = span(p, a, b, true); break;
    case 0x22: v = span(p, a, b, false); break;
    case 0x23: v = token(p, a, b); break;
    case 0x24:
    {
        u32 k = length(p, b);
        for (u32 i = 0; i < 65536; i++)
        {
            if (!compare(p, a + i, b, k, false)) { v = a + i; break; }
            if (!rb(p, a + i)) break;
        }
        break;
    }
    case 0x25: v = upper(a & 255); break;
    case 0x26: v = lower(a & 255); break;
    case 0x27: copy(p, b, a, c); v = a; break;
    case 0x28: fill(p, a, 0, b); v = a; break;
    case 0x29: case 0x2d: v = compare(p, a, b, c < PSX_RAM ? c : 0, false); break;
    case 0x2a: case 0x2c: copy(p, a, b, c); v = a; break;
    case 0x2b: fill(p, a, b, c); v = a; break;
    case 0x2e: for (u32 i = 0; i < c && i < PSX_RAM; i++) if (rb(p, a + i) == (b & 255)) { v = a + i; break; } break;
    case 0x2f: v = random_number(p); break;
    case 0x30: p->kernel.random = a; break;
    case 0x33: v = allocate(p, a); break;
    case 0x34: release(p, a); break;
    case 0x37:
        if (a && b <= PSX_RAM / a) a *= b;
        else a = 0;
        v = allocate(p, a);
        if (v) fill(p, v, 0, a);
        break;
    case 0x38:
        v = b ? allocate(p, b) : 0;
        if (v && a)
        {
            u32 old = rd(p, a - 4) & ~3u;
            copy(p, v, a, old < b ? old : b);
        }
        if (a) release(p, a);
        break;
    case 0x39: init_heap(p, a, b); break;
    case 0x44: mips_flush(p->trans); p->cycles -= 400; psx_yield(p); break;
    case 0x4d: v = psx_read(p, 0x1f801814, 4); break;
    default: break;                                         // Text output, discs, cards, screen
    }
    r[V0] = v;
    return false;
}

static bool call_b(psx_t *p, u32 n)
{
    u32 *r = p->r, a = r[A0], b = r[A1], c = r[A2], v = 0, e;
    kernel_t *k = &p->kernel;
    switch (n)
    {
    case 0x00:
        a = (a + 3) & ~3u;
        if (a <= MEMORY_END - k->memory) v = 0x80000000 | k->memory, k->memory += a;
        break;
    case 0x02:
        if (a > 2) break;
        psx_write(p, 0x1f801104 + a * 16, 0, 2);
        psx_write(p, 0x1f801108 + a * 16, b, 2);
        psx_write(p, 0x1f801104 + a * 16, (c & 16 ? 0x49 : 0x48) | (c & 1 ? 0 : 0x100) | (c & 0x1000 ? 0x10 : 0), 2);
        v = 1;
        break;
    case 0x03: if (a < 3) v = psx_read(p, 0x1f801100 + a * 16, 2); break;
    case 0x04: case 0x05:
        if (a > 3) break;
        e = a == 3 ? 1 : 16u << a;
        psx_write(p, 0x1f801074, n == 4 ? p->i_mask | e : p->i_mask & ~e, 4);
        v = n == 5 || a < 3;
        break;
    case 0x06: if (a < 3) psx_write(p, 0x1f801100 + a * 16, 0, 2), v = 1; break;
    case 0x07: p->dirty++; deliver(p, a, b, 0, r[RA]); return true;
    case 0x08: v = open_event(p, a, b, c, r[A3]); break;
    case 0x09: if ((e = event(a))) wr(p, e + 4, FREE); v = 1; break;
    case 0x0a:
        e = event(a);
        if (e && rd(p, e + 4) == READY) wr(p, e + 4, BUSY), v = 1;
        else if (e && rd(p, e + 4) == BUSY)
        {
            // Tried again after the next interrupt
            p->pc -= 4;
            p->idle = true;
            psx_yield(p);
            return true;
        }
        break;
    case 0x0b: if ((e = event(a)) && rd(p, e + 4) == READY) p->dirty++, wr(p, e + 4, BUSY), v = 1; break;
    case 0x0c: case 0x0d: if ((e = event(a)) && rd(p, e + 4)) p->dirty++, wr(p, e + 4, n == 0x0c ? BUSY : OFF); v = 1; break;
    case 0x0e: v = open_thread(p, a, b, c); break;
    case 0x0f: if ((a & 0xffff) < TCBS) wr(p, TCB + (a & 0xffff) * TCB_SIZE, 0x1000); v = 1; break;
    case 0x10: if (change_thread(p, a)) return true; v = 1; break;
    case 0x12: if (a) fill(p, a, 0xff, b < 34 ? b : 34); if (c) fill(p, c, 0xff, r[A3] < 34 ? r[A3] : 34); v = 1; break;
    case 0x15: if (b) wr(p, b, ~0u); v = 1; break;
    case 0x16: v = ~0u; break;
    case 0x17: resume(p); return true;
    case 0x18: k->hook = 0; v = 0x80000000 | EXIT; break;
    case 0x19: k->hook = a == (0x80000000 | EXIT) ? 0 : a; break;
    case 0x20: undeliver(p, a, b); break;
    case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x51: case 0x53: v = ~0u; break;
    case 0x38: p->dead = true; psx_yield(p); break;
    case 0x3d: v = a; break;
    case 0x56: v = TABLE_C; break;
    case 0x57: v = TABLE_B; break;
    case 0x5b: v = 1; break;
    case 0x5c: case 0x5d: v = 1; break;
    default: break;
    }
    r[V0] = v;
    return false;
}

static bool call_c(psx_t *p, u32 n)
{
    u32 *r = p->r, a = r[A0], b = r[A1], v = 0;
    kernel_t *k = &p->kernel;
    u32 head = rd(p, TABLES) + 8 * (a & 3);
    switch (n)
    {
    case 0x02: wr(p, b, rd(p, head)); wr(p, head, b); break;
    case 0x03:
        // The original only manages the first one. All of them work here.
        for (unsigned i = 0; i < 64 && rd(p, head); i++, head = rd(p, head))
            if (rd(p, head) == b) { wr(p, head, rd(p, b)); v = b; break; }
        break;
    case 0x0a: if (a < 4) v = k->clear[a], k->clear[a] = b != 0; break;
    case 0x0d: if (a < 11) k->acknowledge = (k->acknowledge & ~(1u << a)) | (b != 0) << a; break;
    default: break;
    }
    r[V0] = v;
    return false;
}

bool kernel_trap(psx_t *p, u32 n)
{
    kernel_t *k = &p->kernel;
    u32 *r = p->r;
    p->pc += 4;
    p->cycles -= 24;
    if (n >= T_A && n < T_DISPATCH)
    {
        bool gone = n < T_B ? call_a(p, n & 255) : n < T_C ? call_b(p, n & 255) : call_c(p, n & 255);
        if (!gone) p->pc = r[RA] & ~3u;
        return true;
    }
    switch (n)
    {
    case T_DISPATCH: case T_DISPATCH + 1: case T_DISPATCH + 2:
    {
        // The tables are in RAM, programs may have put their own functions there.
        static const uint16_t tables[3] = {TABLE_A, TABLE_B, TABLE_C}, sizes[3] = {0xb5, 0x5e, 0x1e};
        unsigned t = n - T_DISPATCH;
        u32 f = r[T1];
        if (f < sizes[t]) p->pc = rd(p, tables[t] + 4 * f) & ~3u;
        else r[V0] = 0, p->pc = r[RA] & ~3u;
        return true;
    }
    case T_EXCEPTION: exception(p); return true;
    case T_FIRST:
    {
        u32 f = rd(p, k->element + 4);
        if (!r[V0] || !f) interrupt_step(p);
        else
        {
            r[A0] = r[V0];
            call(p, f, T_SECOND);
        }
        return true;
    }
    case T_SECOND: case T_DEFAULT:
        if (n == T_DEFAULT) k->index++;
        interrupt_step(p);
        return true;
    case T_TIMER:
        if (k->clear[3 - (k->index & 3)])
        {
            p->i_stat &= ~(k->index ? 0x80u >> (k->index & 3) : 1u);
            resume(p);
            return true;
        }
        k->index++;
        interrupt_step(p);
        return true;
    case T_EVENT:
    {
        u32 sp = r[SP];
        r[SP] = sp + 48;
        deliver(p, rd(p, sp + 32), rd(p, sp + 36), rd(p, sp + 40), rd(p, sp + 44) & ~3u);
        return true;
    }
    case T_RETURN: resume(p); return true;
    }
    return false;
}

void kernel_reset(psx_t *p)
{
    kernel_t *k = &p->kernel;
    // Before the program is loaded: it may bring its own.
    for (u32 n = T_A; n <= T_RETURN; n++) wr(p, STUBS + (n - T_A) * 4, KERNEL_TRAP(n));
    wr(p, 0x00, 3);
    wr(p, 0x04, 0x275a0c80);
    wr(p, 0x08, 0x03400008);
    wr(p, 0x60, 2);
    wr(p, 0x68, 255);
    wr(p, 0x80, KERNEL_TRAP(T_EXCEPTION));
    for (unsigned i = 0; i < 3; i++) wr(p, 0xa0 + 16 * i, KERNEL_TRAP(T_DISPATCH + i));
    for (u32 i = 0; i < 0xb5; i++) wr(p, TABLE_A + 4 * i, trap_at(T_A + i));
    for (u32 i = 0; i < 0x5e; i++) wr(p, TABLE_B + 4 * i, trap_at(T_B + i));
    for (u32 i = 0; i < 0x1e; i++) wr(p, TABLE_C + 4 * i, trap_at(T_C + i));
    wr(p, TABLE_C + 4 * 6, 0x80000000 | HANDLER);          // Patched by some libraries, never run
    wr(p, TABLES, 0x80000000 | CHAINS);
    wr(p, TABLES + 4, 0x20);
    wr(p, TABLES + 8, 0x80000000 | PCB);
    wr(p, TABLES + 12, 4);
    wr(p, TABLES + 16, 0x80000000 | TCB);
    wr(p, TABLES + 20, TCBS * TCB_SIZE);
    wr(p, TABLES + 32, 0x80000000 | EVCB);
    wr(p, TABLES + 36, EVENTS * EVCB_SIZE);
    wr(p, PCB, 0x80000000 | TCB);
    wr(p, TCB, 0x4000);
    for (unsigned i = 1; i < TCBS; i++) wr(p, TCB + i * TCB_SIZE, 0x1000);
    wr(p, EXIT, trap_at(T_RETURN));
    wr(p, EXIT + 4, 0x80000000 | (STACK - 32));
    k->memory = MEMORY;
    k->random = 1;
    for (unsigned i = 0; i < 4; i++) k->clear[i] = 1;
    // Until the program says otherwise. Most say so.
    init_heap(p, 0x80010000, 0);
}
