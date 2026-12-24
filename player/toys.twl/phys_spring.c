#include <math.h>
#include <string.h>
#include "phys_spring.h"

static inline fx mul(fx a, fx b) { return (fx)(((int64_t)a * b) >> 16); }
static inline fx clamp(fx v, fx a, fx b) { return v < a ? a : v > b ? b : v; }
static inline fx size_of(fx v) { return v < 0 ? -v : v; }
#define HALF_TURN FX(3.14159265)

// Stiffness over mass (1/s2, for a pair of coils), as change of speed in one
// step. Real ones hang down ten times as long as they are closed; here the
// wire gets stiffer when two pairs are more than 1.1 cm apart, so that all of
// it stays in the picture.
#define PULL FX(2600 / 240.)
#define MORE FX(8000 / 240.)
#define SLIDE FX(12000 / 240.)
#define LEAN FX(3000 / 240. / INERTIA)
#define POUR FX(1500 / 240.)            // what draws the coils over once an end has come down on the other side
// Coils that touch rub (one part of so many of what they are out of line, in
// one step): flat on each other they hold together, on the rim they slide.
// With more of it there the arch sticks to the stack and folds over its edge.
#define RUB_FLAT 4
#define RUB_RIM 12
#define CALM 4                          // a bow on two feet loses 1/16 of its speed in one step, later more
#define INERTIA 1.23                    // of a ring about its diameter, cm2
#define LEVER FX(COIL_R / INERTIA)      // what a push at the rim turns

static int16_t wave[258];
static void waves(void) { for (int i = 0; i < 258; i++) wave[i] = (int16_t)lrintf(sinf(i * 6.2831853f / 256) * 32767); }
static fx sine_at(uint32_t turn)        // 65536 = once round
{
    const int i = turn >> 8 & 255, f = turn & 255;
    return (wave[i] * (256 - f) + wave[i + 1] * f) >> 7;
}
fx sine(fx a) { return sine_at((uint32_t)(((int64_t)a * 10430) >> 16)); }
static inline void turned(spring_t *s, int i)
{
    const uint32_t t = (uint32_t)(((int64_t)s->b[i].a * 10430) >> 16);
    s->s[i] = sine_at(t);
    s->c[i] = sine_at(t + 16384);
}

static fx angle(fx y, fx x)             // within 0.004
{
    const fx ax = size_of(x), ay = size_of(y);
    if (!ax && !ay) return 0;
    const bool steep = ay > ax;
    const fx q = (fx)(((int64_t)(steep ? ax : ay) * 65536) / (steep ? ay : ax));
    fx a = mul(q, FX(.785398) + mul(FX(.273), 65536 - q));
    if (steep) a = HALF_TURN / 2 - a;
    if (x < 0) a = HALF_TURN - a;
    return y < 0 ? -a : a;
}
static fx near_to(fx a, fx b)           // the same direction, without a jump against b
{
    while (a - b > HALF_TURN) a -= 2 * HALF_TURN;
    while (b - a > HALF_TURN) a += 2 * HALF_TURN;
    return a;
}

static fx dist(fx x, fx y)              // within 6 %
{
    x = size_of(x); y = size_of(y);
    if (x < y) { const fx t = x; x = y; y = t; }
    const fx s = x - (x >> 3) + (y >> 1);
    return s > x ? s : x;
}

static int stair(const spring_t *s, fx x)
{
    const fx d = x - s->left;
    return d >= 0 ? (int)(d / s->deep) : -1 - (int)((-1 - d) / s->deep);
}
fx spring_ground(const spring_t *s, fx x)
{
    if (s->palms) return FX(-30);
    return s->stairs ? -stair(s, x) * s->high : 0;
}

void spring_reset(spring_t *s, fx x)
{
    if (!wave[64]) waves();
    s->hand[0].on = s->hand[1].on = s->foot[0].on = s->foot[1].on = s->lift = s->palms = false;
    s->pour = 0;
    s->steps = 0;
    const fx g = spring_ground(s, x);
    memset(s->b, 0, sizeof(s->b));
    for (int i = 0; i < BARS; i++)
    {
        s->b[i].x = x;
        s->b[i].y = g + FX(CLOSED / 2) + i * FX(CLOSED);
        s->b[i].a = HALF_TURN / 2;
        turned(s, i);
        s->down[i] = i == 0;
    }
    for (int i = 0; i < LINKS; i++) s->shut[i] = s->met[i] = true;
    s->still = s->same = s->bow = s->hits = s->loose = s->laid = s->knot = s->leg[0].n = s->leg[1].n = 0;
}

void spring_palms(spring_t *s, fx x0, fx y0, fx x1, fx y1)
{
    spring_reset(s, x0);
    s->palms = true;
    // All on the first hand, only the last rings over on the second.
    for (int i = 0; i < BARS; i++)
    {
        const int k = i < 8 ? 0 : i - 7;                // 1..5: over in an arch
        s->b[i].y = y0 + i * FX(CLOSED);
        if (!k) continue;
        const fx t = k * 65536 / 5;
        s->b[i].x = x0 + mul(x1 - x0, t);
        s->b[i].y = y0 + 7 * FX(CLOSED) + mul(y1 - y0 - 7 * FX(CLOSED), t) + mul(mul(t, 65536 - t), FX(9));
        s->b[i].a = HALF_TURN / 2 - k * (HALF_TURN / 5);
        turned(s, i);
        s->shut[i - 1] = s->met[i - 1] = false;
    }
    s->down[0] = false;
    for (int h = 0; h < 2; h++) s->hand[h] = (grip_t){true, (int8_t)(h ? LINKS : 0), h ? x1 : x0, h ? y1 : y0, h ? -HALF_TURN / 2 : HALF_TURN / 2, 0};
}

