#include <string.h>
#include "phys_rings.h"

// Two dimensions are enough for the water: the tank is thin. It is kept as
// its curl; the flow follows from that and cannot leave or appear anywhere.
// A jet is a pair of opposite curls beside the nozzle; its fast middle is
// narrower than the net and is added to it.

enum { HZ = 80, ASLEEP = 60 };          // every ring moves 80 times a second; still for so many of them, it sleeps
const fx peg_at[PEGS_N][3] = {{FX(-1.22), FX(1.75), FX(-.02)}, {FX(.02), FX(2.55), FX(-.02)}, {FX(1.24), FX(1.75), FX(-.02)}};

static inline fx mul(fx a, fx b) { return (fx)(((int64_t)a * b) >> 16); }
static inline fx clamp(fx v, fx a, fx b) { return v < a ? a : v > b ? b : v; }
static inline fx size_of(fx v) { return v < 0 ? -v : v; }
static fx rnd(tank_t *t) { t->seed = t->seed * 1664525u + 1013904223u; return (fx)(t->seed >> 15) - 65536; }     // -1..1

static fx length(fx x, fx y, fx z)      // within 5 %
{
    x = size_of(x); y = size_of(y); z = size_of(z);
    fx s;
    if (x < y) { s = x; x = y; y = s; }
    if (y < z) { s = y; y = z; z = s; }
    if (x < y) { s = x; x = y; y = s; }
    const fx a = x + (y >> 2) + (z >> 2), b = x - (x >> 3) + (y >> 1) + (z >> 2);
    return a > b ? a : b;
}

static fx across(const fx n[3], int k)  // sqrt(1 - n[k] * n[k]) of a unit vector, within 4 %
{
    fx a = size_of(n[k == 0 ? 1 : 0]), b = size_of(n[k == 2 ? 1 : 2]);
    if (a < b) { const fx s = a; a = b; b = s; }
    const fx s = a - (a >> 3) + (b >> 1);
    return s > a ? s : a;
}
static fx root(fx d2)                   // of less than 2 cm2, within 0.0001; 64-bit divisions and roots cost too much here
{
    uint32_t v = (uint32_t)d2 << 14, r = 0;
    for (uint32_t b = 1u << 30; b; b >>= 2)
    {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
    }
    return (fx)(r << 1);
}

static void hit(tank_t *t, int what, int which, fx x, fx hard)
{
    if (t->hits < TANK_HITS) t->hit[t->hits++] = (tank_hit_t){(uint8_t)what, (uint8_t)which, (int8_t)clamp(x / 1966, -100, 100), hard};
}

void tank_reset(tank_t *t, uint32_t seed)
{
    memset(t, 0, sizeof(*t));
    t->seed = seed | 1;
    for (int i = 0; i < RINGS_N; i++)
    {
        ring_t *r = &t->ring[i];
        static const fx x[RINGS_N] = {FX(-2.4), FX(-2.1), FX(-.6), FX(-2.3), FX(.62), FX(2.2), FX(2.4), FX(2.1)};
        r->p[0] = x[i];
        r->p[1] = FX(.2) + i * FX(.2);
        r->p[2] = (i % 3 - 1) * FX(.12);
        r->n[1] = 65536;
        r->peg = -1;
    }
    t->awake = (1u << RINGS_N) - 1;
    t->air[1] = FX(TANK_Y);
    t->calm[1] = FX(-970);
    t->down[1] = FX(-23.7);
}

void tank_hang(tank_t *t, int i, int peg)
{
    ring_t *r = &t->ring[i];
    const int below = tank_hanging(t, peg);
    memset(r, 0, sizeof(*r));
    r->n[1] = 65536;
    r->p[0] = peg_at[peg][0] + FX(.05);
    r->p[1] = FX(PEG_FOOT + RING_T + .01) + below * FX(2 * RING_T + .01);
    r->p[2] = peg_at[peg][2];
    r->peg = peg;
    r->side = (uint8_t)(1 << peg);
}

int tank_hanging(const tank_t *t, int peg)
{
    int n = 0;
    for (int i = 0; i < RINGS_N; i++) n += t->ring[i].peg >= 0 && (peg < 0 || t->ring[i].peg == peg);
    return n;
}

fx tank_swirl(const tank_t *t)
{
    int64_t s = 0;
    for (int j = 1; j < NODES - 1; j++) for (int i = 1; i < NODES - 1; i++) s += size_of(t->u[j][i]) + size_of(t->v[j][i]);
    return (fx)(s / ((NODES - 2) * (NODES - 2)));
}

