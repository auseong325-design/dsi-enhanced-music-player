// The event stream: writing.
#include <stdlib.h>
#include <string.h>
#include "seq.h"

static bool room(seq_t *q, uint32_t n)
{
    if (q->failed) return false;
    if (q->count || q->room - q->size >= n) return true;
    uint32_t more = q->room + q->room / 2 + n + 4096;
    uint8_t *data = realloc(q->data, more);
    if (!data) return !(q->failed = true);
    q->data = data;
    q->room = more;
    return true;
}

static void byte(seq_t *q, unsigned v)
{
    if (!q->count) q->data[q->size] = v;
    q->size++;
}

static bool begin(seq_t *q, uint64_t frame, uint32_t bytes)
{
    if (!room(q, bytes + 6)) return false;
    uint64_t delta = frame > q->now ? frame - q->now : 0;
    if (delta > 0x7fffffff) delta = 0x7fffffff;
    q->now += delta;
    for (; delta > 127; delta >>= 7) byte(q, (delta & 127) | 128);
    byte(q, delta);
    return true;
}

void seq_put(seq_t *q, uint64_t frame, unsigned kind, unsigned channel, unsigned a, unsigned b)
{
    if (!begin(q, frame, 3)) return;
    byte(q, kind << 5 | channel);
    byte(q, a);
    if (kind == EV_ON || kind == EV_CC || kind == EV_BEND || kind == EV_POLY) byte(q, b);
    if (kind == EV_ON)
    {
        q->notes++;
        q->channels |= 1u << channel;
    }
    if (kind == EV_ON || kind == EV_OFF) q->end = q->now;
}

void seq_exclusive(seq_t *q, uint64_t frame, unsigned port, const uint8_t *p, unsigned n)
{
    // Longer ones are bulk dumps that no part of the synthesizer reads.
    if (n < 4 || n > 127 || !begin(q, frame, n + 2)) return;
    byte(q, EV_SYSTEM << 5 | SYS_EXCLUSIVE);
    byte(q, port << 7 | n);
    for (unsigned i = 0; i < n; i++) byte(q, p[i]);
}

void seq_loop(seq_t *q, uint64_t frame)
{
    if (q->looped || q->back || !begin(q, frame, 1)) return;
    byte(q, EV_SYSTEM << 5 | SYS_LOOP);
    q->looped = true;
    q->loop_at = q->size;
    q->loop_start = q->now;
}

void seq_back(seq_t *q, uint64_t frame, unsigned passes)
{
    if (q->back || !frame) return;
    // Without a start the loop is the whole song.
    q->looped = true;
    if (!begin(q, frame, 2)) return;
    byte(q, EV_SYSTEM << 5 | SYS_BACK);
    byte(q, passes);
    q->back = true;
    q->passes = passes;
    q->loop_end = q->now;
}

void seq_finish(seq_t *q, uint64_t frame)
{
    if (!begin(q, frame, 1)) return;
    byte(q, EV_SYSTEM << 5 | SYS_END);
    if (!q->count && q->room > q->size)
    {
        uint8_t *data = realloc(q->data, q->size);
        if (data) q->data = data;
        q->room = q->size;
    }
}