int spring_near(const spring_t *s, fx x, fx y, fx reach)
{
    int best = -1;
    fx near = reach;
    for (int i = 0; i < BARS; i++)
    {
        // from the finger to the ring, seen from the side: a line of 2 R across the axis
        const fx dx = x - s->b[i].x, dy = y - s->b[i].y;
        const fx along = size_of(mul(dx, s->c[i]) + mul(dy, s->s[i])), off = size_of(mul(dy, s->c[i]) - mul(dx, s->s[i])) - FX(COIL_R);
        const fx d = dist(along, off > 0 ? off : 0) - (i == 0 || i == LINKS ? FX(.9) : 0);
        if (d < near) { near = d; best = i; }
    }
    return best;
}

fx spring_length(const spring_t *s)
{
    fx n = FX(CLOSED);
    for (int i = 0; i < LINKS; i++) n += dist(s->b[i + 1].x - s->b[i].x, s->b[i + 1].y - s->b[i].y);
    return n;
}

bool spring_stacked(const spring_t *s)
{
    for (int i = 0; i < LINKS; i++) if (!s->met[i]) return false;
    return s->down[0] != s->down[LINKS] && size_of(s->c[0]) < FX(.3);
}

void spring_shift(spring_t *s, fx dx, fx dy)
{
    for (int i = 0; i < BARS; i++) { s->b[i].x += dx; s->b[i].y += dy; }
    for (int h = 0; h < 2; h++) { s->hand[h].x += dx; s->hand[h].y += dy; }
    for (int h = 0; h < 2; h++) { s->foot[h].x += dx; s->foot[h].y += dy; }
    s->from[0] += dx; s->from[1] += dy;
    s->to[0] += dx; s->to[1] += dy;
}

// ---------------------------------------------------------------------------
// Hands

static fx chord(const spring_t *s, fx near) { return near_to(angle(s->b[LINKS].y - s->b[0].y, s->b[LINKS].x - s->b[0].x), near); }

// The direction of end e when it lies on the ground with the others above it.
static fx upright(int e, fx near) { return near_to(e ? -HALF_TURN / 2 : HALF_TURN / 2, near); }

static void plant(spring_t *s, int e, fx x)     // end e stays on the ground at x
{
    const bar_t *b = &s->b[e ? LINKS : 0];
    if (s->stairs)                                      // all of it on one stair
    {
        const fx mid = s->left + stair(s, x) * s->deep + s->deep / 2;
        x = clamp(x, mid - FX(.35), mid + FX(.35));
    }
    s->foot[e] = (grip_t){true, (int8_t)(e ? LINKS : 0), x, spring_ground(s, x) + FX(CLOSED / 2), upright(e, b->a), 0};
}

void spring_take(spring_t *s, int h, int bar)
{
    if (bar < 0 || bar >= BARS) return;
    if (bar == 0 || bar == LINKS) s->foot[bar != 0].on = false;
    if (h == 0) { if (s->lift) s->lift = s->hand[1].on = false; s->pour = 0; s->steps = 0; }
    const bar_t *b = &s->b[bar];
    s->hand[h] = (grip_t){true, (int8_t)bar, b->x, b->y, b->a, 0};
    s->hand[h].was = chord(s, (s->b[0].a + s->b[LINKS].a) / 2);
    s->still = 0;
}

void spring_aim(spring_t *s, int h, fx x, fx y)
{
    grip_t *g = &s->hand[h];
    const fx low = spring_ground(s, x) + FX(CLOSED / 2);
    g->x = x;
    g->y = y < low ? low : y;
    s->still = 0;
}

void spring_let(spring_t *s, int h)
{
    const grip_t *g = &s->hand[h];
    if (g->on && (g->bar == 0 || g->bar == LINKS) && !s->palms)
    {
        const int e = g->bar != 0;
        const bar_t *b = &s->b[g->bar], *o = &s->b[LINKS - g->bar];
        const bool other = s->leg[!e].n > 0;
        if (b->y - spring_ground(s, b->x) < FX(.7) && size_of(s->c[g->bar]) < FX(.35) && (!other || size_of(b->x - o->x) > FX(1.9 * COIL_R)))
        {
            plant(s, e, b->x);
            // Put down in passing, the others follow it over. Laid down and held there first, it stays a bow.
            if (other && !s->foot[!e].on) plant(s, !e, o->x);
            if (other && s->laid < 84)
            {
                s->way = b->x > o->x ? 1 : -1;
                s->pour = e ? 1 : -1;
                s->pour_t = s->steps = 0;
            }
        }
        else if (other && g->y - spring_ground(s, g->x) < FX(.7) + (s->stairs ? s->high : 0) && size_of(g->x - o->x) > FX(1.9 * COIL_R) && dist(g->x - b->x, g->y - b->y) < FX(4))
        {
            // A quick hand was there before the end it held: that comes down where it was going.
            s->way = g->x > o->x ? 1 : -1;
            s->from[0] = b->x; s->from[1] = b->y; s->from[2] = b->a;
            s->to[0] = g->x; s->to[1] = spring_ground(s, g->x) + FX(CLOSED / 2); s->to[2] = upright(e, g->was);
            s->arch = size_of(b->x - o->x) < FX(2 * COIL_R) ? FX(.5) : 0;
            s->lift_len = 16 + (int)(dist(s->to[0] - b->x, s->to[1] - b->y) * 7 >> 16) + (int)(size_of(s->to[2] - b->a) * 8 >> 16);
            s->lift_t = s->steps = 0;
            s->lift = true;
            s->hand[1] = (grip_t){true, g->bar, b->x, b->y, b->a, g->was};
            if (!s->foot[!e].on) plant(s, !e, o->x);
        }
    }
    s->hand[h].on = false;
    s->still = 0;
}