// ---------------------------------------------------------------------------
// The water: 20 rounds a second, each in twelve steps

static void bend(fx p, fx w[4])         // weights (4096 = 1) of a curve through four points: straight lines would smear the swirl out within a second
{
    const fx p2 = mul(p, p), p3 = mul(p2, p);
    w[0] = (p2 - ((p + p3) >> 1)) >> 4;
    w[1] = (65536 + ((3 * p3 - 5 * p2) >> 1)) >> 4;
    w[2] = (((p - 3 * p3) >> 1) + 2 * p2) >> 4;
    w[3] = 4096 - w[0] - w[1] - w[2];
}

static void water_carry(tank_t *t, int from, int to)        // the curl travels with the flow
{
    const int m = NODES - 1;
    for (int j = from; j < to; j++)
        for (int i = 1; i < m; i++)
        {
            // half a centimetre from node to node, 1/20 s
            const fx x = clamp((i << 16) - t->u[j][i] / 10, 0, (m << 16) - 1), y = clamp((j << 16) - t->v[j][i] / 10, 0, (m << 16) - 1);
            const int a = x >> 16, b = y >> 16, a0 = a ? a - 1 : 0, a3 = a + 2 > m ? m : a + 2;
            const fx *near_ = &t->curl[b][a];
            if (size_of(near_[0]) + size_of(near_[1]) + size_of(near_[NODES]) + size_of(near_[NODES + 1]) < FX(.02)) { t->next[j][i] = 0; continue; }
            fx wx[4], wy[4];
            bend(x & 65535, wx);
            bend(y & 65535, wy);
            // In 1/256 times 1/4096: a turn of 300 still fits into 32 bits.
            fx o = 0;
            for (int k = 0; k < 4; k++)
            {
                const int row = b + k - 1;
                const fx *c = t->curl[row < 0 ? 0 : row > m ? m : row];
                const fx r = (c[a0] >> 8) * wx[0] + (c[a] >> 8) * wx[1] + (c[a + 1] >> 8) * wx[2] + (c[a3] >> 8) * wx[3];
                o += (r >> 12) * wy[k];
            }
            o = (o >> 4) + 256;                         // what the shifts have cut off
            // The walls take a little of it, and more of what turns fast.
            o -= (o >> 6) + (o >> 7) + mul(o, size_of(o) * 3 >> 13);
            if (size_of(o) < FX(.03)) o = 0;
            t->next[j][i] = o;
        }
}

static bool water_sleeps(tank_t *t, fx spin)            // nothing pushes it harder than what water_carry() drops
{
    if (!t->quiet || size_of(t->jet[0]) + size_of(t->jet[1]) > FX(.02) || size_of(t->spun - spin) > FX(.01) || t->stir > FX(1.5)) return false;
    t->jet[0] = t->jet[1] = 0;
    t->spun = spin;
    if (t->quiet < 255) t->quiet++;
    return true;
}

static void water_push(tank_t *t, fx spin)
{
    // Nozzles at x = -2 and 2. What presses the water up in one column turns it on both sides of it.
    for (int k = 0; k < 2; k++)
    {
        const int i = k ? 10 : 2;
        const fx f = clamp(t->jet[k], FX(-30), FX(260));
        t->jet[k] = 0;
        if (!f) continue;
        for (int j = 1; j <= 5; j++)
        {
            const fx s = f - (f * (j - 1) >> 3);
            t->next[j][i - 1] += s;
            t->next[j][i + 1] -= s;
        }
    }
    // The case turns, the water stays behind; shaken, the air tears it about.
    const fx left = clamp((t->spun - spin) * 2, FX(-6), FX(6)), rough = t->stir > FX(1.5) ? t->stir - FX(1.5) : 0;
    t->spun = spin;
    t->curled = false;
    for (int j = 1; j < NODES - 1; j++)
        for (int i = 1; i < NODES - 1; i++)
        {
            fx s = t->next[j][i] + left;
            if (rough) s += mul(rnd(t), rough * 2);
            t->curl[j][i] = clamp(s, FX(-300), FX(300));
            if (size_of(s) > FX(.5)) t->curled = true;
        }
    t->quiet = 0;
}

static void water_settle(tank_t *t)     // from the curl to the flow; the last one is a good first guess
{
    for (int j = 1; j < NODES - 1; j++)
    {
        fx *f = t->flow[j];
        const fx *c = t->curl[j];
        for (int i = 1; i < NODES - 1; i++)
        {
            const fx e = ((f[i - 1] + f[i + 1] + f[i - NODES] + f[i + NODES] + (c[i] >> 2)) >> 2) - f[i];
            f[i] += e + (e >> 1);
        }
    }
}

