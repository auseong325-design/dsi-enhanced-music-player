// ARM7TDMI interpreter: the whole processor on a host, and on the console the
// reference for the translator and the engine for code that changes itself.
#include "gba.h"

typedef uint32_t u32;

static inline u32 ror(u32 v, unsigned n) { return n &= 31, n ? v >> n | v << (32 - n) : v; }

unsigned thumb_extra(u32 op)
{
    switch (op >> 11)
    {
    case 8: return (op & 0x07c0) == 0x0340 ? 2 : 0;    // MUL
    case 9: return 3;
    case 10: case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18: case 19: return 2;
    case 22: case 23:
        if ((op & 0x0600) != 0x0400) return 0;
        // fall through
    case 24: case 25: return 2 + __builtin_popcount(op & 0xff);
    default: return 0;
    }
}

unsigned arm7_extra(u32 op)
{
    switch (op >> 25 & 7)
    {
    case 0:
        if ((op & 0x90) == 0x90) return (op & 0x60) ? 2 : (op & 0x01000000) ? 4 : (op & 0x00800000) ? 3 : 2;
        return op & 0x10 ? 1 : 0;
    case 2: case 3: return 2;
    case 4: return 2 + __builtin_popcount(op & 0xffff);
    default: return 0;
    }
}

static inline bool passes(u32 f, unsigned cond)
{
    bool n = f >> 31, z = f >> 30 & 1, c = f >> 29 & 1, v = f >> 28 & 1;
    switch (cond)
    {
    case 0: return z;
    case 1: return !z;
    case 2: return c;
    case 3: return !c;
    case 4: return n;
    case 5: return !n;
    case 6: return v;
    case 7: return !v;
    case 8: return c && !z;
    case 9: return !c || z;
    case 10: return n == v;
    case 11: return n != v;
    case 12: return !z && n == v;
    case 13: return z || n != v;
    case 14: return true;
    default: return false;
    }
}

static inline u32 flags_nz(u32 f, u32 v) { return (f & 0x3fffffff) | (v & FLAG_N) | (v ? 0 : FLAG_Z); }

static inline u32 add_flags(gba_t *g, u32 a, u32 b, u32 carry)
{
    uint64_t wide = (uint64_t)a + b + carry;
    u32 v = (u32)wide;
    g->cpsr = (g->cpsr & 0x0fffffff) | (v & FLAG_N) | (v ? 0 : FLAG_Z) | (wide >> 32 ? FLAG_C : 0) |
              (~(a ^ b) & (a ^ v)) >> 31 << 28;
    return v;
}

static inline u32 read_word(gba_t *g, u32 a) { return ror(gba_r32(g, a), (a & 3) * 8); }

// Shift by a register or an immediate. Returns the value, updates *carry.
static u32 shifted(u32 v, unsigned type, unsigned n, bool immediate, u32 *carry)
{
    if (immediate && !n)
    {
        if (type == 0) return v;
        if (type == 3)
        {
            u32 r = v >> 1 | *carry << 31;
            *carry = v & 1;
            return r;
        }
        n = 32;
    }
    if (!n) return v;
    switch (type)
    {
    case 0:
        *carry = n > 32 ? 0 : n == 32 ? v & 1 : v >> (32 - n) & 1;
        return n > 31 ? 0 : v << n;
    case 1:
        *carry = n > 32 ? 0 : v >> (n - 1) & 1;
        return n > 31 ? 0 : v >> n;
    case 2:
        if (n > 31) return *carry = v >> 31, (u32)((int32_t)v >> 31);
        *carry = v >> (n - 1) & 1;
        return (u32)((int32_t)v >> n);
    default:
        v = ror(v, n);
        *carry = v >> 31;
        return v;
    }
}