int spring_rear(const spring_t *s, int way)
{
    const fx dx = s->b[LINKS].x - s->b[0].x;
    if (size_of(dx) < FX(COIL_R)) return s->b[LINKS].y >= s->b[0].y ? LINKS : 0;
    return (dx > 0) == (way > 0) ? 0 : LINKS;
}

int spring_behind(const spring_t *s, int way)
{
    const int e = spring_rear(s, way), d = e ? -1 : 1;
    int n = 0;
    for (int i = e; n < LINKS && s->met[d > 0 ? i : i - 1]; i += d) n++;
    return n;
}

static void carry(spring_t *s, bool beyond)     // the end that is behind or on top, over the other one: beyond it, or onto it
{
    const int e = spring_rear(s, s->way);
    const bar_t *b = &s->b[e], *o = &s->b[LINKS - e];
    const bool stack = size_of(b->x - o->x) < FX(COIL_R);
    const int left = s->steps, way = s->way;
    s->hand[1].on = false;
    spring_take(s, 1, e);
    if (s->down[LINKS - e] || !beyond) plant(s, e == 0, o->x);
    s->lift = true;
    s->pour = 0;
    s->steps = left;
    s->lift_t = 0;
    s->lift_len = beyond ? (stack ? 100 : 104) : 84;
    s->from[0] = b->x; s->from[1] = b->y; s->from[2] = b->a;
    fx foot = o->x;
    if (beyond) foot = s->stairs ? s->left + (stair(s, o->x) + way) * s->deep + s->deep / 2 : clamp(o->x + way * s->far, FX(-ROOM_X), FX(ROOM_X));
    // Upright again, the other way up when it comes down beyond.
    const fx level = near_to(HALF_TURN / 2 + (sine(o->a) < 0 ? HALF_TURN : 0), o->a);
    s->to[0] = foot;
    s->to[1] = spring_ground(s, foot) + FX(CLOSED / 2) + (beyond ? 0 : LINKS * FX(CLOSED) + FX(.35));    // a little above the others: it drops the rest
    s->to[2] = beyond ? level - way * HALF_TURN : level;
    // so high that it clears the stack and draws the coils apart
    s->arch = !beyond ? FX(2.6) : stack ? FX(4.8) : FX(6.4);
}

bool spring_go(spring_t *s, int way, fx far, int steps)
{
    if (s->hand[0].on || s->palms || s->lift) return false;
    if (s->pour && way == s->way) { s->steps += steps; return true; }
    s->way = way;
    s->far = far;
    s->steps = steps;
    s->still = 0;
    // An arch goes on with the end that is behind, a stack with the one on top.
    const int rear = spring_rear(s, way), front = LINKS - rear;
    if (!s->down[front]) { s->loose = 1000; return false; }        // it has fallen over: picked up first
    if (size_of(s->b[0].x - s->b[LINKS].x) <= FX(COIL_R)) { s->steps--; carry(s, true); return true; }
    if (!s->foot[front != 0].on) plant(s, front != 0, s->b[front].x);
    s->pour = rear ? -1 : 1;
    s->pour_t = 0;
    return true;
}

static void lift_on(spring_t *s)
{
    grip_t *g = &s->hand[1];
    const int n = ++s->lift_t, len = s->lift_len;
    if (n <= len)
    {
        const fx t = n * 65536 / len, e = mul(mul(t, t), 3 * 65536 - 2 * t), q = (t + e) / 2;
        g->x = s->from[0] + mul(s->to[0] - s->from[0], q);
        g->y = s->from[1] + mul(s->to[1] - s->from[1], t) + 4 * mul(mul(q, 65536 - q), s->arch);
        g->turn = s->from[2] + mul(s->to[2] - s->from[2], e);
        return;
    }
    const bar_t *b = &s->b[g->bar];
    const bool top = b->y - spring_ground(s, b->x) > FX(1);
    if (top && n < len + 30)                            // until the others lie still below it
    {
        int lie = 0;
        for (int i = 0; i < LINKS; i++) lie += s->met[i];
        if (lie < LINKS - 1) return;
    }
    s->lift = g->on = false;
    if (top) return;
    plant(s, g->bar != 0, s->to[0]);
    s->pour = g->bar ? 1 : -1;
    s->pour_t = 0;
    s->landed++;
}

// ---------------------------------------------------------------------------
// What stands on an end is a block for all the others: they come down on top
// of it or beside it, whoever moves them.

static void legs(spring_t *s)
{
    for (int e = 0; e < 2; e++)
    {
        leg_t *l = &s->leg[e];
        const int d = e ? -1 : 1;
        int i = e ? LINKS : 0;
        l->n = 0;
        if (s->palms || !s->down[i] || size_of(s->c[i]) > FX(.35)) continue;
        l->x = s->b[i].x;
        for (l->n = 1; l->n < BARS && s->met[e ? i - 1 : i] && s->shut[e ? i - 1 : i] && size_of(s->c[i + d]) < FX(.35); l->n++) i += d;
        l->top = s->b[e ? LINKS : 0].y + l->n * FX(CLOSED) - FX(CLOSED / 2);
    }
}