static void water_speed(tank_t *t)
{
    const int m = NODES - 1;
    if (!t->curled)
    {
        // Slower than 2 mm/s everywhere (rounding would keep it at one forever): it stands still, and nothing is worked out until it is pushed.
        fx most = 0;
        for (int j = 1; j < m; j++) for (int i = 1; i < m; i++) if (size_of(t->flow[j][i]) > most) most = size_of(t->flow[j][i]);
        if (most < FX(.1))
        {
            memset(t->curl, 0, sizeof(t->curl));
            memset(t->next, 0, sizeof(t->next));
            memset(t->flow, 0, sizeof(t->flow));
            t->quiet = 1;
        }
    }
    for (int j = 1; j < m; j++)
        for (int i = 1; i < m; i++)
        {
            t->u[j][i] = clamp(t->flow[j + 1][i] - t->flow[j - 1][i], FX(-90), FX(90));
            t->v[j][i] = clamp(t->flow[j][i - 1] - t->flow[j][i + 1], FX(-90), FX(90));
        }
    for (int i = 1; i < m; i++)         // along the walls
    {
        t->u[0][i] = t->u[1][i] / 2;
        t->u[m][i] = t->u[m - 1][i] / 2;
        t->v[i][0] = t->v[i][1] / 2;
        t->v[i][m] = t->v[i][m - 1] / 2;
    }
}

static void water_at(const tank_t *t, fx x, fx y, fx *u, fx *v, fx *turn)
{
    x = clamp((x + FX(TANK_X)) * 2, 0, ((NODES - 1) << 16) - 1);
    y = clamp(y * 2, 0, ((NODES - 1) << 16) - 1);
    const int a = x >> 16, b = y >> 16;
    const fx p = x & 65535, q = y & 65535;
    const fx *c = &t->u[b][a], *d = &t->v[b][a];
    fx s0 = c[0] + mul(c[1] - c[0], p), s1 = c[NODES] + mul(c[NODES + 1] - c[NODES], p);
    *u = s0 + mul(s1 - s0, q);
    s0 = d[0] + mul(d[1] - d[0], p);
    s1 = d[NODES] + mul(d[NODES + 1] - d[NODES], p);
    *v = s0 + mul(s1 - s0, q);
    if (turn) *turn = t->curl[b][a] / 2;
}

static fx core_at(const tank_t *t, fx x, fx y)      // the middle of a jet: wider and slower on its way up, 16 cm in a second; the nozzles lean inwards
{
    const int k = x > 0;
    const fx dx = size_of(size_of(x) - FX(2) + y / 7), wide = FX(.36) + y / 6;
    if (dx >= wide) return 0;
    const int late = clamp(y / FX(6.0 / 24), 0, 24);
    const fx s = t->core[k][(t->turn / 4 - late) & 31];
    if (size_of(s) < 256) return 0;
    const fx q = (dx << 12) / (wide >> 4), slow = (fx)((1u << 31) / (uint32_t)(65536 + y * 3 / 8) << 1);
    return mul(mul(s, slow), 65536 - mul(q, q));
}

// ---------------------------------------------------------------------------
// The rings

static void lean(ring_t *r, int k, fx by)       // pressed against a wall across axis k: the rim gives way until it lies flat
{
    const int a = (k + 1) % 3, b = (k + 2) % 3;
    fx m = r->n[k];                             // and it does not stand on its edge for long
    if (size_of(m) < FX(.12)) m = m < 0 ? FX(-.12) : FX(.12);
    const fx f = mul(by * 4, m);
    r->w[a] += mul(f, r->n[b]);
    r->w[b] -= mul(f, r->n[a]);
}

static void ring_walls(tank_t *t, ring_t *r, int i)
{
    static const fx lo[3] = {FX(-TANK_X), 0, FX(-TANK_Z)}, hi[3] = {FX(TANK_X), FX(TANK_Y), FX(TANK_Z)};
    for (int k = 0; k < 3; k++)
    {
        const fx e = mul(across(r->n, k), FX(RING_R)) + FX(RING_T), a = lo[k] + e + (k == 1 && r->peg >= 0 ? FX(PEG_FOOT) : 0), b = hi[k] - e;
        fx s = 0;
        if (r->p[k] < a) { r->p[k] = a; s = -r->v[k]; }
        else if (r->p[k] > b) { r->p[k] = b; s = r->v[k]; }
        else continue;
        if (s <= 0) continue;
        if (s > FX(2.2)) hit(t, k == 1 && r->p[1] < FX(1) ? HIT_FLOOR : HIT_WALL, i, r->p[0], s);
        r->v[k] = r->p[k] == a ? s >> 2 : -(s >> 2);
        lean(r, k, s + (s >> 2));
        // Two wet plastics rub: a quarter of what presses them together.
        const fx rub = s >> 2;
        for (int q = 0; q < 3; q++) { if (q != k) r->v[q] -= clamp(r->v[q], -rub, rub); r->w[q] -= clamp(r->w[q], -rub >> 3, rub >> 3) + (r->w[q] >> 6); }
    }
}

