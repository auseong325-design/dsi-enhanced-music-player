// Recomposer songs: RCP and R36 (4 byte events), G18 and G36 (6 byte events).
#include <stdlib.h>
#include <string.h>
#include "msynth.h"
#include "seq.h"
#include "synth.h"
#include "tags.h"

enum { NEST = 10, NOTES = 32, TEXT = 256 };
enum { LONGEST = 2 * 3600, SPIN = 20000 };  // Seconds of a song, commands without time

typedef struct {
    const uint8_t *base, *p, *end;  // Track header, next event, end of the events
    const uint8_t *back;            // Return address of a "same measure" reference
    struct { const uint8_t *p, *back; uint32_t tick; int left; } loop[NEST];
    int32_t tick;                   // Of the event at p
    uint32_t spin;
    uint32_t off[NOTES];
    uint8_t key[NOTES], port[NOTES], notes;
    uint8_t depth, channel;         // 0xff: no output
    int16_t shift;
    bool over, muted, played;   // played: went twice through an endless loop
    uint8_t roland[4], yamaha[4];   // Device, model, address high and middle
} track_t;

typedef struct {
    seq_t *q;
    const uint8_t *file, *exclusive;
    unsigned wide;                  // Bytes per event
    unsigned bpm, base;
    tempo_map_t time;
    unsigned now, from, to;         // Beats per minute, and those of a graduation
    uint32_t grad_tick, grad_step, grad_steps;
    track_t track[36];
    unsigned tracks;
} rcp_t;

static void set_tempo(rcp_t *s, uint32_t tick, unsigned bpm)
{
    if (!bpm) bpm = 1;
    s->now = bpm;
    tempo_change(&s->time, tick, ((uint64_t)SYNTH_RATE * 60 << 24) / (bpm * s->base));
}

// The steps of a tempo graduation up to a tick, one per 24th of a beat.
static void graduate(rcp_t *s, uint32_t tick)
{
    while (s->grad_steps)
    {
        uint32_t i = s->grad_step + 2 < s->grad_steps ? s->grad_step + 2 : s->grad_steps;
        uint32_t at = s->grad_tick + i * s->base / 48;
        if (at > tick) return;
        if (at < s->time.tick) at = s->time.tick;
        set_tempo(s, at, s->from + ((int)s->to - (int)s->from) * (int)i / (int)s->grad_steps);
        s->grad_step = i;
        if (i == s->grad_steps) s->grad_steps = 0;
    }
}

static void tempo(rcp_t *s, uint32_t tick, unsigned scale, unsigned slope)
{
    unsigned target = s->bpm * scale / 64;
    if (!slope)
    {
        s->grad_steps = 0;
        set_tempo(s, tick, target);
        return;
    }
    // 255 steps of 1/48 beat for a slope of 1, 30 less for each doubling.
    s->from = s->now;
    s->to = target;
    s->grad_tick = tick;
    s->grad_step = 0;
    s->grad_steps = 255 - ((30 * midi_log2(slope) + 32768) >> 16);
}

static uint64_t frame(const rcp_t *s, uint32_t tick) { return tempo_frame(&s->time, tick); }

// Fills the placeholders of an exclusive message and sends it.
static void exclusive(rcp_t *s, track_t *t, uint32_t tick, const uint8_t *p, unsigned n, unsigned a, unsigned b)
{
    uint8_t out[127];
    unsigned used = 0, sum = 0;
    for (unsigned i = 0; i < n && used < sizeof(out); i++)
    {
        unsigned v = p[i];
        if (v == 0xf7) break;
        if (v == 0x83) { sum = 0; continue; }
        if (v == 0x80) v = a;
        else if (v == 0x81) v = b;
        else if (v == 0x82) v = t->channel & 15;
        else if (v == 0x84) v = (128 - (sum & 127)) & 127;
        if (v & 128) { if (v == 0xf0) continue; return; }
        out[used++] = v;
        sum += v;
    }
    if (t->channel != 0xff && !t->muted) seq_exclusive(s->q, frame(s, tick), t->channel >> 4, out, used);
}

