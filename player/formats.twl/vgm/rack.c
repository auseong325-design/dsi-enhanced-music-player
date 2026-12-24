#include <string.h>
#include "rack.h"

void rack_stream(rack_t *r, unit_t *u, stream_t *s, uint32_t rate, uint32_t out_rate, bool stereo, uint32_t gain)
{
    u->lead = u;
    u->gain = gain;
    u->stream = s;
    stream_init(s, rate, out_rate, stereo, gain);
    if (u->ops->init != fm_ops.init) return;
    for (unit_t *o = r->units; o < u; o++)
    {
        if (o->ops->init != u->ops->init || o->gain != gain || !o->stream || o->next) continue;
        if (o->stream->stereo != stereo || o->stream->up != s->up || o->stream->down != s->down) continue;
        o->next = u;
        u->lead = o->lead;
        u->stream = o->stream;
        return;
    }
}

// The chip that a stream counts with.
static inline bool leads(const unit_t *u) { return u->stream && u->lead == u; }

static void render(rack_t *r, unit_t *u, int n)
{
    if (n <= 0) return;
    // The stack is fast memory: the busiest buses are there.
    int32_t fast[STREAM_CHUNK], *bus[BUSES] = {fast};
    int most = u->ops->sides ? SIDE_CHUNK : STREAM_CHUNK;
    for (int k = 1; k < BUSES; k++) bus[k] = r->bus[k - 1];
    if (u->ops->sides) bus[0] = bus[1], bus[1] = fast, bus[2] = fast + SIDE_CHUNK;
    if (u->ops->sides || n > STREAM_CHUNK) memset(fast, 0, sizeof(fast));
    else memset(fast, 0, n * sizeof(fast[0]));
    while (n > 0)
    {
        int count = n < most ? n : most;
        unsigned used = 0;
        for (unit_t *o = u; o; o = o->next) used |= o->ops->render(o->state, bus, count);
        stream_put(u->stream, bus, used, count);
        for (int k = 0; k < 3; k++)
            if (used >> k & 1) memset(bus[k], 0, count * sizeof(bus[k][0]));
        n -= count;
    }
}

void rack_sync(rack_t *r, unit_t *u, uint32_t t, bool sound)
{
    if (!u->stream)
    {
        if (t > u->at) u->ops->run(u->state, sound ? r->mix : NULL, u->at, t), u->at = t;
        return;
    }
    if (!sound)
    {
        int n = stream_skip(u->stream, t);
        if (n) for (u = u->lead; u; u = u->next) u->ops->skip(u->state, n);
        return;
    }
    render(r, u->lead, stream_until(u->stream, t));
}

void rack_run(rack_t *r, int n, bool sound)
{
    uint32_t end = (uint32_t)n << STEP_TIME;
    for (int i = 0; i < r->count; i++)
    {
        unit_t *u = r->units + i;
        if (!u->stream) rack_sync(r, u, end, sound), u->at = 0;
        else if (!leads(u)) continue;
        else if (!sound) rack_sync(r, u, end, false), stream_pass(u->stream, n);
        else render(r, u, stream_need(u->stream, n));
    }
}

void rack_mix(rack_t *r, int16_t (*out)[2], int n)
{
    int32_t lr[MIX_PART][2];
    for (int at = 0; at < n; at += MIX_PART)
    {
        int part = n - at < MIX_PART ? n - at : MIX_PART;
        memset(lr, 0, sizeof(lr));
        for (int i = 0; i < r->count; i++)
            if (leads(r->units + i)) stream_mix(r->units[i].stream, lr, part);
        mix_sum(r->mix, (const int32_t (*)[2])lr, out[at], at, part);
    }
    for (int i = 0; i < r->count; i++)
        if (leads(r->units + i)) stream_end(r->units[i].stream);
    mix_next(r->mix, n);
}

void rack_keep(const rack_t *r, uint16_t *have)
{
    for (int i = 0; i < r->count; i++)
        if (leads(r->units + i)) have[i] = r->units[i].stream->have;
}

void rack_seek(rack_t *r, uint64_t frame, const uint16_t *have)
{
    for (int i = 0; i < r->count; i++)
        if (leads(r->units + i)) stream_seek(r->units[i].stream, frame, have[i]);
}

void rack_clear(rack_t *r)
{
    memset(r->mix, 0, sizeof(*r->mix));
    memset(r->mean, 0, sizeof(r->mean));
    for (int i = 0; i < r->count; i++)
        if (leads(r->units + i)) stream_clear(r->units[i].stream);
}

void rack_settle(rack_t *r, const int16_t (*block)[2], int done)
{
    // The levels of the step chips start anywhere: what the DC filter has left
    // after half the time follows from the mean.
    for (int i = 0; i < MIX_FRAMES; i++) r->mean[0] += block[i][0], r->mean[1] += block[i][1];
    if (r->steps && done == WARM / 2)
        for (int k = 0; k < 2; k++) r->mix->dc[k] += r->mean[k] / (WARM / 2) * (6 << STEP_GAIN) / 10;
}

unsigned rack_levels(const rack_t *r, uint8_t level[DECODER_LEVELS])
{
    unsigned n = 0;
    for (int i = 0; i < r->count && n + MAX_VOICES <= DECODER_LEVELS; i++)
        if (r->units[i].ops->levels) n += r->units[i].ops->levels(r->units[i].state, level + n);
    return n;
}