static void ring_pegs(tank_t *t, ring_t *r, int i)
{
    for (int j = 0; j < PEGS_N; j++)
    {
        const fx dx = peg_at[j][0] - r->p[0], dz = peg_at[j][2] - r->p[2], dy = peg_at[j][1] - r->p[1];
        const uint8_t bit = (uint8_t)(1 << j);
        if (r->peg != j && (size_of(dx) > FX(.8) || dy < FX(-.8)))
        {
            r->side |= bit << 4;                        // which side it is on is found out when it comes near
            continue;
        }
        // The tip against the disc inside the ring: passing through it is what hangs a ring on, or takes it off.
        const fx s = mul(dx, r->n[0]) + mul(dy, r->n[1]) + mul(dz, r->n[2]);
        const fx d2 = mul(dx, dx) + mul(dy, dy) + mul(dz, dz), in2 = d2 - mul(s, s);
        const bool over = s > 0;
        if (r->side & bit << 4) r->side = (uint8_t)((r->side & ~(bit << 4 | bit)) | (over ? bit : 0));
        const bool was = r->side & bit;
        const fx hole = FX(RING_R - RING_T);
        if (over != was)
        {
            r->side ^= bit;
            if (r->peg == j) { r->peg = -1; hit(t, HIT_OFF, i, r->p[0], length(r->v[0], r->v[1], r->v[2])); }
            else if (r->peg < 0 && in2 < mul(hole, hole)) { r->peg = j; hit(t, HIT_ON, i, r->p[0], length(r->v[0], r->v[1], r->v[2])); }
        }
        if (r->peg == j && (dy < FX(-.3) || size_of(dx) > FX(.6) || size_of(dz) > FX(.6))) { r->peg = -1; hit(t, HIT_OFF, i, r->p[0], FX(3)); }
        if (r->peg == j)
        {
            // It hangs: the shaft stays inside the hole, and it cannot stand on edge.
            const fx up = r->n[1] < 0 ? -r->n[1] : r->n[1], sg = r->n[1] < 0 ? -1 : 1;
            if (up < FX(.72) && dy > 0)
            {
                const fx by = (FX(.72) - up) >> 1;
                r->n[1] += sg * by;
                r->w[0] -= mul(r->n[2] * sg, by * 24);
                r->w[2] += mul(r->n[0] * sg, by * 24);
                for (int k = 0; k < 3; k++) r->w[k] -= r->w[k] >> 3;
            }
            const fx flat = mul(dx, r->n[0]) + mul(dz, r->n[2]), rise = flat + (flat >> 1);     // where the shaft meets the plane of the ring
            const fx e2 = mul(dx, dx) + mul(dz, dz) + mul(rise, rise), room = FX(RING_R - RING_T - PEG_T), room2 = mul(room, room);
            if (e2 > room2 && dy > FX(-.1))
            {
                fx k = mul(e2 - room2, FX(.5 / ((RING_R - RING_T - PEG_T) * (RING_R - RING_T - PEG_T))));
                k = clamp(k, 0, FX(.6));
                r->p[0] += mul(dx, k);
                r->p[2] += mul(dz, k);
                const fx out = -(mul(r->v[0], dx) + mul(r->v[2], dz));      // about speed times 0.26 cm
                if (out > 0)
                {
                    if (out > FX(.55)) hit(t, HIT_PEG, i, r->p[0], out * 4);
                    r->v[0] += mul(out * 18, dx);
                    r->v[2] += mul(out * 18, dz);
                }
                r->v[1] -= r->v[1] >> 6;
            }
            continue;
        }
        if (dy < FX(-RING_T)) continue;                 // above the tip
        const fx level = size_of(r->n[1]);
        if (in2 < FX(.32) && size_of(s) < FX(RING_T + .05) && size_of(dy) < FX(.5))
        {
            // The tube lies on the round tip: it tips over and slides, into the hole when that is nearer.
            if (in2 < FX(.05)) continue;
            const fx sg = s > 0 ? -1 : 1, deep = FX(RING_T + .05) - size_of(s);
            for (int k = 0; k < 3; k++) r->p[k] += sg * mul(r->n[k], deep >> 1);
            const fx vn = (mul(r->v[0], r->n[0]) + mul(r->v[1], r->n[1]) + mul(r->v[2], r->n[2])) * sg;
            if (vn < 0)
            {
                if (vn < FX(-2)) hit(t, HIT_PEG, i, r->p[0], -vn);
                const fx b = -(vn + (vn >> 2));
                for (int k = 0; k < 3; k++) r->v[k] += sg * mul(r->n[k], b);
                // arm x push
                const fx f[3] = {sg * mul(r->n[0], b * 5), sg * mul(r->n[1], b * 5), sg * mul(r->n[2], b * 5)};
                r->w[0] += mul(dy, f[2]) - mul(dz, f[1]);
                r->w[1] += mul(dz, f[0]) - mul(dx, f[2]);
                r->w[2] += mul(dx, f[1]) - mul(dy, f[0]);
            }
            const fx in = in2 < FX(RING_R * RING_R * 1.1) ? FX(.8) : -FX(.8);
            r->v[0] += mul(dx, in);
            r->v[2] += mul(dz, in);
        }
        else if (dy > 0)
        {
            // Beside the shaft: pushed off, flat rings by their rim, upright ones by their face.
            const fx reach = level > FX(.5) ? FX(RING_R + RING_T + PEG_T) : FX(RING_T + PEG_T);
            fx gap, way[2];
            if (level > FX(.5))
            {
                const fx h2 = mul(dx, dx) + mul(dz, dz);
                if (h2 >= mul(reach, reach) || h2 < 64) continue;
                const fx h = root(h2);
                way[0] = -(dx * 8192 / (h >> 3));
                way[1] = -(dz * 8192 / (h >> 3));
                gap = reach - h;
            }
            else
            {
                const fx f = mul(dx, r->n[0]) + mul(dz, r->n[2]), along = mul(dx, r->n[2]) - mul(dz, r->n[0]);
                if (size_of(f) >= reach || size_of(along) > FX(RING_R)) continue;
                way[0] = f > 0 ? -r->n[0] : r->n[0];
                way[1] = f > 0 ? -r->n[2] : r->n[2];
                gap = reach - size_of(f);
            }
            gap = clamp(gap, 0, FX(.12));
            r->p[0] += mul(way[0], gap);
            r->p[2] += mul(way[1], gap);
            const fx vn = mul(r->v[0], way[0]) + mul(r->v[2], way[1]);
            if (vn < 0)
            {
                if (vn < FX(-2.2)) hit(t, HIT_PEG, i, r->p[0], -vn);
                const fx b = -(vn + (vn >> 2));
                r->v[0] += mul(way[0], b);
                r->v[2] += mul(way[1], b);
                r->w[2] += mul(rnd(t), b);
            }
        }
    }
}

