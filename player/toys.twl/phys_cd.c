#include <math.h>
#include "phys_cd.h"

cover_hit_t cover_step(cover_t *s, float dt)
{
    cover_hit_t hit = {0, 0, false};
    if (s->held)
    {
        const float to = s->hand < 0 ? 0 : s->hand > COVER_STOP ? COVER_STOP : s->hand;
        // Two tongues sit in two notches: a little push does not open it.
        if (s->a <= 0 && to < 6) { s->w = 0; return hit; }
        if (s->a <= 0) hit.loose = true;
        float w = (to - s->a) / dt * .3f;
        w = w > 900 ? 900 : w < -900 ? -900 : w;
        const float was = s->a;
        s->a += w * dt;
        if (s->a < 2.5f && w < 0) { hit.shut = -w > 60 ? -w : 60; s->a = 0; w = 0; }
        if (s->a > COVER_STOP - .4f && was <= COVER_STOP - .4f && w > 20) hit.stop = w;
        s->w = w;
        return hit;
    }
    if (s->a <= 0 || (s->w == 0 && s->a >= COVER_STOP)) { s->w = 0; return hit; }
    // Gravity on a pane of 14 cm, the dry friction of its two pins, and the air that has to get out before it is shut.
    const float c = cosf(s->a * .01745329f), pull = -3000 * c, rub = 1500, air = s->a < 14 ? 9.f : 1.6f;
    float w = s->w + pull * dt;
    const float less = (rub + fabsf(s->w) * air) * dt;
    if (s->w == 0 && fabsf(pull) <= rub) return hit;
    w = w > less ? w - less : w < -less ? w + less : 0;
    s->w = w;
    s->a += w * dt;
    if (s->a <= 0) { hit.shut = -w; s->a = 0; s->w = 0; }
    else if (s->a >= COVER_STOP)
    {
        hit.stop = w;
        s->a = COVER_STOP;
        s->w = w > 60 ? -w * .16f : 0;
    }
    return hit;
}

void top_push(top_t *s, float w)
{
    w = w > 90 ? 90 : w < -90 ? -90 : w;
    const float d = fabsf(w - s->w) * .0032f;
    s->nut = s->nut + d > .2f ? .2f : s->nut + d;
    s->w = w;
}

void top_step(top_t *s, bool held, float by, float dt)
{
    if (held)
    {
        s->a += by;
        s->w += (by / dt - s->w) * .12f;
        s->nut *= .985f;
    }
    else if (s->w != 0)
    {
        // The finger rubs evenly, the air more the faster it goes.
        const float less = (1.1f + fabsf(s->w) * .11f) * dt;
        s->w = s->w > less ? s->w - less : s->w < -less ? s->w + less : 0;
        s->a += s->w * dt;
    }
    if (s->w > 90) s->w = 90;
    if (s->w < -90) s->w = -90;
    if (fabsf(s->a) > 6.2831853f) s->a = fmodf(s->a, 6.2831853f);
    // A flat disc nods at twice its own speed; the slow lean goes round the faster, and leans the more, the slower it spins.
    const float w = fabsf(s->w), way = s->w < 0 ? -1 : 1;
    float quick = 2 * w;
    quick = quick > 42 ? 42 : quick;
    s->nut_at += way * quick * dt;
    s->nut -= s->nut * 1.5f * dt;
    s->lean_at += way * (w > .4f ? 13.f / (w + 4) : 0) * dt;
    if (fabsf(s->nut_at) > 6.2831853f) s->nut_at = fmodf(s->nut_at, 6.2831853f);
    if (fabsf(s->lean_at) > 6.2831853f) s->lean_at = fmodf(s->lean_at, 6.2831853f);
    const float lean = held ? 0 : w > .02f ? .035f + .55f / (w + 3) * (w < 1.5f ? w / 1.5f : 1) : .035f;
    const float tx = lean * cosf(s->lean_at) + s->nut * cosf(s->nut_at), ty = lean * sinf(s->lean_at) + s->nut * sinf(s->nut_at);
    const float k = 18 * dt > 1 ? 1 : 18 * dt;
    s->x += (tx - s->x) * k;
    s->y += (ty - s->y) * k;
}

float disc_radius(float s) { return sqrtf(625 + .63662f * (s < 0 ? 0 : s > DISC_END ? DISC_END : s)) * .1f; }
float disc_rpm(float radius) { return 1250.f / (6.2831853f * radius * 10) * 60; }
