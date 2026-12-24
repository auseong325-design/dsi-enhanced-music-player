// Standard MIDI Files of type 0, 1 and 2, also inside RIFF (RMID).
#include <stdlib.h>
#include <string.h>
#include "resampler.h"
#include "seq.h"
#include "tags.h"

enum { MAX_TRACKS = 1024, PENDING = 256 };

typedef struct {
    const uint8_t *p, *end;     // p is NULL once the track is over
    uint32_t tick;              // Of the event at p
    uint8_t run;                // Running status
    uint8_t port;               // 0 or 16, from the port meta event
} track_t;

typedef struct {
    seq_t *q;
    tempo_map_t time;
    uint32_t unit;              // Ticks per quarter, 0 for SMPTE time
    uint64_t shift;             // Frames before this song of a type 2 file
    const uint8_t *text[4];     // By preference: TITLE and ARTIST of karaoke files, track name, copyright
    uint32_t length[4];
    unsigned index;             // Track being read
    uint8_t held[PENDING];      // An exclusive message split over several events
    unsigned held_len, held_track;
    bool holding;
} smf_t;

static uint32_t number(const uint8_t **p, const uint8_t *end)
{
    uint32_t v = 0;
    for (int i = 0; i < 4 && *p < end; i++)
    {
        uint8_t c = *(*p)++;
        v = v << 7 | (c & 127);
        if (!(c & 128)) break;
    }
    return v;
}

static uint64_t tempo_per(uint32_t unit, uint32_t us)
{
    return ((uint64_t)us * SYNTH_RATE << 24) / ((uint64_t)unit * 1000000);
}

// Reads the delta time in front of the next event.
static void step(track_t *t)
{
    if (t->p >= t->end) { t->p = NULL; return; }
    uint32_t d = number(&t->p, t->end);
    t->tick = t->tick + d < t->tick ? UINT32_MAX : t->tick + d;
    if (t->p >= t->end) t->p = NULL;
}

// "loopStart", "Loop End", "loop_start"...
static int marker(const uint8_t *p, uint32_t n)
{
    char word[10];
    unsigned k = 0;
    for (uint32_t i = 0; i < n && i < 24; i++)
    {
        unsigned c = p[i] | 32;
        if (c < 'a' || c > 'z') continue;
        if (k == 9) return 0;
        word[k++] = c;
    }
    if (k == 9 && !memcmp(word, "loopstart", 9)) return 1;
    if (k == 7 && !memcmp(word, "loopend", 7)) return 2;
    return 0;
}

enum { KAR_TITLE, KAR_ARTIST, NAME, RIGHTS };
static bool keep(smf_t *s, int slot, const uint8_t *p, uint32_t n)
{
    if (s->text[slot] || !n) return false;
    s->text[slot] = p;
    s->length[slot] = n;
    return true;
}

static void meta(smf_t *s, track_t *t, unsigned kind, const uint8_t *p, uint32_t n, uint64_t at)
{
    if (kind == 0x51 && n >= 3 && s->unit)
    {
        uint32_t us = p[0] << 16 | p[1] << 8 | p[2];
        if (us) tempo_change(&s->time, t->tick, tempo_per(s->unit, us));
    }
    else if (kind == 0x21 && n == 1) t->port = p[0] & 1 ? 16 : 0;
    else if (kind == 0x03) { if (!s->index) keep(s, NAME, p, n); }
    else if (kind == 0x02) keep(s, RIGHTS, p, n);
    else if (kind == 1 || kind == 6 || kind == 7)
    {
        int m = marker(p, n);
        if (m == 1) seq_loop(s->q, at);
        else if (m == 2) seq_back(s->q, at, 0);
        // Karaoke files name the song and the artist in lines that start with @T.
        else if (kind == 1 && n > 2 && p[0] == '@' && p[1] == 'T' && !keep(s, KAR_TITLE, p + 2, n - 2))
            keep(s, KAR_ARTIST, p + 2, n - 2);
    }
}

