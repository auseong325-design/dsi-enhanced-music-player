#include <math.h>
#include "phys_floppy.h"

slide_hit_t slide_step(slide_t *s, float pull, float dt)
{
    slide_hit_t hit = {0, 0};
    if (s->held)
    {
        // The finger is much stronger than the spring, but not faster than a hand.
        float to = s->hand < 0 ? 0 : s->hand > SLIDE_MAX ? SLIDE_MAX : s->hand, v = (to - s->x) / dt * .5f;
        v = v > 110 ? 110 : v < -110 ? -110 : v;
        s->x += v * dt;
        if (s->x > SLIDE_MAX - .012f && s->v > 6 && v > 0) hit.open = v > s->v ? v : s->v;
        if (s->x < .012f && s->v < -6 && v < 0) hit.shut = v < s->v ? -v : -s->v;
        s->v = hit.open > 0 || hit.shut > 0 ? 0 : v;
        return hit;
    }
    if (s->x <= 0 && s->v == 0 && pull < SLIDE_PUSH) return hit;
    // It is home within a few steps: each is taken in four.
    dt *= .25f;
    for (int i = 0; i < 4; i++)
    {
        const float rub = s->v > 0 ? SLIDE_RUB : s->v < 0 ? -SLIDE_RUB : 0;
        s->v += (pull - SLIDE_PUSH - SLIDE_RATE * s->x - rub) * dt;
        s->x += s->v * dt;
        if (s->x < 0)
        {
            if (-s->v > hit.shut) hit.shut = -s->v;
            s->x = 0;
            s->v = s->v > -14 ? 0 : s->v * -.24f;
        }
        else if (s->x > SLIDE_MAX)
        {
            if (s->v > hit.open) hit.open = s->v;
            s->x = SLIDE_MAX;
            s->v *= -.2f;
        }
    }
    return hit;
}

void film_step(film_t *f, bool held, float by, float dt)
{
    if (held)
    {
        f->a += by;
        f->w += (by / dt - f->w) * .2f;
    }
    else if (f->w != 0)
    {
        // The fleece brakes it dry, the air hardly.
        const float k = 16 * dt + fabsf(f->w) * 1.1f * dt;
        f->w = f->w > k ? f->w - k : f->w < -k ? f->w + k : 0;
        f->a += f->w * dt;
    }
    if (f->w > 60) f->w = 60;
    if (f->w < -60) f->w = -60;
    if (fabsf(f->a) > 6.2831853f) f->a = fmodf(f->a, 6.2831853f);
}

static unsigned dice(head_t *h, unsigned n) { h->seed = h->seed * 1664525u + 1013904223u; return (h->seed >> 16) % n; }

void head_start(head_t *h, uint32_t seed)
{
    // First of all back to track 0, wherever the last disk left it.
    *h = (head_t){.track = 0, .left = 24, .wait = .42f, .seed = seed};
    h->track = 12 + (int)dice(h, 30);
}

int head_step(head_t *h, float dt)
{
    if (!h->left) return HEAD_DONE;
    h->wait -= dt;
    if (h->wait > 0) return HEAD_STAYS;
    const int was = h->track;
    h->left--;
    if (h->left == 23) h->track = 0;
    else if (h->left == 22) h->track = 18;                              // the directory in the middle, on some systems
    else if (dice(h, 5) == 0) h->track = (int)dice(h, 80);
    else h->track += h->track < 79 ? 1 : -1;
    h->far = h->track > was ? h->track - was : was - h->track;
    if (!h->left) { h->wait = 0; return HEAD_DONE; }
    // One turn of the disk is 0.2 s: a side or both of a track, then on.
    h->wait += .003f * h->far + (dice(h, 3) ? .2f : .4f) - .05f * dice(h, 2);
    return h->far > 1 ? HEAD_SEEK : h->far == 1 ? HEAD_STEP : HEAD_STAYS;
}