// How far ring b at x, y would have to go up, or to the side, to be clear of a
// leg; at: where it touches, from its middle. more: what else has to fit between them.
static bool inside(const spring_t *s, const leg_t *l, int i, fx x, fx y, fx more, fx *up, fx *side, fx *at)
{
    const fx half = mul(size_of(s->s[i]), FX(COIL_R)), dx = x - l->x;
    if (size_of(dx) >= FX(COIL_R) + half || y > l->top + more + FX(COIL_R)) return false;
    // Seen from the side it is a line; its lowest place over the block:
    const fx a = clamp(-half, FX(-COIL_R) - dx, FX(COIL_R) - dx), b = clamp(half, FX(-COIL_R) - dx, FX(COIL_R) - dx);
    fx low = 0;                                         // (its height against its middle)
    *at = 0;
    if (half > FX(.05))
    {
        const fx slope = (fx)(((int64_t)-s->c[i] * 65536) / s->s[i]);       // along it: (-sin, cos)
        const fx ya = mul(a, slope), yb = mul(b, slope);
        *at = ya < yb ? a : b;
        low = ya < yb ? ya : yb;
    }
    else low = -mul(size_of(s->c[i]), FX(COIL_R));
    *up = l->top + mul(more, (fx)(((int64_t)(b - a) << 16) / FX(2 * COIL_R))) + mul(size_of(s->s[i]), FX(CLOSED / 2)) - (y + low);
    *side = dx >= 0 ? FX(COIL_R) + half - dx : -(FX(COIL_R) + half + dx);
    return *up > 0;
}

// Where a hand can go with ring i: not through what stands there.
static void room(const spring_t *s, int i, fx *x, fx *y)
{
    const bar_t *b = &s->b[i];
    for (int e = 0; e < 2; e++)
    {
        leg_t l = s->leg[e];
        const int below = e ? LINKS - i : i;            // so many rings between it and that end
        fx up, side, at;
        if (!l.n || !below) continue;
        if (l.n > below) { l.top -= (l.n - below) * FX(CLOSED); l.n = below; }
        if (!inside(s, &l, i, *x, *y, (below - l.n) * FX(CLOSED), &up, &side, &at)) continue;
        // Up or aside, whichever is the shorter way from where it is.
        const fx lift = dist(*x - b->x, *y + up - b->y), beside = dist(*x + side - b->x, *y - b->y);
        if (lift <= beside) *y += up; else *x += side;
    }
}

// Hands and feet place a ring where they are, whatever pulls at it.
static void place(bar_t *b, fx dx, fx dy, fx da)
{
    b->x += dx; b->y += dy; b->a += da;
    b->vx = dx * 240; b->vy = dy * 240; b->w = da * 240;
}

static void foot_hold(spring_t *s, int e)
{
    grip_t *g = &s->foot[e];
    bar_t *b = &s->b[g->bar];
    const bar_t *n = b + (e ? -1 : 1);
    const int age = ++g->was;
    // The coils that follow lie down on it within a moment; what pulls harder than their weight takes it up.
    if (((age > 120 || s->hand[0].on) && dist(n->x - b->x, n->y - b->y) > (s->hand[0].on ? FX(1.5) : FX(2.4))) || (age > 120 && !s->lift && spring_stacked(s))) { g->on = false; return; }
    place(b, clamp((g->x - b->x) / 4, FX(-.2), FX(.2)), clamp((g->y - b->y) / 4, FX(-.2), FX(.2)), clamp((g->turn - b->a) / 4, FX(-.06), FX(.06)));
}

static void hand_hold(spring_t *s, grip_t *g, bool user)
{
    bar_t *b = &s->b[g->bar];
    // An end is held as fingers hold it: along the bow between the two ends.
    if (user && !s->palms && (g->bar == 0 || g->bar == LINKS))
    {
        const bar_t *o = &s->b[LINKS - g->bar];
        g->was = chord(s, g->was);
        const bool free = !s->down[LINKS - g->bar];     // it hangs: held level
        const fx want = free ? near_to(HALF_TURN / 2 + (sine(g->was) < 0 ? HALF_TURN : 0), b->a) : o->a + clamp(2 * (g->was - o->a), FX(-4.6), FX(4.6));
        g->turn += clamp(want - g->turn, FX(-.05), FX(.05));
        // Put down flat, and beside the others the right way up.
        if (g->y - spring_ground(s, g->x) < FX(1))
            g->turn += clamp((s->leg[g->bar == 0].n ? size_of(g->x - o->x) > FX(1.6 * COIL_R) ? upright(g->bar != 0, g->was) : upright(g->bar == 0, g->turn) : near_to(HALF_TURN / 2 + (sine(g->turn) < 0 ? HALF_TURN : 0), g->turn)) - g->turn, FX(-.10), FX(.10));
    }
    else if (user && !s->palms) g->turn = b->a;
    const int k = user ? 6 : 2;
    fx fast = user ? FX(.42) : FX(.7);
    // It does not run away from the coils that hang on it.
    for (int d = -1; d <= 1; d += 2)
        if (user && g->bar + d >= 0 && g->bar + d < BARS && dist(b[d].x - b->x, b[d].y - b->y) > FX(3.8)) fast = FX(.08);
    fx x = g->x, y = g->y;
    if (user && !s->palms)
    {
        for (int e = 0; e < 2; e++)                     // nor farther than they reach from a foot that stands
        {
            const bar_t *o = &s->b[e ? LINKS : 0];
            const fx far = dist(x - o->x, y - o->y), most = (e ? LINKS - g->bar : g->bar) * FX(2.2);
            if (!s->foot[e].on || far <= most) continue;
            x = o->x + (fx)((int64_t)(x - o->x) * most / far);
            y = o->y + (fx)((int64_t)(y - o->y) * most / far);
        }
        const int e = g->bar == LINKS, i = g->bar;
        room(s, i, &x, &y);
        // What hangs together below it takes its place, and it turns over before it is put down beside the others.
        fx low = FX(CLOSED / 2) + mul(size_of(s->c[i]), FX(COIL_R));
        if (i == 0 || i == LINKS)
        {
            if ((s->s[i] > 0) == (e != 0)) for (int k = i; s->shut[e ? k - 1 : k] && low < LINKS * FX(CLOSED); k += e ? -1 : 1) { low += FX(CLOSED); if (k == (e ? 1 : LINKS - 1)) break; }
            if (s->leg[!e].n && s->leg[!e].n < LINKS && (s->s[i] > FX(-.2)) == (e != 0) && (s->s[i] < FX(.2)) == (e == 0) && low < FX(COIL_R)) low = FX(COIL_R);
        }
        if (y < spring_ground(s, x) + low) y = spring_ground(s, x) + low;
        const bool lies = s->down[g->bar] && size_of(x - b->x) < FX(.12) && b->y - spring_ground(s, b->x) < FX(CLOSED);
        s->laid = lies ? s->laid + 1 : 0;
    }
    place(b, clamp((x - b->x) / k, -fast, fast), clamp((y - b->y) / k, -fast, fast), clamp((g->turn - b->a) / (user ? 10 : 3), FX(-.09), FX(.09)));
}

