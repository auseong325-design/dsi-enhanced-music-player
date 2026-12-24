#include <math.h>
#include <string.h>
#include "phys.h"

static float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

float loose_step(loose_t *s, const float pull[3], const float room[3], float bounce, float dt)
{
    float hit = 0;
    for (int k = 0; k < 3; k++)
    {
        float v = s->v[k] + pull[k] * dt, p = s->p[k] + v * dt, r = room[k];
        if (p > r || p < -r)
        {
            float n = fabsf(v);
            if (n > hit) hit = n;
            p = p > r ? r : -r;
            v = n < 6 ? 0 : -v * bounce;
            // sliding along the wall rubs the other two directions
            for (int j = 0; j < 3; j++) if (j != k) s->v[j] *= .96f;
        }
        s->p[k] = p;
        s->v[k] = v;
    }
    return hit;
}

float reel_radius(float cm) { return sqrtf(REEL_HUB * REEL_HUB + (cm > 0 ? cm : 0) * (.0016f / 3.14159265f)); }

float reel_wind(reel_t *r, int h, float a)
{
    int o = !h;
    float mine = reel_radius(r->on[h]), other = reel_radius(r->on[o]);
    if (a >= 0)
    {
        // taking up: the loose tape first, then the other hub turns with it
        float cm = a * mine, loose = cm < r->slack ? cm : r->slack, pull = cm - loose;
        if (pull > r->on[o]) pull = r->on[o];
        cm = loose + pull;
        r->slack -= loose;
        r->on[h] += cm;
        r->on[o] -= pull;
        r->turn[h] += cm / mine;
        r->turn[o] -= pull / other;
        return cm;
    }
    // the wrong way: tape cannot push, so it comes loose until nothing more fits in
    float cm = -a * mine;
    if (cm > SLACK_MAX - r->slack) cm = SLACK_MAX - r->slack;
    if (cm > r->on[h]) cm = r->on[h];
    r->slack += cm;
    r->on[h] -= cm;
    r->turn[h] -= cm / mine;
    return -cm;
}

lid_hit_t lid_step(lid_t *s, float dt)
{
    lid_hit_t hit = {0, 0, false};
    float was = s->a;
    if (s->held)
    {
        // The finger pushes against the spring: it lags below 45 degrees, the lid runs ahead beyond.
        float ahead = s->a > LID_OVER ? 16.f : -9.f, room = s->a > LID_OVER ? LID_OPEN - s->a : s->a;
        if (room < 20) ahead *= room / 20;
        float want = clamp(s->hand + ahead, 0, LID_OPEN), v = clamp((want - s->a) * 34.f, -1500, 1500);
        s->w += (v - s->w) * clamp(dt * 60, 0, 1);
    }
    else s->w += ((s->a > LID_OVER ? 9800.f : -14000.f) - s->w * 2.2f) * dt;
    s->a += s->w * dt;
    if (s->a <= 0)
    {
        if (s->w < -30) hit.shut = -s->w;
        s->a = 0;
        s->w = s->w < -260 && !s->held ? -s->w * .16f : 0;
    }
    else if (s->a >= LID_OPEN)
    {
        if (s->w > 30) hit.open = s->w;
        s->a = LID_OPEN;
        s->w = s->w > 260 && !s->held ? -s->w * .12f : 0;
    }
    hit.over = (was <= LID_OVER) != (s->a <= LID_OVER);
    return hit;
}

// Force against travel, from published measurements of the four common kinds. Pairs of mm and gf.
typedef struct { float x, f; } point_t;
static const point_t down_curve[SW_KINDS][6] = {
    {{0, 30}, {1.0f, 38}, {2.0f, 45}, {3.0f, 52}, {3.9f, 60}, {4, 130}},
    {{0, 30}, {.6f, 42}, {1.1f, 54}, {1.8f, 42}, {3.9f, 64}, {4, 130}},
    {{0, 38}, {1.2f, 56}, {1.65f, 68}, {2.1f, 52}, {3.9f, 70}, {4, 130}},
    {{0, 36}, {.7f, 56}, {1.4f, 79}, {1.85f, 32}, {3.9f, 60}, {4, 130}},
}, up_curve[SW_KINDS][6] = {
    {{0, 26}, {1.0f, 33}, {2.0f, 40}, {3.0f, 47}, {3.9f, 55}, {4, 130}},
    {{0, 24}, {.5f, 38}, {1.2f, 32}, {2.0f, 36}, {3.9f, 56}, {4, 130}},
    {{0, 28}, {.6f, 41}, {1.1f, 33}, {2.1f, 44}, {3.9f, 61}, {4, 130}},
    {{0, 28}, {.9f, 20}, {1.25f, 58}, {1.9f, 40}, {3.9f, 54}, {4, 130}},
};
float sw_force(int kind, float x, bool down)
{
    const point_t *c = down ? down_curve[kind] : up_curve[kind];
    x = clamp(x, 0, 4);
    for (int i = 1; i < 6; i++)
        if (x <= c[i].x) return c[i - 1].f + (c[i].f - c[i - 1].f) * (x - c[i - 1].x) / (c[i].x - c[i - 1].x);
    return c[5].f;
}