static void ring_move(tank_t *t, int i)
{
    ring_t own = t->ring[i], *const r = &own;           // on the stack: that is the fast memory
    const fx p0[3] = {r->p[0], r->p[1], r->p[2]};
    fx u, v, turn, rel[3];
    if (t->quiet > 12) u = v = turn = 0;                // and nothing left the nozzles for half a second
    else
    {
        water_at(t, r->p[0], r->p[1], &u, &v, &turn);
        v = clamp(v + core_at(t, r->p[0], r->p[1]), FX(-90), FX(90));
    }
    if (r->rest >= ASLEEP)
    {
        // Asleep until the water, the hand or another ring moves it.
        if (size_of(u) + size_of(v) + size_of(t->slosh[0]) + size_of(t->slosh[1]) < FX(.9) &&
            size_of(t->down[0] - t->lay[0]) + size_of(t->down[1] - t->lay[1]) + size_of(t->down[2] - t->lay[2]) < FX(2.5)) return;
        r->rest = 0;
    }
    if (r->peg >= 0) { u /= 4; v = clamp(v / 4, FX(-4), FX(2)); }       // in the lee of its peg; it sinks faster than that, so only the hand gets it off
    // Lying on the floor it feels little of what passes above.
    if (r->p[1] < FX(.35)) { const fx k = FX(.45) + r->p[1] + (r->p[1] >> 1); u = mul(u, k); }
    rel[0] = r->v[0] - u - t->slosh[0];
    rel[1] = r->v[1] - v - t->slosh[1];
    rel[2] = r->v[2];
    const fx fast = length(rel[0], rel[1], rel[2]);
    // Drag grows with the square of the speed: broadside 2.15 of it, edge on 0.9, per centimetre.
    const fx d = mul(rel[0], r->n[0]) + mul(rel[1], r->n[1]) + mul(rel[2], r->n[2]);
    const fx a = clamp(mul(fast, FX(.9 / HZ)) + FX(.4 / HZ), 0, FX(1.9)), b = clamp(mul(fast, FX(2.15 / HZ)) + FX(.4 / HZ), 0, FX(1.9));
    const fx ka = (a << 14) / ((65536 + a) >> 2), kb = (b << 14) / ((65536 + b) >> 2);
    for (int k = 0; k < 3; k++)
    {
        const fx across_ = mul(r->n[k], d);
        r->v[k] -= mul(rel[k] - across_, ka) + mul(across_, kb);
        r->v[k] += t->down[k] / HZ;
        r->v[k] = clamp(r->v[k], FX(-50), FX(50));
    }
    // It turns its broad side to the flow, overshoots, and so flutters down.
    const fx m = mul(d, FX(2.3 / HZ));
    r->w[0] += mul(mul(r->n[1], rel[2]) - mul(r->n[2], rel[1]), m);
    r->w[1] += mul(mul(r->n[2], rel[0]) - mul(r->n[0], rel[2]), m);
    r->w[2] += mul(mul(r->n[0], rel[1]) - mul(r->n[1], rel[0]), m);
    const fx spin = length(r->w[0], r->w[1], r->w[2]), wake = fast > FX(3) ? FX(1.5 / HZ) : mul(fast, FX(.5 / HZ));
    const fx slow = clamp(mul(spin, FX(.95 / HZ)) + FX(.25 / HZ) - wake, FX(-.02), FX(.5));
    r->w[2] += (turn - r->w[2]) >> 6;
    for (int k = 0; k < 3; k++) { r->w[k] -= mul(r->w[k], slow); r->w[k] = clamp(r->w[k], FX(-22), FX(22)); }
    const fx x = r->n[0], y = r->n[1], z = r->n[2], wx = r->w[0] / HZ, wy = r->w[1] / HZ, wz = r->w[2] / HZ;
    r->n[0] = x + mul(wy, z) - mul(wz, y);
    r->n[1] = y + mul(wz, x) - mul(wx, z);
    r->n[2] = z + mul(wx, y) - mul(wy, x);
    for (int k = 0; k < 3; k++) r->p[k] += r->v[k] / HZ;
    ring_pegs(t, r, i);
    ring_walls(t, r, i);
    fx n2 = mul(r->n[0], r->n[0]) + mul(r->n[1], r->n[1]) + mul(r->n[2], r->n[2]);
    if (n2 < FX(.3) || n2 > FX(2.2)) { r->n[0] = r->n[2] = 0; r->n[1] = 65536; n2 = 65536; }
    n2 = FX(1.5) - n2 / 2;
    for (int k = 0; k < 3; k++) r->n[k] = mul(r->n[k], n2);
    // In a pile one ring keeps nudging the next: what mostly lies still, sleeps too.
    const fx moved = size_of(p0[0] - r->p[0]) + size_of(p0[1] - r->p[1]) + size_of(p0[2] - r->p[2]);
    const int less = moved < FX(.03) && spin < FX(5) ? 1 : 8;
    r->rest = moved < FX(.018) && spin < FX(2.4) ? r->rest + 1 : r->rest > less ? r->rest - less : 0;
    if (r->rest >= ASLEEP) for (int k = 0; k < 3; k++) r->v[k] = r->w[k] = 0;
    t->ring[i] = own;
    if (r->rest < ASLEEP) t->awake |= 1u << i; else t->awake &= ~(1u << i);
}

