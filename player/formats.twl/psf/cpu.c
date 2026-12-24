// R3000A interpreter: the reference for the translator, and its helper for
// everything rare. Loads take effect at once: no known program needs the delay.
#include "psx.h"

typedef uint32_t u32;
typedef int32_t s32;

#define RS (w >> 21 & 31)
#define RT (w >> 16 & 31)
#define RD (w >> 11 & 31)
#define SA (w >> 6 & 31)
#define IMM ((s32)(int16_t)w)
#define UIMM (w & 0xffff)

static void log_load(psx_log_t *l, u32 a)
{
    if (l->loads < sizeof(l->load) / 4) l->load[l->loads++] = a;
    else l->odd = true;
}

static void log_store(psx_t *p, u32 a)
{
    psx_log_t *l = p->log;
    a &= ~3u;
    for (unsigned i = 0; i < l->stores; i++) if (l->store[i] == a) return;
    if (l->stores == sizeof(l->store) / 4 || (a & 0x1fffffff) >= 0x1f801000) { l->odd = true; return; }
    l->store[l->stores] = a;
    l->before[l->stores++] = psx_read(p, a, 4);
}

static inline u32 load(psx_t *p, u32 a, unsigned size)
{
    if (__builtin_expect(p->log != NULL, 0)) log_load(p->log, a);
    p->cycles -= 2;
    return psx_read(p, a, size);
}

static inline void store(psx_t *p, u32 a, u32 v, unsigned size)
{
    if (__builtin_expect(p->sr >> 16 & 1, 0)) return;       // The cache is isolated
    if (__builtin_expect(p->log != NULL, 0)) log_store(p, a);
    psx_write(p, a, v, size);
}

static void divide(psx_t *p, u32 a, u32 b, bool is_signed)
{
    if (!b)
    {
        p->r[R_LO] = is_signed && (s32)a < 0 ? 1 : ~0u;
        p->r[R_HI] = a;
    }
    else if (!is_signed)
    {
        p->r[R_LO] = a / b;
        p->r[R_HI] = a % b;
    }
    else if (a == 0x80000000 && b == ~0u)
    {
        p->r[R_LO] = a;
        p->r[R_HI] = 0;
    }
    else
    {
        p->r[R_LO] = (u32)((s32)a / (s32)b);
        p->r[R_HI] = (u32)((s32)a % (s32)b);
    }
}

// One instruction that does not jump. Unknown ones do nothing.
static void plain(psx_t *p, u32 w)
{
    u32 *r = p->r, a = r[RS], b = r[RT], v;
    unsigned to = RT;
    switch (w >> 26)
    {
    case 0x00:
        to = RD;
        switch (w & 63)
        {
        case 0x00: v = b << SA; break;
        case 0x02: v = b >> SA; break;
        case 0x03: v = (u32)((s32)b >> SA); break;
        case 0x04: v = b << (a & 31); break;
        case 0x06: v = b >> (a & 31); break;
        case 0x07: v = (u32)((s32)b >> (a & 31)); break;
        case 0x10: v = r[R_HI]; break;
        case 0x11: r[R_HI] = a; return;
        case 0x12: v = r[R_LO]; break;
        case 0x13: r[R_LO] = a; return;
        case 0x18: { int64_t m = (int64_t)(s32)a * (s32)b; r[R_LO] = (u32)m; r[R_HI] = (u32)((uint64_t)m >> 32); p->cycles -= 6; return; }
        case 0x19: { uint64_t m = (uint64_t)a * b; r[R_LO] = (u32)m; r[R_HI] = (u32)(m >> 32); p->cycles -= 6; return; }
        case 0x1a: divide(p, a, b, true); p->cycles -= 35; return;
        case 0x1b: divide(p, a, b, false); p->cycles -= 35; return;
        case 0x20: case 0x21: v = a + b; break;
        case 0x22: case 0x23: v = a - b; break;
        case 0x24: v = a & b; break;
        case 0x25: v = a | b; break;
        case 0x26: v = a ^ b; break;
        case 0x27: v = ~(a | b); break;
        case 0x2a: v = (s32)a < (s32)b; break;
        case 0x2b: v = a < b; break;
        default: return;
        }
        break;
    case 0x08: case 0x09: v = a + IMM; break;
    case 0x0a: v = (s32)a < IMM; break;
    case 0x0b: v = a < (u32)IMM; break;
    case 0x0c: v = a & UIMM; break;
    case 0x0d: v = a | UIMM; break;
    case 0x0e: v = a ^ UIMM; break;
    case 0x0f: v = UIMM << 16; break;
    case 0x10:                                              // Coprocessor 0
        if (RS == 0) v = RD == 12 ? p->sr : RD == 13 ? (p->cause & ~0x400u) | (p->i_stat & p->i_mask ? 0x400 : 0) :
                         RD == 14 ? p->epc : RD == 15 ? 2 : 0;
        else
        {
            p->dirty++;
            if (RS == 4 && RD == 12) p->sr = b;
            else if (RS == 4 && RD == 13) p->cause = (p->cause & ~0x300u) | (b & 0x300);
            else if (RS == 4 && RD == 14) p->epc = b;
            else if (RS == 16 && (w & 63) == 16) p->sr = (p->sr & ~15u) | (p->sr >> 2 & 15);        // rfe
            psx_yield(p);
            return;
        }
        break;
    case 0x12:                                              // The geometry unit is not here
        if (RS & 0x10 || RS >= 4) return;
        v = 0;
        break;
    case 0x20: v = (u32)(int8_t)load(p, a + IMM, 1); break;
    case 0x21: v = (u32)(int16_t)load(p, a + IMM, 2); break;
    case 0x23: v = load(p, a + IMM, 4); break;
    case 0x24: v = load(p, a + IMM, 1); break;
    case 0x25: v = load(p, a + IMM, 2); break;
    case 0x22:
    {
        u32 at = a + IMM, x = load(p, at & ~3u, 4), n = (~at & 3) * 8;
        v = n ? x << n | (b & ((1u << n) - 1)) : x;
        break;
    }
    case 0x26:
    {
        u32 at = a + IMM, x = load(p, at & ~3u, 4), n = (at & 3) * 8;
        v = n ? x >> n | (b & ~(~0u >> n)) : x;
        break;
    }
    case 0x28: store(p, a + IMM, b, 1); return;
    case 0x29: store(p, a + IMM, b, 2); return;
    case 0x2b: store(p, a + IMM, b, 4); return;
    case 0x2a:
    {
        u32 at = a + IMM, n = (~at & 3) * 8, x = psx_read(p, at & ~3u, 4);
        store(p, at & ~3u, n ? b >> n | (x & ~(~0u >> n)) : b, 4);
        return;
    }
    case 0x2e:
    {
        u32 at = a + IMM, n = (at & 3) * 8, x = psx_read(p, at & ~3u, 4);
        store(p, at & ~3u, n ? b << n | (x & ((1u << n) - 1)) : b, 4);
        return;
    }
    default: return;
    }
    if (to) r[to] = v;
}