static void exclusive(smf_t *s, const uint8_t *p, uint32_t n, bool more, uint64_t at, unsigned port)
{
    if (!more)
    {
        if (n && p[n-1] == 0xf7)
        {
            seq_exclusive(s->q, at, port, p, n - 1);
            return;
        }
        s->held_len = 0;
        s->held_track = s->index;
        s->holding = true;
    }
    else if (!s->holding || s->held_track != s->index)
    {
        // An escape: any bytes, here only whole exclusive messages matter.
        if (n > 1 && p[0] == 0xf0 && p[n-1] == 0xf7) seq_exclusive(s->q, at, port, p + 1, n - 2);
        return;
    }
    bool done = n && p[n-1] == 0xf7;
    if (done) n--;
    if (n > PENDING - s->held_len) s->held_len = PENDING;
    else
    {
        memcpy(s->held + s->held_len, p, n);
        s->held_len += n;
    }
    if (!done) return;
    if (s->held_len < PENDING) seq_exclusive(s->q, at, port, s->held, s->held_len);
    s->holding = false;
}

static void message(smf_t *s, track_t *t, unsigned status, unsigned a, unsigned b, uint64_t at)
{
    unsigned c = (status & 15) | t->port;
    seq_t *q = s->q;
    switch (status >> 4)
    {
    case 8: seq_put(q, at, EV_OFF, c, a, 0); break;
    case 9: seq_put(q, at, b ? EV_ON : EV_OFF, c, a, b); break;
    case 10: seq_put(q, at, EV_POLY, c, a, b); break;
    case 11:
        // RPG Maker marks the start with controller 111, XMI and EMIDI the
        // section with 116 (passes, 0 for ever) and 117.
        if (a == 111) seq_loop(q, at);
        else if (a == 116 && !q->looped)
        {
            seq_loop(q, at);
            q->passes = b == 127 ? 0 : b;
        }
        else if (a == 117) seq_back(q, at, q->passes);
        else seq_put(q, at, EV_CC, c, a, b);
        break;
    case 12: seq_put(q, at, EV_PROGRAM, c, a, 0); break;
    case 13: seq_put(q, at, EV_PRESSURE, c, a, 0); break;
    case 14: seq_put(q, at, EV_BEND, c, a, b); break;
    }
}

// One event of the track. Stops the track at its end.
static void event(smf_t *s, track_t *t)
{
    const uint8_t *p = t->p, *end = t->end;
    uint64_t at = s->shift + tempo_frame(&s->time, t->tick);
    unsigned status = *p;
    if (status & 128) p++;
    else status = t->run;
    if (status == 0xff)
    {
        if (p >= end) { t->p = NULL; return; }
        unsigned kind = *p++;
        uint32_t n = number(&p, end);
        if (kind == 0x2f) { t->p = NULL; return; }
        if (n > (uint32_t)(end - p)) n = end - p;
        meta(s, t, kind, p, n, at);
        p += n;
    }
    else if (status == 0xf0 || status == 0xf7)
    {
        uint32_t n = number(&p, end);
        if (n > (uint32_t)(end - p)) n = end - p;
        exclusive(s, p, n, status == 0xf7, at, t->port >> 4);
        p += n;
    }
    else if (status >= 0xf0) p += status == 0xf2 ? 2 : status == 0xf1 || status == 0xf3;
    else if (status >= 0x80)
    {
        t->run = status;
        unsigned two = (status & 0xe0) != 0xc0;
        if (end - p < 1 + (int)two) { t->p = NULL; return; }
        message(s, t, status, p[0] & 127, two ? p[1] & 127 : 0, at);
        p += 1 + two;
    }
    else p++;           // Data without a status: damaged, look at the next byte
    if (p > end) p = end;
    t->p = p;
    step(t);
}

static bool named(const uint8_t *p)
{
    for (int i = 0; i < 4; i++) if (p[i] < 32 || p[i] > 126) return false;
    return true;
}

// The end of the track that starts at p, whatever its length field says.
static const uint8_t *track_end(const uint8_t *p, const uint8_t *end, uint32_t length)
{
    uint32_t left = end - p;
    if (length <= left && (left - length < 8 || named(p + length)) && (length || left < 8 || named(p))) return p + length;
    for (const uint8_t *q = p; q + 8 <= end; q++)
    {
        q = memchr(q, 'M', end - q - 7);
        if (!q) break;
        if (!memcmp(q, "MTrk", 4)) return q;
    }
    return end;
}

static const uint8_t *find_header(const uint8_t *p, uint32_t size)
{
    // Past RIFF, MacBinary and other wrappers.
    uint32_t reach = size < 14 ? 0 : size - 14 < 65536 ? size - 14 : 65536;
    for (uint32_t i = 0; i <= reach && size >= 14; i++)
        if (p[i] == 'M' && !memcmp(p + i, "MThd", 4)) return p + i;
    return NULL;
}