// r15 holds the address of the instruction plus 4. Returns the next address.
static u32 thumb(gba_t *g, u32 op, u32 next)
{
    u32 *r = g->r, a, v, f = g->cpsr;
    unsigned d = op & 7, s = op >> 3 & 7, n = op >> 6 & 7, imm5 = op >> 6 & 31, w = op >> 8 & 7;
    switch (op >> 11)
    {
    case 0: case 1: case 2:
    {
        u32 c = f >> 29 & 1;
        v = shifted(r[s], op >> 11, imm5, true, &c);
        r[d] = v;
        g->cpsr = (flags_nz(f, v) & ~FLAG_C) | c << 29;
        break;
    }
    case 3:
        v = op & 0x400 ? n : r[n];
        r[d] = op & 0x200 ? add_flags(g, r[s], ~v, 1) : add_flags(g, r[s], v, 0);
        break;
    case 4:
        r[w] = op & 255;
        g->cpsr = flags_nz(f, r[w]);
        break;
    case 5: add_flags(g, r[w], ~(op & 255), 1); break;
    case 6: r[w] = add_flags(g, r[w], op & 255, 0); break;
    case 7: r[w] = add_flags(g, r[w], ~(op & 255), 1); break;
    case 8:
        if (op & 0x400)
        {
            d |= op >> 4 & 8;
            s = op >> 3 & 15;
            switch (op >> 8 & 3)
            {
            case 0: v = r[d] + r[s]; break;
            case 1: add_flags(g, r[d], ~r[s], 1); return next;
            case 2: v = r[s]; break;
            default:
                v = r[s];
                if (!(v & 1)) g->cpsr &= ~FLAG_T;
                return v & (v & 1 ? ~1u : ~3u);
            }
            if (d == 15) return v & ~1u;
            r[d] = v;
            break;
        }
        a = r[d];
        v = r[s];
        switch (op >> 6 & 15)
        {
        case 0: v = a & v; break;
        case 1: v = a ^ v; break;
        case 2: case 3: case 4: case 7:
        {
            static const uint8_t type[8] = {0, 0, 0, 1, 2, 0, 0, 3};
            u32 c = f >> 29 & 1;
            v = shifted(a, type[op >> 6 & 7], v & 255, false, &c);
            f = (f & ~FLAG_C) | c << 29;
            break;
        }
        case 5: r[d] = add_flags(g, a, v, f >> 29 & 1); return next;
        case 6: r[d] = add_flags(g, a, ~v, f >> 29 & 1); return next;
        case 8: g->cpsr = flags_nz(f, a & v); return next;
        case 9: r[d] = add_flags(g, 0, ~v, 1); return next;
        case 10: add_flags(g, a, ~v, 1); return next;
        case 11: add_flags(g, a, v, 0); return next;
        case 12: v = a | v; break;
        case 13: v = a * v; break;
        case 14: v = a & ~v; break;
        default: v = ~v; break;
        }
        r[d] = v;
        g->cpsr = flags_nz(f, v);
        break;
    case 9: r[w] = gba_r32(g, (r[15] & ~3u) + (op & 255) * 4); break;
    case 10: case 11:
        a = r[s] + r[n];
        switch (op >> 9 & 7)
        {
        case 0: gba_w32(g, a, r[d]); break;
        case 1: gba_w16(g, a, r[d]); break;
        case 2: gba_w8(g, a, r[d]); break;
        case 3: r[d] = (u32)(int8_t)gba_r8(g, a); break;
        case 4: r[d] = read_word(g, a); break;
        case 5: r[d] = gba_r16(g, a); break;
        case 6: r[d] = gba_r8(g, a); break;
        default: r[d] = (u32)(int16_t)gba_r16(g, a); break;
        }
        break;
    case 12: gba_w32(g, r[s] + imm5 * 4, r[d]); break;
    case 13: r[d] = read_word(g, r[s] + imm5 * 4); break;
    case 14: gba_w8(g, r[s] + imm5, r[d]); break;
    case 15: r[d] = gba_r8(g, r[s] + imm5); break;
    case 16: gba_w16(g, r[s] + imm5 * 2, r[d]); break;
    case 17: r[d] = gba_r16(g, r[s] + imm5 * 2); break;
    case 18: gba_w32(g, r[13] + (op & 255) * 4, r[w]); break;
    case 19: r[w] = read_word(g, r[13] + (op & 255) * 4); break;
    case 20: r[w] = (r[15] & ~3u) + (op & 255) * 4; break;
    case 21: r[w] = r[13] + (op & 255) * 4; break;
    case 22: case 23:
        if ((op & 0xff00) == 0xb000) r[13] += op & 0x80 ? -(op & 127) * 4 : (op & 127) * 4;
        else if ((op & 0xfe00) == 0xb400)
        {
            a = r[13] - 4 * __builtin_popcount(op & 0x1ff);
            r[13] = a;
            for (unsigned i = 0; i < 8; i++) if (op >> i & 1) gba_w32(g, a, r[i]), a += 4;
            if (op & 0x100) gba_w32(g, a, r[14]);
        }
        else if ((op & 0xfe00) == 0xbc00)
        {
            a = r[13];
            for (unsigned i = 0; i < 8; i++) if (op >> i & 1) r[i] = gba_r32(g, a), a += 4;
            r[13] = a;
            if (op & 0x100)
            {
                r[13] = a + 4;
                return gba_r32(g, a) & ~1u;
            }
        }
        break;
    case 24:
        a = r[w];
        // A base in the list is stored as it was, except after the first.
        v = a + 4 * __builtin_popcount(op & 255);
        for (unsigned i = 0, first = 1; i < 8; i++)
            if (op >> i & 1) gba_w32(g, a, i == w && !first ? v : r[i]), a += 4, first = 0;
        r[w] = v;
        break;
    case 25:
        a = r[w];
        for (unsigned i = 0; i < 8; i++) if (op >> i & 1) r[i] = gba_r32(g, a), a += 4;
        if (!(op >> w & 1)) r[w] = a;
        break;
    case 26: case 27:
        w = op >> 8 & 15;
        if (w == 15)
        {
            g->r[15] = next;
            gba_swi(g, op & 255);
            return g->r[15];
        }
        if (passes(f, w)) return r[15] + (u32)((int32_t)(op << 24) >> 23);
        break;
    case 28: return r[15] + (u32)((int32_t)(op << 21) >> 20);
    case 30: r[14] = r[15] + (u32)((int32_t)(op << 21) >> 9); break;
    case 31:
        v = r[14] + (op & 0x7ff) * 2;
        r[14] = next | 1;
        return v & ~1u;
    }
    return next;
}