unsigned sw_step(sw_t *s, int kind, float finger, float dt)
{
    // The cap is light: its speed is what is left of the finger after the spring, over the grease and the hand.
    unsigned e = 0;
    const int sub = 4;
    dt /= sub;
    for (int i = 0; i < sub; i++)
    {
        // Between the two curves the switch simply stays where it is.
        float press = sw_force(kind, s->x, true), lift = sw_force(kind, s->x, false), want;
        if (finger > press) want = s->x >= 3.999f ? 0 : (finger - press) * 1.75f;   // mm/s for each gf
        else if (finger < lift) want = (finger - lift) * 1.75f;
        else want = 0;
        s->v += (want - s->v) * clamp(dt * 420, 0, 1);
        s->v = clamp(s->v, -190, 240);
        float was = s->x;
        s->x += s->v * dt;
        if (!s->touched && s->x > .06f) { s->touched = true; e |= SW_TOUCHED; }
        float snap = kind == SW_BAR ? 1.55f : 1.95f, back = kind == SW_BAR ? 1.05f : .75f;
        if (!s->snapped && was < snap && s->x >= snap) { s->snapped = true; e |= SW_SNAPPED; }
        if (s->snapped && s->x < back) { s->snapped = false; e |= SW_RETURNED; }
        if (s->x >= 4) { s->x = 4; if (!s->low) { s->low = true; e |= SW_BOTTOM; } return e; }
        if (s->x < 3.6f) s->low = false;
        if (s->x <= 0) { s->x = 0; if (s->touched) { s->touched = false; e |= SW_TOP; } return e; }
    }
    return e;
}

void strap_reset(strap_t *s, const float at[3], float link)
{
    for (int i = 0; i < STRAP_N; i++)
    {
        s->p[i][0] = at[0] + .1f * i; s->p[i][1] = at[1] - link * i; s->p[i][2] = at[2];
        memcpy(s->q[i], s->p[i], sizeof s->q[i]);
    }
}
float strap_step(strap_t *s, const float at[3], float link, float dt)
{
    float fast = 0, g = 700 * dt * dt;
    for (int i = 1; i < STRAP_N; i++)
    {
        float d[3];
        for (int k = 0; k < 3; k++) { d[k] = clamp((s->p[i][k] - s->q[i][k]) * .985f, -.8f, .8f); s->q[i][k] = s->p[i][k]; s->p[i][k] += d[k]; }
        s->p[i][1] -= g;
    }
    memcpy(s->p[0], at, sizeof s->p[0]);
    for (int t = 0; t < 3; t++)
        for (int i = 1; i < STRAP_N; i++)
        {
            float d[3], n = 1e-6f;
            for (int k = 0; k < 3; k++) { d[k] = s->p[i][k] - s->p[i - 1][k]; n += d[k] * d[k]; }
            n = sqrtf(n);
            float e = (n - link) / n;
            float near_ = i == 1 ? 0 : .5f;
            for (int k = 0; k < 3; k++) { s->p[i - 1][k] += d[k] * e * near_; s->p[i][k] -= d[k] * e * (1 - near_); }
        }
    memcpy(s->p[0], at, sizeof s->p[0]);
    for (int i = 2; i < STRAP_N; i++)
    {
        float n = 0;
        for (int k = 0; k < 3; k++) { float d = (s->p[i][k] - s->q[i][k]) - (s->p[i - 1][k] - s->q[i - 1][k]); n += d * d; }
        if (n > fast) fast = n;
    }
    return sqrtf(fast) / dt;
}