// Merges tracks in time order. Equal times play in track order.
static uint32_t merge(smf_t *s, track_t *track, unsigned count)
{
    uint32_t last = 0, turn = 0;
    while (!s->q->failed)
    {
        unsigned best = count;
        uint32_t tick = UINT32_MAX;
        for (unsigned i = 0; i < count; i++)
            if (track[i].p && (track[i].tick < tick || best == count))
            {
                best = i;
                tick = track[i].tick;
            }
        if (best == count) break;
        s->index = best;
        last = tick;
        track_t *t = track + best;
        do event(s, t); while (t->p && t->tick == tick && !s->q->failed);
        if (!(++turn & 1023) && !decoder_continue()) s->q->failed = true;
    }
    return last;
}

int smf_parse(const uint8_t *file, uint32_t size, seq_t *q, track_info_t *info)
{
    const uint8_t *p = find_header(file, size), *end = file + size;
    if (!p) return SMF_NONE;
    uint32_t head = be32(p + 4);
    unsigned type = be16(p + 8), division = be16(p + 12);
    p += 8 + (head >= 6 && head <= (uint32_t)(end - p - 8) ? head : 6);
    if (!division) division = 96;

    smf_t *s = calloc(1, sizeof(*s));
    unsigned room = 16, count = 0;
    track_t *track = malloc(room * sizeof(*track));
    int result = SMF_BAD;
    if (!s || !track) { q->failed = true; goto out; }
    s->q = q;
    if (division & 0x8000)
    {
        // Frames per second and ticks per frame. 29 stands for 29.97.
        unsigned fps = 256 - (division >> 8), sub = division & 255;
        if (!fps || fps > 120) fps = 30;
        if (!sub) sub = 1;
        s->time.per = fps == 29 ? ((uint64_t)SYNTH_RATE * 1001 << 24) / (30000 * sub) : ((uint64_t)SYNTH_RATE << 24) / (fps * sub);
    }
    else
    {
        s->unit = division;
        s->time.per = tempo_per(division, 500000);
    }

    while (end - p >= 8 && count < MAX_TRACKS)
    {
        uint32_t length = be32(p + 4);
        bool is_track = !memcmp(p, "MTrk", 4);
        if (!is_track && (!named(p) || length > (uint32_t)(end - p - 8)))
        {
            // Lost: go on at the next track.
            const uint8_t *next = track_end(p + 1, end, UINT32_MAX);
            if (next == end) break;
            p = next;
            continue;
        }
        p += 8;
        const uint8_t *stop = is_track ? track_end(p, end, length) : p + length;
        if (is_track)
        {
            if (count == room)
            {
                track_t *more = realloc(track, room * 2 * sizeof(*track));
                if (!more) { q->failed = true; goto out; }
                track = more;
                room *= 2;
            }
            track[count] = (track_t){ .p = p, .end = stop };
            step(&track[count++]);
        }
        p = stop + (stop < end && !is_track && length & 1 && *stop == 0);
    }
    if (!count) goto out;

    uint64_t last = 0;
    if (type == 2)
    {
        tempo_map_t first = s->time;
        for (unsigned i = 0; i < count && !q->failed; i++)
        {
            s->time = first;
            if (i) seq_put(q, s->shift, EV_SYSTEM, SYS_RESET, 0, 0);
            uint32_t tick = merge(s, track + i, 1);
            last = s->shift + tempo_frame(&s->time, tick);
            s->shift = last + SYNTH_RATE;
        }
    }
    else
    {
        uint32_t tick = merge(s, track, count);
        last = tempo_frame(&s->time, tick);
    }
    // A start without an end loops the rest of the song.
    if (q->looped && !q->back) seq_back(q, last, q->passes);
    seq_finish(q, last);
    int title = s->text[KAR_TITLE] ? KAR_TITLE : NAME, artist = s->text[KAR_ARTIST] ? KAR_ARTIST : RIGHTS;
    if (s->text[title]) format_tag(info, "TITLE", TEXT_LEGACY, s->text[title], s->length[title]);
    if (s->text[artist]) format_tag(info, "ARTIST", TEXT_LEGACY, s->text[artist], s->length[artist]);
    if (q->notes) result = SMF_OK;
out:
    free(track);
    free(s);
    return result;
}