// ---------------------------------------------------------------------------
// Movement

static void hit(spring_t *s, int link, fx hard)
{
    if (s->hits < SPRING_HITS) s->hit[s->hits++] = (spring_hit_t){(uint8_t)link, hard};
}

static void springs(spring_t *s)
{
    for (int i = 0; i < LINKS; i++)
    {
        bar_t *a = &s->b[i], *b = a + 1;
        const fx c = (s->c[i] + s->c[i + 1]) / 2, n = (s->s[i] + s->s[i + 1]) / 2, dx = b->x - a->x, dy = b->y - a->y;
        const fx e = mul(dx, c) + mul(dy, n), q = mul(dy, c) - mul(dx, n), bend = b->a - a->a;
        if (e < FX(-1.6))
        {
            // Folded back on itself: the two turn to where the wire really runs.
            const fx mean = (a->a + b->a) / 2, off = clamp((near_to(angle(dy, dx), mean) - mean) / 16, FX(-.08), FX(.08));
            a->a += off;
            b->a += off;
        }
        const fx dvx = b->vx - a->vx, dvy = b->vy - a->vy;
        const fx ve = mul(dvx, c) + mul(dvy, n), vq = mul(dvy, c) - mul(dvx, n), open = e - FX(CLOSED);
        // The plastic swallows a little of every movement between two coils.
        const fx f = open > 0 ? -mul(open, PULL) - (open > FX(1.1) ? mul(open - FX(1.1), MORE) : 0) - (ve >> 5) : 0;
        const fx g = -mul(q, SLIDE) - (vq >> 4);
        const fx m = -mul(bend, LEAN) - ((b->w - a->w) >> 4);
        const fx px = mul(f, c) - mul(g, n), py = mul(f, n) + mul(g, c);
        a->vx -= px; a->vy -= py;
        b->vx += px; b->vy += py;
        const fx t = mul(mul(f, q) - mul(g, e), FX(.5 / INERTIA));
        a->w += t - m;
        b->w += t + m;
    }
}

// Two neighbours never pass through each other: flat on each other, or
// leaning on one side of the rim. The one that stands on something stays.
static void press(spring_t *s, int i, int ka)     // ka: how much of the way the first one goes, in halves; -1: by what they stand on
{
    bar_t *a = &s->b[i], *b = a + 1;
    const fx c = (s->c[i] + s->c[i + 1]) / 2, n = (s->s[i] + s->s[i + 1]) / 2, dx = b->x - a->x, dy = b->y - a->y;
    const fx e = mul(dx, c) + mul(dy, n), open = e - FX(CLOSED), bend = b->a - a->a, tilt = mul(size_of(bend) > FX(1.2) ? FX(1.2) : size_of(bend), FX(COIL_R)), gap = open - tilt;
    if (gap > FX(.012)) { s->shut[i] = false; if (gap > FX(.06)) s->met[i] = false; return; }
    s->shut[i] = true;
    if (gap >= 0 || (ka >= 0 && size_of(bend) > FX(.5))) return;
    if (ka < 0) ka = !s->met[i] || s->rank[i] == s->rank[i + 1] ? 1 : s->rank[i] < s->rank[i + 1] ? 0 : 2;
    const unsigned held = s->held >> i & 3;             // a hand does not give way
    if (held) { if (held == 3) return; ka = held == 1 ? 0 : 2; }
    const int kb = 2 - ka;
    const fx rim = mul(-gap, FX(1 / (1 + COIL_R * COIL_R / INERTIA))), turn = mul(rim, LEVER);     // pushed apart at the side that touches
    fx way = rim, by = turn;
    const bool flat = open + rim < mul(size_of(bend) - turn, FX(-COIL_R)) || turn >= size_of(bend);
    if (flat) { way = open < 0 ? -open : 0; by = size_of(bend); }
    if (bend < 0) by = -by;
    a->x -= mul(way, c) * ka / 2; a->y -= mul(way, n) * ka / 2; a->a += by * ka / 2;
    b->x += mul(way, c) * kb / 2; b->y += mul(way, n) * kb / 2; b->a -= by * kb / 2;
    // and they rub
    const fx q = (mul(dy, c) - mul(dx, n)) / (flat && size_of(bend) < FX(.1) ? RUB_FLAT : RUB_RIM);
    a->x -= mul(q, n) * ka / 2; a->y += mul(q, c) * ka / 2;
    b->x += mul(q, n) * kb / 2; b->y -= mul(q, c) * kb / 2;
    if (tilt > FX(.2)) s->met[i] = false;
    else if (!s->met[i] && flat)
    {
        s->met[i] = true;
        if (gap < FX(-3 / 240.)) hit(s, i, -gap * 240);
    }
}