static void ring_pair(tank_t *t, int i, int j)
{
    ring_t *a = &t->ring[i], *b = &t->ring[j];
    fx d[3], way[3];
    for (int k = 0; k < 3; k++) { d[k] = b->p[k] - a->p[k]; if (size_of(d[k]) > FX(2 * RING_R)) return; }
    fx gap;
    if (a->peg >= 0 && a->peg == b->peg)
    {
        if (size_of(d[1]) >= FX(2 * RING_T)) return;
        way[0] = way[2] = 0;
        way[1] = d[1] > 0 || (d[1] == 0 && i < j) ? 65536 : -65536;
        gap = FX(2 * RING_T) - size_of(d[1]);
    }
    else
    {
        const fx c = mul(a->n[0], b->n[0]) + mul(a->n[1], b->n[1]) + mul(a->n[2], b->n[2]);
        const fx d2 = mul(d[0], d[0]) + mul(d[1], d[1]) + mul(d[2], d[2]);
        if (size_of(c) > FX(.75))
        {
            // Two flat rings on each other.
            for (int k = 0; k < 3; k++) way[k] = (a->n[k] + (c > 0 ? b->n[k] : -b->n[k])) / 2;
            fx s = mul(d[0], way[0]) + mul(d[1], way[1]) + mul(d[2], way[2]);
            if (size_of(s) >= FX(2 * RING_T) || d2 - mul(s, s) > FX(.62)) return;
            if (s < 0) for (int k = 0; k < 3; k++) way[k] = -way[k];
            gap = FX(2 * RING_T) - size_of(s);
        }
        else
        {
            const fx reach = FX(.5);
            if (d2 >= mul(reach, reach)) return;
            const fx h = root(d2 < 64 ? 64 : d2);
            for (int k = 0; k < 3; k++) way[k] = d[k] * 8192 / (h >> 3);
            if (d2 < 64) { way[0] = way[2] = 0; way[1] = 65536; }
            gap = (reach - h) / 2;
        }
    }
    gap = clamp(gap, 0, FX(.1));
    fx vn = 0;
    for (int k = 0; k < 3; k++) vn += mul(b->v[k] - a->v[k], way[k]);
    if (vn < FX(-1.6)) { a->rest = b->rest = 0; t->awake |= 1u << i | 1u << j; }
    if (vn < FX(-2.5)) hit(t, HIT_RING, i, a->p[0], -vn);
    const bool pa = a->rest < ASLEEP, pb = b->rest < ASLEEP;        // a sleeping one is a wall
    for (int k = 0; k < 3; k++)
    {
        const fx s = pa && pb ? mul(way[k], gap) / 2 : mul(way[k], gap), q = vn < 0 ? mul(way[k], pa && pb ? (vn * 5) >> 3 : vn + (vn >> 2)) : 0;
        const fx e = k == 0 ? FX(TANK_X - RING_T) : k == 1 ? FX(TANK_Y - RING_T) : FX(TANK_Z - RING_T), low = k == 1 ? FX(RING_T) : -e;
        if (pa) { a->p[k] = clamp(a->p[k] - s, low, e); a->v[k] += q; a->w[k] -= a->w[k] >> 4; }
        if (pb) { b->p[k] = clamp(b->p[k] + s, low, e); b->v[k] -= q; b->w[k] -= b->w[k] >> 4; }
    }
}

