#include "phys_lie.h"

roll_hit_t roll_step(roll_t *s, float dt)
{
    roll_hit_t hit = {0, 0, false};
    const float was = s->a;
    if (s->held)
    {
        // The cam pulls away from the middle: the screen hangs back a little, then runs ahead of the thumb.
        const float side = s->a > ROLL_OVER ? 1.f : -1.f, room = s->a > ROLL_OVER ? ROLL_LIE - s->a : s->a;
        float want = s->hand + side * (room < 12 ? room * .5f : 6.f);
        want = want < 0 ? 0 : want > ROLL_LIE ? ROLL_LIE : want;
        float v = (want - s->a) * 38.f;
        v = v < -900 ? -900 : v > 900 ? 900 : v;
        s->w += (v - s->w) * (dt * 70 > 1 ? 1 : dt * 70);
        s->drive = 0;
    }
    else if (s->drive && (s->drive > 0 ? s->a < ROLL_OVER + 2 : s->a > ROLL_OVER - 2))
        s->w += (s->drive * 430.f - s->w) * (dt * 30 > 1 ? 1 : dt * 30);    // a thumb pushes it past the middle
    else
    {
        s->drive = 0;
        s->w += ((s->a > ROLL_OVER ? 5200.f : -5200.f) - s->w * 3.f) * dt;
    }
    s->a += s->w * dt;
    if (s->a <= 0 || s->a >= ROLL_LIE)
    {
        const float into = s->a <= 0 ? -s->w : s->w;        // towards the stop
        if (into > 25) *(s->a <= 0 ? &hit.up : &hit.lie) = into;
        s->a = s->a <= 0 ? 0 : ROLL_LIE;
        if (!(s->drive && into < 0)) s->w = into > 240 && !s->held ? -s->w * .13f : 0;
    }
    hit.over = (was <= ROLL_OVER) != (s->a <= ROLL_OVER);
    return hit;
}