// The wire is only so long, and it does not fold.
static bool leash(spring_t *s, int i)
{
    bar_t *a = &s->b[i], *b = a + 1;
    const fx dx = b->x - a->x, dy = b->y - a->y, d = dist(dx, dy), bend = b->a - a->a;
    const unsigned held = s->held >> i & 3;
    const int ka = held == 1 ? 0 : held == 2 ? 2 : 1, kb = 2 - ka;
    if (held == 3 || (d <= FX(3.4) && size_of(bend) <= FX(1.6))) return false;
    if (d > FX(3.4))
    {
        const fx k = (fx)(((int64_t)(d - FX(3.4)) << 15) / d);
        a->x += mul(dx, k) * ka; a->y += mul(dy, k) * ka;
        b->x -= mul(dx, k) * kb; b->y -= mul(dy, k) * kb;
    }
    if (size_of(bend) > FX(1.6))
    {
        const fx k = (bend > 0 ? bend - FX(1.6) : bend + FX(1.6)) / 4;
        a->a += k * ka;
        b->a -= k * kb;
    }
    return true;
}

// What the last step left in each other is put right first, from what stands
// outwards, without giving it any speed.
static void tidy(spring_t *s)
{
    fx most = 0;
    for (int i = 0; i < LINKS; i++)
    {
        const bar_t *a = &s->b[i], *b = a + 1;
        const fx e = mul(b->x - a->x, (s->c[i] + s->c[i + 1]) / 2) + mul(b->y - a->y, (s->s[i] + s->s[i + 1]) / 2);
        const fx bend = size_of(b->a - a->a), deep = FX(CLOSED) - e + mul(bend, FX(COIL_R));
        if (deep > most && bend < FX(.5)) most = deep;
    }
    if (most < FX(.01)) return;
    const bool first = s->foot[0].on || (s->down[0] && s->s[0] > 0), last = s->foot[1].on || (s->down[LINKS] && s->s[LINKS] < 0);
    const int top = first == last ? LINKS / 2 : first ? LINKS : 0;      // two feet: from both up to the top of the bow
    if (first || last)
    {
        for (int i = 0; i < top; i++) press(s, i, 0);
        for (int i = LINKS; i-- > top;) press(s, i, 2);
    }
    else
    {
        for (int i = top; i < LINKS; i++) press(s, i, 0);
        for (int i = top; i-- > 0;) press(s, i, 2);
    }
}

static void ground(spring_t *s, int i, bar_t *old)
{
    bar_t *b = &s->b[i];
    s->down[i] = false;
    const fx level = spring_ground(s, b->x);
    if (b->y > level + FX(COIL_R + CLOSED) + (s->stairs ? s->high : 0)) return;
    const fx thick = mul(size_of(s->s[i]), FX(CLOSED / 2));
    const fx half = mul(size_of(s->s[i]), FX(COIL_R)), slope = mul(size_of(s->c[i]), FX(COIL_R));
    const fx deep = level + thick - b->y;
    if (deep + FX(.004) >= slope && slope < FX(.3) && spring_ground(s, b->x - half) == level && spring_ground(s, b->x + half / 2) == level)     // (a little of it may stand out over the edge of a stair)
    {
        // Both sides are down: flat.
        if (deep > FX(10 / 240.) && old->vy < FX(-10)) hit(s, LINKS, deep * 240);
        if (deep > 0) { b->y += deep; if (old->y < level + thick) old->y = level + thick; }
        b->a += s->s[i] > 0 ? s->c[i] : -s->c[i];
        s->down[i] = true;
    }
    else for (int k = -1; k <= 1; k += 2)
    {
        const fx rx = -k * mul(s->s[i], FX(COIL_R)), ry = k * mul(s->c[i], FX(COIL_R)) - thick;
        const fx deep = spring_ground(s, b->x + rx) - (b->y + ry);
        if (deep < FX(-.012)) continue;
        if (s->stairs && deep > 0)
        {
            // Inside a stair: out through its front when that is nearer. (A stack that leans against the stair above is not lifted by it.)
            const fx out = s->left + (stair(s, b->x + rx) + 1) * s->deep - (b->x + rx);
            if (out < deep && (deep > FX(.5) || out < FX(.25))) { b->x += out >> 1; old->x += out >> 1; continue; }
        }
        s->down[i] = true;
        if (deep <= 0) continue;
        if (k < 0 && deep > FX(10 / 240.) && old->vy < FX(-10)) hit(s, LINKS, deep * 240);
        const fx up = (fx)(((int64_t)(s->stairs && deep > FX(.5) ? FX(.5) : deep) * 65536) / (65536 + mul(mul(rx, rx), FX(1 / INERTIA))));
        b->y += up;
        b->a += mul(mul(up, rx), FX(1 / INERTIA));
        const fx was = spring_ground(s, old->x + rx) - (old->y + ry);
        if (was > 0) old->y += was < up ? was : up;     // it was in there before: no speed from that
    }
    if (!s->down[i]) return;
    // What lies there does not slide until it is pulled harder than its load holds it.
    int load = 1;
    for (int k = i; k < LINKS && s->shut[k]; k++) load++;
    for (int k = i; k > 0 && s->shut[k - 1]; k--) load++;
    const fx rub = load * FX(1.2 / 240);
    b->x -= clamp(b->x - old->x, -rub, rub);
}