// ---------------------------------------------------------------------------
// Air

bool tank_bubble(tank_t *t, fx x, fx y, int size)
{
    for (int i = 0; i < BUBBLES_N; i++)
    {
        bubble_t *b = &t->bubble[i];
        if (b->size) continue;
        *b = (bubble_t){{clamp(x, FX(-2.9), FX(2.9)), clamp(y, FX(.1), FX(5.8)), mul(rnd(t), FX(.45))}, {0, 0}, (int16_t)clamp(size, 3, 20), (int16_t)(rnd(t) >> 4)};
        return true;
    }
    return false;
}

static void air_move(tank_t *t)         // 60 times a second
{
    const fx up[2] = {-t->down[0] * 3, -t->down[1] * 3};    // down[] is about 24 cm/s2 at rest
    // What was left in when it was filled lies under the lid; the lid is a little arched.
    static const fx far[2] = {FX(TANK_X - .75), FX(TANK_Y)};
    t->air_v[0] += (up[0] * 4 - mul(t->air[0], FX(9))) / 60;
    t->air_v[1] += up[1] * 4 / 60;
    for (int k = 0; k < 2; k++)
    {
        const fx s = t->air_v[k], c = clamp(FX(.035) + mul(size_of(s), FX(.0025)), 0, FX(.5));
        t->air_v[k] = clamp(s - mul(s, c), FX(-60), FX(60));
        t->air[k] += t->air_v[k] / 60;
        const fx a = k ? 0 : -far[0];
        if (t->air[k] < a) { t->air[k] = a; t->air_v[k] = -t->air_v[k] / 4; }
        if (t->air[k] > far[k]) { t->air[k] = far[k]; t->air_v[k] = -t->air_v[k] / 4; }
    }
    const fx len = length(up[0], up[1], 0) + 256, to[2] = {up[0] * 64 / (len >> 10 ? len >> 10 : 1), up[1] * 64 / (len >> 10 ? len >> 10 : 1)};
    for (int i = 0; i < BUBBLES_N; i++)
    {
        bubble_t *b = &t->bubble[i];
        if (!b->size) continue;
        fx u, v;
        water_at(t, b->p[0], b->p[1], &u, &v, 0);
        v += core_at(t, b->p[0], b->p[1]) / 2;
        // Bubbles of 1 to 4 mm rise with 12 to 22 cm/s and swing to and fro.
        b->phase += 900 + b->size * 20;
        const fx rise = FX(11) + b->size * FX(.6), q = b->phase & 8191, swing = (q < 4096 ? q - 2048 : 6144 - q) * (18 + b->size * 3);
        const fx wx = mul(to[0], rise), wy = mul(to[1], rise);
        b->v[0] += (wx + u + t->slosh[0] + swing - b->v[0]) >> 2;
        b->v[1] += (wy + v + t->slosh[1] - b->v[1]) >> 2;
        bool out = false;
        for (int k = 0; k < 2; k++)
        {
            b->p[k] += b->v[k] / 60;
            const fx a = k ? FX(.08) : FX(-TANK_X + .08), e = k ? FX(TANK_Y - .1) : FX(TANK_X - .08);
            if (b->p[k] < a) { b->p[k] = a; out |= up[k] < -(len >> 1); }
            if (b->p[k] > e) { b->p[k] = e; out |= up[k] > len >> 1; }
        }
        const fx dx = size_of(b->p[0] - t->air[0]), dy = size_of(b->p[1] - t->air[1]);
        if (out)                            // along the lid to the big one
        {
            b->p[0] += clamp(t->air[0] - b->p[0], FX(-.12), FX(.12));
            b->p[1] += clamp(t->air[1] - b->p[1], FX(-.12), FX(.12));
        }
        if (dx < FX(.8) && dy < FX(.3)) { hit(t, HIT_POP, b->size, b->p[0], b->size * FX(1)); b->size = 0; }
    }
}

