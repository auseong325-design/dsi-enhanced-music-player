// The stylus for drawing: every reading of the ARM7 ring in order, in
// sixteenths of a pixel, as a curve through them (pen_curve.h). Falls back to
// one position per frame if the ring stays silent.
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "pen_curve.h"
#include "pen_ipc.h"

enum { QUEUE = 128 };

static pen_sample_t queue[QUEUE];
static unsigned head, tail;
static bool on, down, ready, skipping;  // skipping: the rest of a touch that a button took
static int idle;
static pen_curve_t curve;
static unsigned lost, quiet;
static bool legacy;

static void push(int x, int y, bool d, bool start)
{
    if (head - tail == QUEUE) { tail++; lost++; }
    queue[head++ % QUEUE] = (pen_sample_t){x, y, d, start};
}

#ifndef MUSIC_UI_TEST
static pen_ring_t shared __attribute__((aligned(32)));
static uint32_t seen;
static int32_t scale[2], offset[2];

static void calibrate(void)
{
    const int32_t raw1[2] = {PersonalData->calX1, PersonalData->calY1}, raw2[2] = {PersonalData->calX2, PersonalData->calY2};
    const int32_t px1[2] = {PersonalData->calX1px, PersonalData->calY1px}, px2[2] = {PersonalData->calX2px, PersonalData->calY2px};
    for (int i = 0; i < 2; i++)
    {
        int32_t d = raw2[i] - raw1[i];
        scale[i] = d ? ((px2[i] - px1[i]) << 16) / d : 0;                       // Q16 pixels a step
        offset[i] = ((px1[i] + px2[i]) << 3) - (int32_t)(((int64_t)(raw1[i] + raw2[i]) * scale[i]) >> 13);  // Q4
    }
}

static int fine(int i, int r, int px)
{
    int q = (int)(((int64_t)r * scale[i]) >> 12) + offset[i];
    // The whole pixel comes from the system's own calibration. Trust the
    // finer value only where both agree.
    int d = q - (px * 16 + 8);
    return d < -24 || d > 24 ? px * 16 + 8 : q;
}

static void drain(void)
{
    const pen_ring_t *r = memUncached(&shared);
    uint32_t h = r->head;
    if (h - seen > PEN_RING - 4) { lost += h - seen - (PEN_RING - 4); seen = h - (PEN_RING - 4); }
    if (h == seen) { quiet++; return; }
    quiet = 0;
    curve.per = r->per;
    while (seen != h)
    {
        const volatile pen_raw_t *s = &r->s[seen++ % PEN_RING];
        down = s->px & PEN_DOWN;
        if (down) pen_curve_add(&curve, fine(0, s->rawx, s->px & 255), fine(1, s->rawy, s->py), s->px & PEN_FAINT, push);
        else pen_curve_lift(&curve, push);
    }
}

static void ring(bool start)
{
    if (start)
    {
        memset(&shared, 0, sizeof(shared));
        DC_FlushRange(&shared, sizeof(shared));
        seen = 0;
        calibrate();
    }
    fifoSendValue32(PEN_FIFO_CHANNEL, start ? (uint32_t)&shared : 0);
}
#else
static void drain(void) { quiet = 99; }
static void ring(bool start) { legacy = start; }
#endif

void pen_start(void)
{
    if (on) return;
    head = tail = lost = quiet = 0;
    down = legacy = ready = skipping = false;
    curve = (pen_curve_t){.per = 1};
    on = true;
    ring(true);
}

void pen_stop(void)
{
    if (!on) return;
    ring(false);
    on = false;
}

void pen_frame(const pad_t *p)
{
    if (!on) return;
    if (p->touch) idle = 0;
    else if (skipping && ++idle > 4) skipping = false;
    // The touch that opened the page is not a stroke.
    if (!ready && (p->tap || !p->touch)) ready = !p->lift;
    if (!legacy)
    {
        drain();
        if (!ready) { tail = head; down = false; curve.n = 0; }
        // No line stays open without a stylus.
        if (!p->touch && down && quiet > 4) { pen_curve_lift(&curve, push); down = false; }
        if (p->touch && quiet > 4) legacy = true;
        else return;
    }
    if (!ready) return;
    if (p->touch)
    {
        push(p->x * 16 + 8, p->y * 16 + 8, true, !down);
        down = true;
    }
    else if (down)
    {
        push(p->x * 16 + 8, p->y * 16 + 8, false, false);
        down = false;
    }
}

bool pen_next(pen_sample_t *s)
{
    while (tail != head)
    {
        *s = queue[tail++ % QUEUE];
        if (!skipping) return true;
        if (!s->down) skipping = false;
    }
    return false;
}

void pen_skip(const pad_t *p)
{
    if (!on) return;
    if (p->touch) skipping = true;
    pen_frame(p);
    pen_sample_t s;
    while (skipping && pen_next(&s)) {}
}

unsigned pen_lost(void) { return lost; }