static inline bool fetch(psx_t *p, u32 a, u32 *w)
{
    u32 o = a << 3;
    if (__builtin_expect(o >= PSX_RAM * 8u, 0))
    {
        if ((a & 0x1fffffff) >= 0x800000) return false;
        o = (a & (PSX_RAM - 1)) << 3;
    }
    *w = *(const u32 *)(p->ram + (o >> 3 & ~3u));
    return true;
}

void r3000_run(psx_t *p, u32 until, int most)
{
    u32 *r = p->r;
    do
    {
        u32 w, pc = p->pc, to, next;
        if (!fetch(p, pc, &w))
        {
            p->dead = true;             // Nothing there to run
            psx_yield(p);
            return;
        }
        p->cycles--;
        bool take;
        switch (w >> 26)
        {
        case 0x00:
            switch (w & 63)
            {
            case 0x08: to = r[RS]; take = true; break;
            case 0x09: to = r[RS]; if (RD) r[RD] = pc + 8; take = true; break;
            case 0x0c: psx_exception(p, 8); continue;
            case 0x0d: psx_exception(p, 9); continue;
            default: goto simple;
            }
            break;
        case 0x01:
            take = (s32)r[RS] < 0;
            if (w >> 16 & 1) take = !take;
            if ((w >> 17 & 15) == 8) r[31] = pc + 8;
            to = pc + 4 + (u32)(IMM * 4);
            break;
        case 0x02: case 0x03:
            if (w >> 26 == 3) r[31] = pc + 8;
            to = ((pc + 4) & 0xf0000000) | (w & 0x3ffffff) << 2;
            take = true;
            break;
        case 0x04: take = r[RS] == r[RT]; to = pc + 4 + (u32)(IMM * 4); break;
        case 0x05: take = r[RS] != r[RT]; to = pc + 4 + (u32)(IMM * 4); break;
        case 0x06: take = (s32)r[RS] <= 0; to = pc + 4 + (u32)(IMM * 4); break;
        case 0x07: take = (s32)r[RS] > 0; to = pc + 4 + (u32)(IMM * 4); break;
        case 0x1f:
            if ((pc & 0x1fffffff) < KERNEL_END && kernel_trap(p, w & 0x3ffffff)) continue;
            p->dead = true;
            psx_yield(p);
            return;
        default:
        simple:
            p->pc = pc + 4;
            plain(p, w);
            continue;
        }
        // The next instruction still runs. A jump there does nothing.
        if (fetch(p, pc + 4, &next))
        {
            p->cycles--;
            plain(p, next);
        }
        p->pc = take ? to & ~3u : pc + 8;
    } while (p->cycles > 0 && --most > 0 && p->pc != until);
}