static void multiply(gba_t *g, u32 op)
{
    u32 *r = g->r;
    unsigned d = op >> 16 & 15, n = op >> 12 & 15, s = op >> 8 & 15, m = op & 15;
    if (op & 0x01000000)    // SWP
    {
        u32 a = r[d], v = r[m];
        if (op & 0x00400000)
        {
            r[n] = gba_r8(g, a);
            gba_w8(g, a, v);
        }
        else
        {
            r[n] = read_word(g, a);
            gba_w32(g, a, v);
        }
        return;
    }
    if (op & 0x00800000)
    {
        uint64_t v = op & 0x00400000 ? (uint64_t)((int64_t)(int32_t)r[m] * (int32_t)r[s]) : (uint64_t)r[m] * r[s];
        if (op & 0x00200000) v += r[n] | (uint64_t)r[d] << 32;
        r[n] = (u32)v;
        r[d] = (u32)(v >> 32);
        if (op & 0x00100000) g->cpsr = (g->cpsr & 0x3fffffff) | (r[d] & FLAG_N) | (v ? 0 : FLAG_Z);
        return;
    }
    u32 v = r[m] * r[s] + (op & 0x00200000 ? r[n] : 0);
    r[d] = v;
    if (op & 0x00100000) g->cpsr = flags_nz(g->cpsr, v);
}

static u32 transfer_half(gba_t *g, u32 op, u32 next)
{
    u32 *r = g->r;
    unsigned n = op >> 16 & 15, d = op >> 12 & 15;
    u32 off = op & 0x00400000 ? (op >> 4 & 0xf0) | (op & 15) : r[op & 15];
    u32 base = r[n], a = op & 0x00800000 ? base + off : base - off, at = op & 0x01000000 ? a : base;
    if (op & 0x00100000)
    {
        u32 v = (op & 0x60) == 0x20 ? gba_r16(g, at) : (op & 0x60) == 0x40 ? (u32)(int8_t)gba_r8(g, at) :
                (u32)(int16_t)gba_r16(g, at);
        if (!(op & 0x01000000) || op & 0x00200000) r[n] = a;
        if (d == 15) return v & ~3u;
        r[d] = v;
    }
    else
    {
        if ((op & 0x60) == 0x20) gba_w16(g, at, d == 15 ? r[15] + 4 : r[d]);
        if (!(op & 0x01000000) || op & 0x00200000) r[n] = a;
    }
    return next;
}