// The others against what stands.
static fx spare(fx push, fx moved)       // what of a push is more than what it stops: that must not become speed
{
    if ((push > 0) == (moved > 0) || !moved) return push;
    return size_of(push) > size_of(moved) ? push + moved : 0;
}

static void blocks(spring_t *s, bar_t old[BARS])
{
    for (int e = 0; e < 2; e++)
    {
        const leg_t *l = &s->leg[e];
        if (!l->n) continue;
        for (int k = l->n; k < BARS; k++)
        {
            const int i = e ? LINKS - k : k;
            bar_t *b = &s->b[i];
            fx up, side, at;
            if (k == l->n && size_of(s->c[i]) < FX(.1)) continue;       // flat upon it: they meet there
            if (s->held >> i & 1 || !inside(s, l, i, b->x, b->y, 0, &up, &side, &at)) continue;
            const bool above = old[i].y > l->top - FX(.1);
            if (above ? up < 3 * size_of(side) : up < size_of(side))
            {
                const fx by = (fx)(((int64_t)(up > FX(.3) ? FX(.3) : up) << 16) / (65536 + mul(mul(at, at), FX(1 / INERTIA))));
                const fx turn = mul(mul(by, at), FX(1 / INERTIA));
                old[i].y += spare(by, b->y - old[i].y);
                old[i].a += spare(turn, b->a - old[i].a);
                b->y += by;
                b->a += turn;
            }
            else
            {
                const fx by = clamp(side, FX(-.2), FX(.2));
                old[i].x += spare(by, b->x - old[i].x);
                b->x += by;
            }
            turned(s, i);
        }
    }
}

static inline int speed2(fx v) { v >>= 14; return v * v >> 4; }     // in (cm/s)2