static void note(rcp_t *s, track_t *t, uint32_t tick, int key, unsigned gate, unsigned velocity)
{
    key += t->shift;
    velocity &= 127;
    if (!gate || !velocity || key < 0 || key > 127 || t->channel == 0xff || t->muted) return;
    int slot = -1;
    for (int i = 0; i < t->notes; i++) if (t->key[i] == key) slot = i;
    if (slot < 0)
    {
        if (t->notes == NOTES) return;
        slot = t->notes++;
        t->key[slot] = key;
        t->port[slot] = t->channel;
        seq_put(s->q, frame(s, tick), EV_ON, t->channel, key, velocity);
    }
    // A key that still sounds is tied, not struck again.
    t->off[slot] = tick + gate;
}

static void put(rcp_t *s, track_t *t, uint32_t tick, unsigned kind, unsigned a, unsigned b)
{
    if (t->channel != 0xff && !t->muted) seq_put(s->q, frame(s, tick), kind, t->channel, a & 127, b & 127);
}

// Runs the event at the read position.
static void run(rcp_t *s, track_t *t)
{
    const uint8_t *e = t->p;
    if (e == t->end || e[0] == 0xfe || e[0] == 0xff || ++t->spin > SPIN) { t->over = true; return; }
    unsigned cmd = e[0], st, gt, vel;
    if (s->wide == 4) { st = e[1]; gt = e[2]; vel = e[3]; }
    else { vel = e[1]; st = le16(e + 2); gt = le16(e + 4); }
    uint32_t tick = t->tick > 0 ? t->tick : 0;
    t->p = e + s->wide;
    unsigned a = gt & 127, b = vel & 127;
    if (cmd < 0x80) note(s, t, tick, cmd, gt, vel);
    else switch (cmd)
    {
    case 0x90 ... 0x97:
    {
        const uint8_t *x = s->exclusive + (cmd - 0x90) * 48;
        // The name has 24 characters, 23 in the newer format.
        unsigned skip = s->wide == 6 && x[23] && x[23] != ' ' ? 23 : 24;
        exclusive(s, t, tick, x + skip, 48 - skip, a, b);
        break;
    }
    case 0x98:
    {
        uint8_t text[TEXT];
        unsigned n = 0;
        for (; t->p != t->end && t->p[0] == 0xf7; t->p += s->wide)
            for (unsigned i = s->wide == 4 ? 2 : 1; i < s->wide; i++)
                if (n < TEXT) text[n++] = t->p[i];
        exclusive(s, t, tick, text, n, a, b);
        break;
    }
    case 0xd0: t->yamaha[2] = a; t->yamaha[3] = b; break;
    case 0xd1: t->yamaha[0] = a; t->yamaha[1] = b; break;
    case 0xd2:
    case 0xd3:
    {
        uint8_t x[7] = { 0x43, t->yamaha[0], t->yamaha[1], t->yamaha[2], t->yamaha[3], a, b };
        if (cmd == 0xd3) { x[1] = 0x10; x[2] = 0x4c; }
        exclusive(s, t, tick, x, 7, 0, 0);
        break;
    }
    case 0xdd: t->roland[2] = a; t->roland[3] = b; break;
    case 0xdf: t->roland[0] = a; t->roland[1] = b; break;
    case 0xde:
    {
        uint8_t x[10] = { 0x41, t->roland[0], t->roland[1], 0x12, 0x83, t->roland[2], t->roland[3], a, b, 0x84 };
        exclusive(s, t, tick, x, 10, 0, 0);
        break;
    }
    case 0xe1:
    case 0xe2:
        put(s, t, tick, EV_CC, 0, cmd == 0xe2 ? vel : 0);
        put(s, t, tick, EV_CC, 32, cmd == 0xe1 ? vel : 0);
        put(s, t, tick, EV_PROGRAM, gt, 0);
        break;
    case 0xe6: t->channel = gt - 1 < 32 ? gt - 1 : 0xff; break;
    case 0xe7: if (gt) tempo(s, tick, gt, vel & 255); break;
    case 0xea: put(s, t, tick, EV_PRESSURE, gt, 0); break;
    case 0xeb: put(s, t, tick, EV_CC, gt, vel); break;
    case 0xec: put(s, t, tick, EV_PROGRAM, gt, 0); break;
    case 0xed: if (a + t->shift < 128u) put(s, t, tick, EV_POLY, a + t->shift, vel); break;
    case 0xee: put(s, t, tick, EV_BEND, gt, vel); break;
    }
    if (cmd < 0xf5)
    {
        t->tick += st;
        if (st) t->spin = 0;
        return;
    }
    switch (cmd)    // These have no step time
    {
    case 0xf8:
    {
        if (!t->depth) break;
        unsigned d = t->depth - 1, count = s->wide == 4 ? st : st & 255;
        if (t->loop[d].left < 0)
        {
            // Zero is for ever. Nothing plays in a loop without time.
            t->loop[d].left = count ? (int)count : t->tick == (int32_t)t->loop[d].tick ? 1 : INT32_MAX;
        }
        if (t->loop[d].left > INT32_MAX - 1000 && INT32_MAX - t->loop[d].left == SYNTH_LOOPS - 1) t->played = true;
        if (--t->loop[d].left > 0)
        {
            t->p = t->loop[d].p;
            t->back = t->loop[d].back;
        }
        else t->depth--;
        break;
    }
    case 0xf9:
        if (t->depth < NEST)
        {
            t->loop[t->depth].p = t->p;
            t->loop[t->depth].back = t->back;
            t->loop[t->depth].tick = t->tick;
            t->loop[t->depth++].left = -1;
        }
        break;
    case 0xfc:
    {
        if (t->back) { t->p = t->back; t->back = NULL; break; }
        const uint8_t *to = e;
        // The target can be another reference.
        for (int hops = 0; to[0] == 0xfc; hops++)
        {
            int32_t at = s->wide == 4 ? (int32_t)((to[2] & 0xfc) | to[3] << 8) - 44 : (int32_t)le16(to + 4) * 6 - 0xf2 - 46;
            const uint8_t *first = t->base + (s->wide == 4 ? 44 : 46);
            if (hops == 100 || at < 0 || at % (int)s->wide || at >= t->end - first) { to = NULL; break; }
            to = first + at;
        }
        if (!to) break;
        t->back = t->p;
        t->p = to;
        break;
    }
    case 0xfd:
        if (t->back) { t->p = t->back; t->back = NULL; }
        break;
    }
}