static u32 transfer(gba_t *g, u32 op, u32 next)
{
    u32 *r = g->r;
    unsigned n = op >> 16 & 15, d = op >> 12 & 15;
    u32 off = op & 0xfff, c = g->cpsr >> 29 & 1;
    if (op & 0x02000000)
    {
        if (op & 16) return next;
        off = shifted(r[op & 15], op >> 5 & 3, op >> 7 & 31, true, &c);
    }
    u32 base = r[n], a = op & 0x00800000 ? base + off : base - off, at = op & 0x01000000 ? a : base;
    bool back = !(op & 0x01000000) || op & 0x00200000;
    if (op & 0x00100000)
    {
        u32 v = op & 0x00400000 ? gba_r8(g, at) : read_word(g, at);
        if (back) r[n] = a;
        if (d == 15) return v & ~3u;
        r[d] = v;
    }
    else
    {
        u32 v = d == 15 ? r[15] + 4 : r[d];
        if (op & 0x00400000) gba_w8(g, at, v);
        else gba_w32(g, at, v);
        if (back) r[n] = a;
    }
    return next;
}

static u32 transfer_many(gba_t *g, u32 op, u32 next)
{
    u32 *r = g->r, base = r[op >> 16 & 15];
    unsigned n = op >> 16 & 15, list = op & 0xffff, count = __builtin_popcount(list);
    u32 bytes = 4 * count;
    if (!list) list = 0x8000, bytes = 64;
    bool up = op & 0x00800000, pre = op & 0x01000000, load = op & 0x00100000;
    u32 end = up ? base + bytes : base - bytes, a = up ? base : end;
    if (pre == up) a += 4;
    u32 saved = g->cpsr;
    bool user = op & 0x00400000 && !(load && list & 0x8000);
    if (user) gba_set_cpsr(g, (saved & ~31u) | 31);
    bool back = op & 0x00200000;
    if (load)
    {
        if (back) r[n] = end;
        for (unsigned i = 0; i < 15; i++) if (list >> i & 1) r[i] = gba_r32(g, a), a += 4;
        if (list & 0x8000)
        {
            next = gba_r32(g, a);
            if (op & 0x00400000) gba_set_cpsr(g, gba_spsr(g));
            next &= g->cpsr & FLAG_T ? ~1u : ~3u;
        }
    }
    else
    {
        bool first = true;
        for (unsigned i = 0; i < 16; i++)
        {
            if (!(list >> i & 1)) continue;
            gba_w32(g, a, i == 15 ? r[15] + 4 : i == n && back && !first ? end : r[i]);
            a += 4;
            first = false;
        }
        if (back) r[n] = end;
    }
    if (user) gba_set_cpsr(g, saved);
    return next;
}

static void status(gba_t *g, u32 op)
{
    if (!(op & 0x00200000))
    {
        g->r[op >> 12 & 15] = op & 0x00400000 ? gba_spsr(g) : g->cpsr;
        return;
    }
    u32 v = op & 0x02000000 ? ror(op & 255, op >> 7 & 30) : g->r[op & 15], mask = 0;
    if (op & 0x00010000) mask |= 0xff;
    if (op & 0x00080000) mask |= 0xff000000;
    if (op & 0x00400000)
    {
        gba_set_spsr(g, (gba_spsr(g) & ~mask) | (v & mask));
        return;
    }
    if ((g->cpsr & 31) == 16) mask &= 0xff000000;
    gba_set_cpsr(g, (g->cpsr & ~mask) | (v & mask & ~(u32)FLAG_T) | (g->cpsr & FLAG_T));
}