static float rnd(snow_t *s) { s->seed = s->seed * 1664525u + 1013904223u; return (float)(int32_t)(s->seed >> 8 & 0xFFFF) / 32768.f - 1; }
float snow_ground(float r2) { return -1.68f - r2 * .075f; }
void snow_reset(snow_t *s)
{
    memset(s, 0, sizeof *s);
    s->seed = 70;
    for (int i = 0; i < FLAKES; i++)
    {
        float x, z;
        do { x = rnd(s) * 1.9f; z = rnd(s) * 1.9f; } while (x * x + z * z > 3.4f);
        s->p[i][0] = x; s->p[i][2] = z; s->p[i][1] = snow_ground(x * x + z * z) + .03f;
    }
    s->bubble[1] = 2.5f;
}
void snow_step(snow_t *s, const float down[3], const float spin[3], float jolt, float dt)
{
    // Seen from the glass, still water turns the other way. It catches up in about a second.
    float rel[3], k = clamp(dt * .9f, 0, 1), n = 0;
    for (int i = 0; i < 3; i++) { s->water[i] += (spin[i] - s->water[i]) * k; rel[i] = clamp(s->water[i] - spin[i], -9, 9); n += rel[i] * rel[i]; }
    s->swirl += (jolt * 1.6f + sqrtf(n) * .8f - s->swirl * .55f) * dt * 2.0f;
    s->swirl = clamp(s->swirl, 0, 9);
    float mix = s->swirl * 1.5f; bool lift = s->swirl > .5f; k = clamp(dt * 4, 0, 1);
    for (int i = 0; i < FLAKES; i++)
    {
        float *p = s->p[i], v[3], r2 = p[0] * p[0] + p[2] * p[2], g = snow_ground(r2);
        bool lying = p[1] < g + .06f && down[1] < -.5f;
        if (lying && !lift) continue;                         // it stays where it fell
        float sink = .34f + (i & 7) * .03f, *e = s->eddy[i];  // 8 mm/s in a globe of 8 cm, big flakes faster
        for (int j = 0; j < 3; j++) e[j] += (rnd(s) * mix * 3.2f - e[j]) * k;
        v[0] = rel[1] * p[2] - rel[2] * p[1] + down[0] * sink + e[0];
        v[1] = rel[2] * p[0] - rel[0] * p[2] + down[1] * sink + e[1] + (lying ? mix * .9f : 0);
        v[2] = rel[0] * p[1] - rel[1] * p[0] + down[2] * sink + e[2];
        for (int j = 0; j < 3; j++) p[j] += v[j] * dt;
        float r = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
        if (r > GLOBE_IN * GLOBE_IN) { r = GLOBE_IN / sqrtf(r); p[0] *= r; p[1] *= r; p[2] *= r; }
        g = snow_ground(p[0] * p[0] + p[2] * p[2]);
        if (p[1] < g + .03f) p[1] = g + .03f;
    }
    // the air that was left in when it was filled: it runs along the glass to the highest place
    float out = 0, *b = s->bubble;
    for (int j = 0; j < 3; j++) { s->bv[j] += (-down[j] * 26 - s->bv[j] * 3.2f + (rel[(j + 1) % 3] * b[(j + 2) % 3] - rel[(j + 2) % 3] * b[(j + 1) % 3]) * 1.2f) * dt; b[j] += s->bv[j] * dt; out += b[j] * b[j]; }
    out = sqrtf(out) + 1e-6f;
    float along = 0;
    for (int j = 0; j < 3; j++) { b[j] *= 2.66f / out; along += s->bv[j] * b[j] / 2.66f; }
    for (int j = 0; j < 3; j++) s->bv[j] -= along * b[j] / 2.66f;
    if (b[1] < -1.2f) { b[1] = -1.2f; if (s->bv[1] < 0) s->bv[1] = 0; }
}
int snow_lying(const snow_t *s)
{
    int n = 0;
    for (int i = 0; i < FLAKES; i++) n += s->p[i][1] < snow_ground(s->p[i][0] * s->p[i][0] + s->p[i][2] * s->p[i][2]) + .06f;
    return n;
}

// ---------------------------------------------------------------------------
// The drawer: circles against circles and walls

static int circles(const heap_thing_t *t, float at[3][2])
{
    if (t->half <= 0) { at[0][0] = t->x; at[0][1] = t->y; return 1; }
    const float c = cosf(t->a) * t->half, s = sinf(t->a) * t->half;
    at[0][0] = t->x - c; at[0][1] = t->y - s;
    at[1][0] = t->x + c; at[1][1] = t->y + s;
    if (t->half < t->r * 1.2f) return 2;
    at[2][0] = t->x; at[2][1] = t->y;
    return 3;
}

// One push at a point: moves and turns, as a rod of that size would.
static void shove(heap_thing_t *t, float px, float py, float ix, float iy)
{
    if (t->held) return;
    const float k = t->r + t->half, turn = 2.f / (k * k * t->heavy);
    t->vx += ix / t->heavy;
    t->vy += iy / t->heavy;
    t->w += ((px - t->x) * iy - (py - t->y) * ix) * turn;
}

static void knock(heap_hit_t *hit, int *n, int max, int a, int b, float hard)
{
    for (int i = 0; i < *n; i++)
        if (hit[i].a == a && hit[i].b == b) { if (hard > hit[i].hard) hit[i].hard = hard; return; }
    if (*n < max) hit[(*n)++] = (heap_hit_t){a, b, hard};
}