void tank_step(tank_t *t, const fx pull[3], fx spin, fx stir, const fx hand[2])
{
    t->hits = 0;
    const int q = t->turn++ & 7;
    t->round = t->round == 11 ? 0 : t->round + 1;
    for (int k = 0; k < 3; k++) t->down[k] = (t->down[k] >> 1) + clamp(pull[k] / 41, FX(-70), FX(70)) / 2;    // 5 % heavier, and its own mass of water to move
    for (int k = 0; k < 2; k++)
    {
        const fx a = clamp(pull[k], FX(-6000), FX(6000)) - t->calm[k];
        t->calm[k] += a / 64;
        t->slosh[k] = clamp(t->slosh[k] + a / 690 - t->slosh[k] / 32, FX(-45), FX(45));
    }
    for (int k = 0; k < 3; k++) t->lay[k] += (t->down[k] - t->lay[k]) / 64;
    t->stir = clamp(stir, 0, FX(12));
    for (int k = 0; k < 2; k++)
    {
        // A soft dome over a bellows: 3.6 mm deep, the narrow nozzle holds it back.
        pump_t *p = &t->pump[k];
        const fx h = clamp(hand[k], 0, 65536), to = mul(h, FX(.12)) + (h ? FX(.24) : 0);
        const fx want = h ? clamp((to - p->x) * 26, 0, FX(.6) + h * 2) : clamp(-p->x * 12, FX(-1.7), 0);
        p->v += (want - p->v) >> (h ? 4 : 3);
        p->x = clamp(p->x + p->v / 240, 0, FX(.36));
        p->jet = p->v > 0 ? mul(p->v, p->v) : p->v >> 4;
        t->jet[k] += p->jet * 5;
        if (!(q & 3)) t->core[k][t->turn / 4 & 31] = p->jet * 15;
    }
    if (!t->quiet || (t->round == 4 && !water_sleeps(t, spin))) switch (t->round)
    {
    case 0: case 1: case 2: case 3: water_carry(t, 1 + t->round * 3, t->round == 3 ? NODES - 1 : 4 + t->round * 3); break;
    case 4: water_push(t, spin); break;
    case 11: water_speed(t); break;
    default: water_settle(t); break;
    }
    if ((q & 3) == 3) air_move(t);
    for (int i = t->round % 3; i < RINGS_N; i += 3) ring_move(t, i);
    static const uint8_t pairs[28][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 3}, {1, 2}, {4, 7}, {5, 6}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
                                         {0, 5}, {1, 4}, {2, 7}, {3, 6}, {0, 6}, {1, 7}, {2, 4}, {3, 5}, {0, 7}, {1, 6}, {2, 5}, {3, 4}};
    for (int i = 0; i < 7; i++) { const uint8_t *p = pairs[t->pair]; if ((t->awake >> p[0] | t->awake >> p[1]) & 1) ring_pair(t, p[0], p[1]); t->pair = t->pair == 27 ? 0 : t->pair + 1; }
}