static u32 process(gba_t *g, u32 op, u32 next)
{
    u32 *r = g->r, c = g->cpsr >> 29 & 1, b, pc = 0;
    unsigned d = op >> 12 & 15, n = op >> 16 & 15, code = op >> 21 & 15;
    if (op & 0x02000000)
    {
        unsigned turn = op >> 7 & 30;
        b = ror(op & 255, turn);
        if (turn) c = b >> 31;
    }
    else if (op & 16)
    {
        // The register is read a cycle later.
        pc = 4;
        b = shifted(r[op & 15] + ((op & 15) == 15 ? 4 : 0), op >> 5 & 3, r[op >> 8 & 15] & 255, false, &c);
    }
    else b = shifted(r[op & 15], op >> 5 & 3, op >> 7 & 31, true, &c);
    u32 a = r[n] + (n == 15 ? pc : 0), old = g->cpsr, v;
    switch (code)
    {
    case 0: case 8: v = a & b; break;
    case 1: case 9: v = a ^ b; break;
    case 2: case 10: v = add_flags(g, a, ~b, 1); break;
    case 3: v = add_flags(g, b, ~a, 1); break;
    case 4: case 11: v = add_flags(g, a, b, 0); break;
    case 5: v = add_flags(g, a, b, old >> 29 & 1); break;
    case 6: v = add_flags(g, a, ~b, old >> 29 & 1); break;
    case 7: v = add_flags(g, b, ~a, old >> 29 & 1); break;
    case 12: v = a | b; break;
    case 13: v = b; break;
    case 14: v = a & ~b; break;
    default: v = ~b; break;
    }
    if (!(op & 0x00100000)) g->cpsr = old;
    else if ((0xf303u >> code) & 1) g->cpsr = (flags_nz(old, v) & ~FLAG_C) | c << 29;
    if (code >= 8 && code < 12) return next;
    if (d != 15)
    {
        r[d] = v;
        return next;
    }
    if (op & 0x00100000) gba_set_cpsr(g, gba_spsr(g));
    return v & (g->cpsr & FLAG_T ? ~1u : ~3u);
}

static u32 arm(gba_t *g, u32 op, u32 next)
{
    if (op >> 28 != 14 && !passes(g->cpsr, op >> 28)) return next;
    switch (op >> 25 & 7)
    {
    case 0:
        if ((op & 0x90) == 0x90)
        {
            if (op & 0x60) return transfer_half(g, op, next);
            multiply(g, op);
            return next;
        }
        if ((op & 0x0ffffff0) == 0x012fff10)
        {
            u32 v = g->r[op & 15];
            if (v & 1) g->cpsr |= FLAG_T;
            return v & (v & 1 ? ~1u : ~3u);
        }
        // fall through
    case 1:
        if ((op & 0x01900000) == 0x01000000)
        {
            status(g, op);
            return next;
        }
        return process(g, op, next);
    case 2: case 3: return transfer(g, op, next);
    case 4: return transfer_many(g, op, next);
    case 5:
        if (op & 0x01000000) g->r[14] = next;
        return g->r[15] + (u32)((int32_t)(op << 8) >> 6);
    case 7:
        if (op & 0x01000000)
        {
            g->r[15] = next;
            gba_swi(g, op >> 16 & 255);
            return g->r[15];
        }
    }
    return next;
}

void arm7_run(gba_t *g, u32 stop, int limit)
{
    u32 pc = g->r[15];
    while (g->cycles > 0 && limit-- > 0)
    {
        uintptr_t code = pc < 0x10000000 ? g->page[pc >> PAGE_BITS].read : 0;
        bool t = g->cpsr & FLAG_T;
        if (!code || (pc == g->hook && t && !g->pass))
        {
            g->r[15] = pc;
            gba_special(g);
            pc = g->r[15];
            continue;
        }
        g->pass = false;
        const uint8_t *cost = g->cost[pc >> 24];
        u32 next;
        if (t)
        {
            u32 op = *(const uint16_t *)(code + pc);
            g->r[15] = pc + 4;
            next = thumb(g, op, pc + 2);
            g->cycles -= cost[1] + thumb_extra(op) + (next != pc + 2 ? 2 * cost[1] : 0);
        }
        else
        {
            u32 op = *(const uint32_t *)(code + pc);
            g->r[15] = pc + 8;
            next = arm(g, op, pc + 4);
            g->cycles -= cost[0] + (op >> 28 == 14 ? arm7_extra(op) : 0) + (next != pc + 4 ? 2 * cost[0] : 0);
        }
        pc = next;
        if (pc == stop) break;
    }
    g->r[15] = pc;
}