int heap_step(heap_thing_t *t, int n, float wide, float high, const float pull[2], heap_hit_t *hit, int max, float dt)
{
    int hits = 0;
    for (int i = 0; i < n; i++)
    {
        heap_thing_t *o = &t[i];
        if (!o->held)
        {
            // Wood under it: sliding costs about 0.3 g, and a slow thing stays where it is.
            const float slip = 290 * dt, push = sqrtf(pull[0] * pull[0] + pull[1] * pull[1]);
            o->vx += pull[0] * dt;
            o->vy += pull[1] * dt;
            const float v = sqrtf(o->vx * o->vx + o->vy * o->vy);
            if (v <= slip) { if (push < 290) o->vx = o->vy = 0; }
            else { o->vx -= o->vx / v * slip; o->vy -= o->vy / v * slip; }
            const float turn = slip * 1.5f / (o->r + o->half);
            o->w = o->w > turn ? o->w - turn : o->w < -turn ? o->w + turn : 0;
            o->vx = clamp(o->vx, -120, 120);
            o->vy = clamp(o->vy, -120, 120);
            o->w = clamp(o->w, -20, 20);
        }
        o->x += o->vx * dt;
        o->y += o->vy * dt;
        o->a += o->w * dt;
        if (o->a > 3.14159265f) o->a -= 6.2831853f;
        if (o->a < -3.14159265f) o->a += 6.2831853f;
    }
    for (int i = 0; i < n; i++)
    {
        float p[3][2];
        const int np = circles(&t[i], p);
        for (int j = i + 1; j < n; j++)
        {
            const float reach = t[i].r + t[i].half + t[j].r + t[j].half, dx = t[j].x - t[i].x, dy = t[j].y - t[i].y;
            if (dx > reach || dx < -reach || dy > reach || dy < -reach) continue;
            float q[3][2];
            const int nq = circles(&t[j], q);
            for (int a = 0; a < np; a++)
                for (int b = 0; b < nq; b++)
                {
                    float x = q[b][0] - p[a][0], y = q[b][1] - p[a][1];
                    const float rr = t[i].r + t[j].r, d2 = x * x + y * y;
                    if (d2 >= rr * rr) continue;
                    const float d = sqrtf(d2) + 1e-5f, deep = rr - d;
                    x /= d; y /= d;
                    const float cx = p[a][0] + x * t[i].r, cy = p[a][1] + y * t[i].r;
                    const float ma = t[i].held ? 0 : 1 / t[i].heavy, mb = t[j].held ? 0 : 1 / t[j].heavy, m = ma + mb;
                    if (m <= 0) continue;
                    const float out = deep * .35f / m;
                    t[i].x -= x * out * ma; t[i].y -= y * out * ma;
                    t[j].x += x * out * mb; t[j].y += y * out * mb;
                    const float vx = t[j].vx - t[j].w * (cy - t[j].y) - t[i].vx + t[i].w * (cy - t[i].y);
                    const float vy = t[j].vy + t[j].w * (cx - t[j].x) - t[i].vy - t[i].w * (cx - t[i].x), v = vx * x + vy * y;
                    if (v >= 0) continue;
                    const float f = -v * (v < -6 ? 1.25f : 1.f) / m * .75f;
                    shove(&t[i], cx, cy, -x * f, -y * f);
                    shove(&t[j], cx, cy, x * f, y * f);
                    if (v < -4) knock(hit, &hits, max, i, j, -v);
                }
        }
        // the four walls, from where the others have pushed it
        circles(&t[i], p);
        for (int a = 0; a < np; a++)
            for (int k = 0; k < 2; k++)
            {
                const float room = (k ? high : wide) - t[i].r, at = p[a][k];
                if (at <= room && at >= -room) continue;
                const float s = at > 0 ? 1.f : -1.f, deep = at * s - room;
                if (k) t[i].y -= s * deep; else t[i].x -= s * deep;
                const float cx = p[a][0], cy = p[a][1];
                const float v = (k ? t[i].vy + t[i].w * (cx - t[i].x) : t[i].vx - t[i].w * (cy - t[i].y)) * s;
                if (v <= 0) continue;
                const float f = v * (v > 6 ? 1.3f : 1.f) * t[i].heavy * .75f;
                shove(&t[i], cx, cy, k ? 0 : -s * f, k ? -s * f : 0);
                if (v > 4) knock(hit, &hits, max, i, -1, v);
            }
        // Whatever happened, it stays in the drawer.
        if (!(t[i].x < wide && t[i].x > -wide)) { t[i].x = t[i].x > 0 ? wide - t[i].r : t[i].r - wide; t[i].vx = 0; }
        if (!(t[i].y < high && t[i].y > -high)) { t[i].y = t[i].y > 0 ? high - t[i].r : t[i].r - high; t[i].vy = 0; }
    }
    return hits;
}