// Stops the notes that end at or before a tick, in time order.
static void release(rcp_t *s, track_t *t, uint32_t tick)
{
    for (;;)
    {
        int best = -1;
        for (int i = 0; i < t->notes; i++)
            if (t->off[i] <= tick && (best < 0 || t->off[i] < t->off[best])) best = i;
        if (best < 0) return;
        seq_put(s->q, frame(s, t->off[best]), EV_OFF, t->port[best], t->key[best], 0);
        t->notes--;
        t->key[best] = t->key[t->notes];
        t->port[best] = t->port[t->notes];
        t->off[best] = t->off[t->notes];
    }
}

static uint32_t next_off(const track_t *t)
{
    uint32_t tick = UINT32_MAX;
    for (int i = 0; i < t->notes; i++) if (t->off[i] < tick) tick = t->off[i];
    return tick;
}

// All tracks that go on are at least two times through an endless loop.
static bool looped(const rcp_t *s)
{
    bool endless = false;
    for (unsigned i = 0; i < s->tracks; i++)
    {
        const track_t *t = s->track + i;
        if (t->over) continue;
        if (!t->played) return false;
        endless = true;
    }
    return endless;
}

static void play(rcp_t *s)
{
    uint64_t stop = (uint64_t)LONGEST * SYNTH_RATE;
    uint32_t last = 0, turn = 0;
    while (!s->q->failed)
    {
        // The earliest thing to do. Notes end before new ones start.
        uint32_t tick = UINT32_MAX;
        track_t *next = NULL;
        bool off = false;
        for (unsigned i = 0; i < s->tracks; i++)
        {
            track_t *t = s->track + i;
            uint32_t end = next_off(t);
            if (end < tick || (end == tick && end != UINT32_MAX && !off)) { tick = end; next = t; off = true; }
            if (t->over) continue;
            uint32_t at = t->tick > 0 ? t->tick : 0;
            if (at < tick) { tick = at; next = t; off = false; }
        }
        if (!next) break;
        graduate(s, tick);
        last = tick;
        uint64_t at = frame(s, tick);
        if (at > stop) break;
        if (off) release(s, next, tick);
        else do run(s, next); while (!next->over && next->tick <= (int32_t)tick && next->notes < NOTES && next->tick >= 0);
        if (!off && !s->q->fade_from && looped(s))
        {
            // Every track has played its loop twice. Go on for the fade.
            s->q->fade_from = at ? at : 1;
            stop = at + SYNTH_FADE * SYNTH_RATE;
        }
        if (!(++turn & 1023) && !decoder_continue()) s->q->failed = true;
    }
    seq_finish(s->q, frame(s, last));
}

