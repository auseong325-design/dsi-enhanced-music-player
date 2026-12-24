#include "toy.h"

void body_set(body_t *b, rot_t home)
{
    *b = (body_t){0};
    b->r = b->home = home;
}

void body_down(body_t *b, int x, int y)
{
    b->held = true;
    b->homing = b->loose = false;
    memset(b->past, 0, sizeof(b->past));
    b->px = x;
    b->py = y;
    b->to[0] = b->at[0];
    b->to[1] = b->at[1];
    b->move[0] = b->move[1] = 0;
}

void body_move(body_t *b, int x, int y)
{
    if (!b->held) return;
    // A finger laid on it does not turn it yet: four dots, and they are not made up for.
    if (!b->loose)
    {
        if (abs(x - b->px) + abs(y - b->py) < 4) return;
        b->loose = true;
        b->px = x;
        b->py = y;
    }
    b->move[0] += x - b->px;
    b->move[1] += y - b->py;
    b->to[0] = clampf(b->to[0] + (x - b->px) * .022f, -1.5f, 1.5f);
    b->to[1] = clampf(b->to[1] - (y - b->py) * .022f, -1.2f, 1.2f);
    b->px = x;
    b->py = y;
}

void body_up(body_t *b)
{
    if (b->held)
    {
        // The lift is noticed some 25 ms late, and the last positions before it are the least
        // certain: the toy goes on as it turned before that.
        float w[2] = {0, 0};
        for (int i = 8; i < 16; i++)
            for (int k = 0; k < 2; k++) w[k] += b->past[(b->turn - i) & 15][k] / 8;
        for (int k = 0; k < 2; k++) b->w[k] = b->loose ? clampf(w[k] * .85f, -8, 8) : 0;
    }
    b->held = false;
    b->to[0] = b->to[1] = 0;
}

void body_tilt(body_t *b, unsigned held)
{
    const float k = 7 / 60.f;
    if (held & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN)) b->homing = false;
    if (held & KEY_LEFT) b->w[1] -= k;
    if (held & KEY_RIGHT) b->w[1] += k;
    if (held & KEY_UP) b->w[0] -= k;
    if (held & KEY_DOWN) b->w[0] += k;
}

void body_nod(body_t *b, int axis, float speed) { b->nod_w[axis] = clampf(b->nod_w[axis] + speed, -6, 6); }

void body_step(body_t *b)
{
    if (b->held)
    {
        // The surface follows the finger: 0.0105 radians a dot. A little lag takes the steps of the panel out.
        const float k = .30f, gx = b->move[1] * .0105f / DT, gy = b->move[0] * .0105f / DT;
        b->w[0] += (gx - b->w[0]) * k;
        b->w[1] += (gy - b->w[1]) * k;
        b->w[2] *= .9f;
        b->past[b->turn & 15][0] = b->w[0];
        b->past[b->turn++ & 15][1] = b->w[1];
        b->move[0] = clampf(b->move[0] - b->w[1] * DT / .0105f, -60, 60);
        b->move[1] = clampf(b->move[1] - b->w[0] * DT / .0105f, -60, 60);
    }
    else if (b->homing)
    {
        float e[3], n = 0;
        rot_home(&b->r, &b->home, e);
        for (int i = 0; i < 3; i++)
        {
            b->w[i] += (clampf(e[i] * 13, -11, 11) - b->w[i]) * .075f;
            n += e[i] * e[i] + b->w[i] * b->w[i] * .001f;
        }
        if (n < 1e-5f)
        {
            b->homing = false;
            b->r = b->home;
            b->w[0] = b->w[1] = b->w[2] = 0;
        }
    }
    else
    {
        const float s = fabsf(b->w[0]) + fabsf(b->w[1]) + fabsf(b->w[2]), k = 1 - DT * (s > 1 ? 1.7f : 4.f);
        for (int i = 0; i < 3; i++) b->w[i] *= k;
    }
    rot_spin(&b->r, b->w, DT);
    for (int i = 0; i < 3; i++)
        if (b->nod[i] != 0 || b->nod_w[i] != 0)
        {
            b->nod_w[i] += (-900 * b->nod[i] - 26 * b->nod_w[i]) * DT;
            b->nod[i] += b->nod_w[i] * DT;
            if (fabsf(b->nod[i]) < 1e-4f && fabsf(b->nod_w[i]) < 1e-2f) b->nod[i] = b->nod_w[i] = 0;
        }
    float g[3] = {0, -912, -353}, rough = 0;
    for (int i = 0; i < 2; i++)
    {
        const float a = (b->to[i] - b->at[i]) * 900 - b->v[i] * 42;
        b->v[i] += a * DT;
        b->at[i] += b->v[i] * DT;
        b->acc[i] += (a - b->acc[i]) * .5f;
        g[i] -= b->acc[i] * 2.2f;                           // a wrist moves more than the picture shows
        rough += fabsf(b->acc[i]);
    }
    rough = rough * .006f + (b->held ? (fabsf(b->w[0]) + fabsf(b->w[1])) * .12f : 0);
    if (rough > 12) rough = 12;
    b->jolt += (rough - b->jolt) * (rough > b->jolt ? .2f : .015f);
    const float *m = b->r.m;
    for (int c = 0; c < 3; c++) b->pull[c] = m[c] * g[0] + m[3 + c] * g[1] + m[6 + c] * g[2];
}

mt body_mt(const body_t *b, float x, float y, float z)
{
    rot_t r = b->r;
    if (b->nod[0] != 0 || b->nod[1] != 0 || b->nod[2] != 0) rot_spin(&r, b->nod, 1);
    return mt_rot(&r, b->at[0] + x, b->at[1] + y, z);
}