__attribute__((noinline)) static void move(spring_t *s, fx pull_x, fx pull_y)      // (no frame over 1 KB)
{
    if (s->lift) lift_on(s);
    if (s->palms)
    {
        // From the higher hand to the lower one.
        const fx fall = s->b[0].y - s->b[LINKS].y;
        s->pour = fall > FX(1.2) ? 1 : fall < FX(-1.2) ? -1 : 0;
        s->way = (s->b[LINKS].x > s->b[0].x) == (s->pour > 0) ? 1 : -1;
    }

    bar_t old[BARS];
    s->held = 0;
    for (int h = 0; h < 2; h++) { if (s->hand[h].on) s->held |= 1u << s->hand[h].bar; if (s->foot[h].on) s->held |= 1u << s->foot[h].bar; }
    tidy(s);
    springs(s);
    const fx front = s->b[s->pour > 0 ? LINKS : 0].x;
    // A bow on two feet comes to rest: plastic has more friction in itself than the few rings of this one.
    s->bow = s->leg[0].n && s->leg[1].n && !s->lift && !s->pour ? s->bow + 1 : 0;
    const int calm = !s->bow ? 0 : s->bow < 480 || s->hand[0].on ? CALM : s->bow < 720 ? CALM - 1 : CALM - 2;
    int before = 0;
    for (int i = 0; i < BARS; i++)
    {
        bar_t *b = &s->b[i];
        if (s->pour && (s->way > 0 ? front - b->x : b->x - front) > FX(.8))
        {
            const fx fast = s->pour * (mul(b->vx, s->c[i]) + mul(b->vy, s->s[i]));
            if (fast < FX(50)) { b->vx += s->pour * mul(s->c[i], POUR); b->vy += s->pour * mul(s->s[i], POUR); }
        }
        // (no hand throws it faster than this)
        b->vx = clamp(b->vx + pull_x / 240 - (b->vx >> 10), FX(-150), FX(150));
        b->vy = clamp(b->vy + pull_y / 240 - (b->vy >> 10), FX(-200), FX(100));
        b->w = clamp(b->w - (b->w >> 9), FX(-90), FX(90));
        if (calm) { b->vx -= b->vx >> calm; b->vy -= b->vy >> calm; b->w -= b->w >> calm; }
        before += speed2(b->vx) + speed2(b->vy);
        old[i] = *b;
        s->rank[i] = !s->down[i] ? 60 : (i == 0 && s->s[0] > 0) || (i == LINKS && s->s[LINKS] < 0) ? 0 : 30;
        b->x += b->vx / 240;
        b->y += b->vy / 240;
        b->a += b->w / 240;
    }
    // A hand or a planted foot decides alone where its ring is.
    for (int h = 0; h < 4; h++)
    {
        grip_t *g = h < 2 ? &s->foot[h] : &s->hand[h - 2];
        if (!g->on) continue;
        s->b[g->bar] = old[g->bar];
        if (h < 2) foot_hold(s, h); else hand_hold(s, g, h == 2 || s->palms);
        s->rank[g->bar] = 0;
    }
    for (int i = 0; i < BARS; i++) turned(s, i);
    // What stands on what: from the ground or a hand outwards.
    for (int i = 0; i < LINKS; i++) if (s->met[i] && s->rank[i + 1] > s->rank[i] + 1) s->rank[i + 1] = s->rank[i] + 1;
    for (int i = LINKS; i-- > 0;) if (s->met[i] && s->rank[i] > s->rank[i + 1] + 1) s->rank[i] = s->rank[i + 1] + 1;
    if (!s->palms)
    {
        for (int i = 0; i < BARS; i++) ground(s, i, &old[i]);
        legs(s);
        blocks(s, old);
    }
    // Up the one foot, then the other one: each from below.
    for (int i = 0; i < LINKS; i++) press(s, i, -1);
    for (int i = LINKS; i-- > 0;) press(s, i, -1);
    bool tight = false;
    for (int i = 0; i < LINKS; i++) tight |= leash(s, i);
    if (tight)
    {
        tight = false;
        for (int i = LINKS; i-- > 0;) tight |= leash(s, i);
        if (tight) for (int i = 0; i < LINKS; i++) leash(s, i);
    }

    fx most = 0;
    int after = 0;
    for (int i = 0; i < BARS; i++)
    {
        bar_t *b = &s->b[i];
        if (!s->stairs && !s->palms)
        {
            b->x = clamp(b->x, FX(-ROOM_X), FX(ROOM_X));
            if (b->y < 0) { b->y = 0; if (old[i].y < 0) old[i].y = 0; }     // whatever presses from above
        }
        b->vx = (b->x - old[i].x) * 240;
        b->vy = (b->y - old[i].y) * 240;
        b->w = (b->a - old[i].a) * 240;
        // The ground stops things, it does not throw them.
        if (s->down[i] && b->vy > FX(30)) b->vy = old[i].vy > FX(30) ? old[i].vy < b->vy ? old[i].vy : b->vy : FX(30);
        after += speed2(b->vx) + speed2(b->vy);
        const fx v = size_of(b->vx) + size_of(b->vy) + size_of(b->w);
        if (v > most) most = v;
        turned(s, i);
    }
    // Neither does one ring that pushes the next; only a hand brings some in.
    if (after > before + (s->hand[0].on || s->hand[1].on ? 400 : 100))
    {
        const fx k = 32768 + (fx)(((int64_t)before << 15) / after);
        for (int i = 0; i < BARS; i++) { s->b[i].vx = mul(s->b[i].vx, k); s->b[i].vy = mul(s->b[i].vy, k); }
    }
    if (s->b[0].a + s->b[LINKS].a > 4 * HALF_TURN || s->b[0].a + s->b[LINKS].a < -4 * HALF_TURN)
    {
        const fx t = s->b[0].a + s->b[LINKS].a > 0 ? -2 * HALF_TURN : 2 * HALF_TURN;
        for (int i = 0; i < BARS; i++) s->b[i].a += t;
        for (int h = 0; h < 2; h++) { s->hand[h].turn += t; s->hand[h].was += t; s->foot[h].turn += t; }
        s->from[2] += t;
        s->to[2] += t;
    }
    if (s->pour && !s->palms && !s->foot[s->pour > 0].on) s->pour = 0;
    if (s->pour && !s->palms && (++s->pour_t > 260 || (s->pour_t > 20 && spring_behind(s, s->way) < 2)))
    {
        // All have gone but the last one: that swings over too.
        const bool on = s->steps > 0;
        if (on) s->steps--;
        carry(s, on);
    }
    // In each other's place, which no force of theirs undoes: an end is lifted off.
    bool knot = false;
    if (!s->hand[0].on && !s->lift && !s->palms)
    {
        for (int i = 0; i < LINKS && !knot; i++)
        {
            const bar_t *a = &s->b[i], *b = a + 1;
            knot = mul(b->x - a->x, (s->c[i] + s->c[i + 1]) / 2) + mul(b->y - a->y, (s->s[i] + s->s[i + 1]) / 2) < FX(.02);
        }
        knot |= s->leg[0].n && s->leg[1].n && s->leg[0].n + s->leg[1].n < BARS && size_of(s->leg[0].x - s->leg[1].x) < FX(1.7 * COIL_R);
    }
    s->knot = knot ? s->knot + 1 : 0;
    // Fallen over, or rolling away: somebody picks it up after a while.
    if (s->knot > 40) { s->pour = 0; s->loose = 301; }
    if (s->hand[0].on || s->lift || s->pour || s->palms || (s->knot <= 40 && ((s->foot[0].on && s->foot[1].on) || spring_stacked(s)))) s->loose = 0;
    else if (++s->loose > 300 && (most < FX(60) || s->same > 100 || s->knot > 40 || s->loose > 900) && (s->down[0] || s->down[LINKS] || s->loose > 900))
    {
        s->loose = s->steps = 0;
        s->way = (s->b[0].y < s->b[LINKS].y) == (s->b[0].x > s->b[LINKS].x) ? 1 : -1;
        carry(s, false);
    }
    s->still = most < FX(1.2) && !s->hand[0].on && !s->lift ? s->still + 1 : 0;
    // A bow never gets quite that slow: its rings push each other to and fro on the spot. What stays in its place for half a second rests.
    if (s->hand[0].on || s->lift || s->pour || s->palms) s->same = 0;
    else if (!(++s->same & 15))
        for (int i = 0; i < BARS; i++)
        {
            const int16_t x = (int16_t)(s->b[i].x >> 8), y = (int16_t)(s->b[i].y >> 8);
            if (s->same > 16 && x - s->was[i][0] < 12 && s->was[i][0] - x < 12 && y - s->was[i][1] < 12 && s->was[i][1] - y < 12) continue;
            for (int k = 0; k < BARS; k++) { s->was[k][0] = (int16_t)(s->b[k].x >> 8); s->was[k][1] = (int16_t)(s->b[k].y >> 8); }
            s->same = 16;
            break;
        }
    if (s->same > 136 && (!s->loose || (s->leg[0].n && s->leg[1].n))) s->still = 101;
    if (s->still > 100) for (int i = 0; i < BARS; i++) s->b[i].vx = s->b[i].vy = s->b[i].w = 0;
}

void spring_step(spring_t *s, fx pull_x, fx pull_y)
{
    s->hits = 0;
    if (size_of(pull_x) > FX(150) || size_of(pull_y + FX(490)) > FX(300)) s->still = 0;
    if (s->still > 100) return;
    spring_t own = *s;                                  // the stack is much faster than the main memory
    move(&own, pull_x, pull_y);
    *s = own;
}