static bool names_file(const uint8_t *p, unsigned n, const char *extension)
{
    for (unsigned i = 1; i + 4 <= n; i++)
        if (p[i] == '.' && p[i-1] > ' ' && (p[i+1] | 32) == extension[0] && (p[i+2] | 32) == extension[1] &&
            (p[i+3] | 32) == extension[2]) return true;
    return false;
}

int rcp_parse(const uint8_t *p, uint32_t size, seq_t *q, track_info_t *info)
{
    bool wide = size > 0xc98 && !memcmp(p, "COME ON MUSIC RECOMPOSER RCP3.0", 31);
    if (!wide && (size <= 0x586 || memcmp(p, "RCM-PC98V2.0(C)COME ON MUSIC", 28))) return SMF_NONE;
    rcp_t *s = calloc(1, sizeof(*s));
    if (!s) { q->failed = true; return SMF_BAD; }
    s->q = q;
    s->file = p;
    s->wide = wide ? 6 : 4;
    s->exclusive = p + (wide ? 0xb18 : 0x406);
    s->base = wide ? le16(p + 0x20a) : p[0x1c0] | p[0x1e7] << 8;
    s->bpm = wide ? le16(p + 0x20c) : p[0x1c1];
    if (!s->base) s->base = 48;
    if (!s->bpm) s->bpm = 120;
    set_tempo(s, 0, s->bpm);
    int bias = (int8_t)p[wide ? 0x211 : 0x1c5];
    unsigned most = wide ? le16(p + 0x208) : p[0x1e6] ? p[0x1e6] : 18;
    if (most > 36 || !most) most = 36;
    // A CM-64 parameter file and no GS one: the song was made for an MT-32.
    const uint8_t *names = p + (wide ? 0x298 : 0x1c6);
    q->mt32 = names_file(names, wide ? 48 : 32, "cm6") && !names_file(names, wide ? 48 : 32, "gsd");

    uint32_t at = wide ? 0xc98 : 0x586, head = wide ? 46 : 44;
    bool plain = !wide && !p[0x1e6];        // Old files have an unsigned start offset
    for (unsigned i = 0; i < most && size - at > head && memcmp(p + at, "RCFW", 4); i++)
    {
        const uint8_t *h = p + at;
        uint32_t length = wide ? le32(h) : le16(h), room = size - at;
        // A wrong length: the track goes on to its end mark.
        bool good = length >= head + s->wide && length <= room && (length - head) % s->wide == 0 &&
                    h[length - s->wide] >= 0xfe;
        if (!good)
        {
            length = head;
            while (room - length >= s->wide && h[length] < 0xfe) length += s->wide;
            if (room - length >= s->wide) length += s->wide;
        }
        track_t *t = s->track + s->tracks++;
        t->base = h;
        t->p = h + head;
        t->end = h + length;
        h += wide ? 5 : 3;                  // Rhythm flag, channel, key, start, mode
        t->channel = h[1] < 32 ? h[1] : 0xff;
        t->shift = h[2] & 0x80 ? 0 : bias + (h[2] & 0x40 ? h[2] - 128 : h[2]);
        t->tick = (int8_t)h[3];
        if (t->tick < -99 && plain) t->tick = h[3];
        t->muted = h[4] == 1;
        static const uint8_t roland[4] = {0x10, 0x42, 0x40, 0x00}, yamaha[4] = {0x10, 0x4c, 0, 0};
        memcpy(t->roland, roland, 4);
        memcpy(t->yamaha, yamaha, 4);
        at += length;
        if (at >= size) break;
    }
    play(s);
    format_tag(info, "TITLE", TEXT_SJIS, p + 0x20, 64);
    free(s);
    return q->notes ? SMF_OK : SMF_BAD;
}
