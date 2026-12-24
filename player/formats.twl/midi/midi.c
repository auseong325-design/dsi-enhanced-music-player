// MIDI, RMI, KAR and Recomposer songs, played with a SoundFont or the built-in bank.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"
#include "seq.h"
#include "synth.h"
#include "tags.h"
#include "formats.h"

enum {
    LARGEST = 3 * 1024 * 1024,      // File
    MEASURE = 128 * 1024,           // Of a file whose length a probe looks for
    REPLAY = 5 * SYNTH_RATE,        // Notes that began earlier are placed by their age after a seek
#ifdef MUSIC_NTR
    WARM = SYNTH_RATE / 20,         // Rendered before the target of a seek
#else
    WARM = SYNTH_RATE / 8,
#endif
    RING = 6,                       // Seconds the last notes may take
    WANTS = 256,
};

typedef struct {
    synth_t synth;
    seq_t seq;
    synth_clock_t clock;
    uint32_t at;                    // Offset of the next event
    uint64_t when;                  // Its frame
    uint64_t now;                   // Frame of the next block
    unsigned turns;                 // Times the loop was left at its end
    bool loops, over;
    int16_t out[2 * BLOCK] __attribute__((aligned(4)));     // Written in words
    unsigned from;                  // Frames of out that were taken
    held_t held[HOLDS];
} player_t;

// --- Events ----------------------------------------------------------------------

static void next_event(player_t *p)
{
    const uint8_t *data = p->seq.data;
    unsigned shift = 0;
    uint8_t b;
    do
    {
        b = data[p->at++];
        p->when += (uint64_t)(b & 127) << shift;
        shift += 7;
    } while (b & 128);
}

static void restart(player_t *p)
{
    synth_stop(&p->synth);
    synth_reset(&p->synth, p->seq.mt32 ? M_MT32 : M_GM);
    p->synth.holds = 0;
    p->synth.now = 0;
    p->at = p->turns = 0;
    p->when = p->now = 0;
    p->over = false;
    p->from = BLOCK;
    next_event(p);
}

// Runs the events before a frame. place: notes keep their place within a
// block, else the clock of the synthesizer follows the events.
static bool events(player_t *p, uint64_t until, bool place, unsigned turns)
{
    synth_t *s = &p->synth;
    seq_t *q = &p->seq;
    for (unsigned n = 1; !p->over && p->when < until; n++)
    {
        const uint8_t *e = q->data + p->at;
        unsigned kind = e[0] >> 5, channel = e[0] & 31, offset = place ? p->when - p->now : 0;
        if (!place) s->now = p->when;
        if (!(n & 1023) && !decoder_continue()) return false;
        p->at += 2;
        switch (kind)
        {
        case EV_ON: synth_event(s, kind, channel, e[1], e[2], offset); p->at++; break;
        case EV_CC:
        case EV_BEND: synth_event(s, kind, channel, e[1], e[2], offset); p->at++; break;
        case EV_POLY: p->at++; break;
        case EV_SYSTEM:
            switch (channel)
            {
            case SYS_EXCLUSIVE:
                synth_exclusive(s, e[1] >> 7, e + 2, e[1] & 127);
                p->at += e[1] & 127;
                break;
            case SYS_LOOP: p->at--; break;
            case SYS_BACK:
                if (!p->loops || p->turns >= turns || (q->passes && p->turns + 1 >= q->passes)) break;
                p->turns++;
                synth_release_all(s);
                p->at = q->loop_at;
                // The first event has its distance in front. Without a start
                // of the loop this is the first of the song.
                break;
            case SYS_RESET: synth_release_all(s); synth_reset(s, q->mt32 ? M_MT32 : M_GM); break;
            default:
                synth_release_all(s);
                p->over = true;
                return true;
            }
            break;
        default: synth_event(s, kind, channel, e[1], 0, offset); break;
        }
        next_event(p);
    }
    return true;
}

static void block(player_t *p, int16_t *out, const uint32_t *taps)
{
    p->synth.now = p->now;
    events(p, p->now + BLOCK, true, UINT32_MAX);
    synth_block(&p->synth, out, taps);
    p->now += BLOCK;
}

// Whole blocks into out, or away for NULL. In its own function, for the
// interpolation table on the fast stack.
static __attribute__((noinline)) void render(player_t *p, int16_t *out, unsigned blocks)
{
    uint32_t taps[TAPS4];
    memcpy(taps, midi_tap4, sizeof(taps));
    for (; blocks; blocks--)
    {
        block(p, out ? out : p->out, taps);
        if (out) out += 2 * BLOCK;
        else if (!decoder_continue()) return;
    }
}

// Goes on to a block that starts at frame to, without sound.
static bool wind(player_t *p, uint64_t to)
{
    synth_t *s = &p->synth;
    bool ok = true;
    if (to > p->now + REPLAY)
    {
        uint64_t start = (to - REPLAY) / BLOCK * BLOCK;
        s->held = p->held;
        ok = events(p, start, false, UINT32_MAX);
        s->now = p->now = start;
        synth_restart(s);
    }
    s->silent = true;
    for (unsigned n = 1; ok && p->now < to; n++)
    {
        block(p, NULL, NULL);
        if (!(n & 7)) ok = decoder_continue();
    }
    s->silent = false;
    return ok;
}

// The synthesizer is DELAY frames behind.
static uint64_t go(player_t *p, uint64_t frame)
{
    uint64_t target = frame + DELAY, first = target / BLOCK * BLOCK;
    restart(p);
    bool ok = wind(p, first > WARM ? (first - WARM) / BLOCK * BLOCK : 0);
    if (ok) render(p, NULL, (first - p->now) / BLOCK + 1);
    p->from = target % BLOCK;
    if (p->now != first + BLOCK)
    {
        // Stopped on the way.
        p->from = p->now ? 0 : DELAY;
        if (!p->now) render(p, NULL, 1);
        frame = p->now - BLOCK > DELAY ? p->now - BLOCK - DELAY : 0;
        if (p->now == BLOCK) p->from = DELAY;
    }
    return frame;
}

// --- Length -------------------------------------------------------------------------

static void set_length(player_t *p, track_info_t *info, long size)
{
    info->total_frames = p->clock.end;
    uint64_t ms = p->clock.end * 1000 / SYNTH_RATE;
    info->kbps = ms ? (uint32_t)((uint64_t)size * 8 / ms) : 0;
}

// The length without the sound of the last notes. False: it ends by itself.
static bool planned(const seq_t *q, bool loops, synth_clock_t *clock)
{
    uint64_t round = q->loop_end - q->loop_start;
    if (loops && !q->passes) synth_length(clock, q->loop_start + SYNTH_LOOPS * round, SYNTH_FADE * SYNTH_RATE);
    else if (q->fade_from) synth_length(clock, q->fade_from, SYNTH_FADE * SYNTH_RATE);
    else return false;
    return true;
}

static uint64_t last_note(const seq_t *q, bool loops)
{
    return q->end + (loops ? (q->passes - 1) * (q->loop_end - q->loop_start) : 0);
}

static bool looped(const seq_t *q)
{
    return q->back && q->loop_end > q->loop_start + SYNTH_RATE / 2;
}

static bool measure(player_t *p)
{
    const seq_t *q = &p->seq;
    if (planned(q, p->loops, &p->clock)) return true;
    // Listen without sound until the last voice is gone.
    synth_t *s = &p->synth;
    uint64_t end = last_note(q, p->loops), stop = UINT64_MAX;
    restart(p);
    bool ok = wind(p, end / BLOCK * BLOCK);
    s->silent = true;
    for (unsigned n = 1; ok && p->now < stop && (p->now <= end || synth_active(s)); n++)
    {
        block(p, NULL, NULL);
        if (p->over && stop == UINT64_MAX) stop = p->now + RING * SYNTH_RATE;
        if (!(n & 15)) ok = decoder_continue();
    }
    s->silent = false;
    // Room for the reverb, and a short fade that hides what is left of it.
    if (synth_active(s)) synth_length(&p->clock, p->now - 2 * SYNTH_RATE, 2 * SYNTH_RATE);
    else synth_length(&p->clock, p->now + (s->fx ? SYNTH_RATE / 2 : 0), SYNTH_RATE / 2);
    return ok;
}

// --- Files ----------------------------------------------------------------------------

static int parse(const uint8_t *file, uint32_t size, seq_t *q, track_info_t *info)
{
    int result = rcp_parse(file, size, q, info);
    snprintf(info->codec, sizeof(info->codec), result == SMF_NONE ? "MIDI" : "RCP");
    if (result == SMF_NONE) result = smf_parse(file, size, q, info);
    info->rate = SYNTH_RATE;
    info->channels = 2;
    info->bits = 16;
    info->gapless = true;
    return result;
}

static bool explain(decoder_t *d, const seq_t *q, int result)
{
    if (q->failed) snprintf(d->error, sizeof(d->error), "Out of memory");
    else if (result == SMF_NONE) snprintf(d->error, sizeof(d->error), "Not a MIDI file");
    else if (result == SMF_BAD) snprintf(d->error, sizeof(d->error), "No notes in this file");
    else return true;
    return false;
}

static bool probe(decoder_t *d, track_info_t *info)
{
    uint32_t size;
    if (d->file_size > MEASURE)
    {
        // Large files are recordings or black MIDI. Only what is certain.
        uint8_t head[512];
        size_t n = dio_read(d, head, sizeof(head));
        seq_t q = { .count = true };
        parse(head, n, &q, info);
        info->total_frames = 0;
        return true;
    }
    uint8_t *file = dio_load(d, MEASURE * 4, &size);
    if (!file) return false;
    seq_t q = { .count = true };
    int result = parse(file, size, &q, info);
    free(file);
    if (!explain(d, &q, result)) return false;
    synth_clock_t clock;
    bool loops = looped(&q);
    if (!planned(&q, loops, &clock)) synth_length(&clock, last_note(&q, loops) + 2 * SYNTH_RATE, 0);
    info->total_frames = clock.end;
    info->kbps = (uint64_t)d->file_size * 8 * SYNTH_RATE / 1000 / clock.end;
    return true;
}

// The user's SoundFont: next to the song, or one for the whole card.
static void load_banks(decoder_t *d, bank_t *b, want_t *want, unsigned wants)
{
    char path[512];
    size_t n = d->path ? format_split(d->path, NULL) : 0, dot = n;
    while (dot && d->path[dot-1] != '.' && d->path[dot-1] != '/') dot--;
    if (dot && d->path[dot-1] == '.' && dot + 4 < sizeof(path))
    {
        memcpy(path, d->path, dot);
        strcpy(path + dot, "sf2");
        if (bank_soundfont(b, path, want, &wants) && !wants) return;
    }
    if (!b->presets)
    {
        const char *colon = d->path ? strchr(d->path, ':') : NULL;
        size_t drive = colon ? colon + 1 - d->path : 0;
        if (drive < 16)
        {
            memcpy(path, d->path, drive);
            strcpy(path + drive, "/_dsimusic/soundfont.sf2");
            bank_soundfont(b, path, want, &wants);
        }
    }
    if (wants) bank_built_in(b, want, wants);
}

static bool open(decoder_t *d, track_info_t *info)
{
    uint32_t size;
    uint8_t *file = dio_load(d, LARGEST, &size);
    if (!file) return false;
    player_t *p = calloc(1, sizeof(*p));
    if (!p)
    {
        free(file);
        snprintf(d->error, sizeof(d->error), "Out of memory");
        return false;
    }
    d->priv = p;
    int result = parse(file, size, &p->seq, info);
    free(file);
    if (!explain(d, &p->seq, result)) return false;
    p->loops = looped(&p->seq);
    if (d->probing)
    {
        if (!planned(&p->seq, p->loops, &p->clock)) synth_length(&p->clock, last_note(&p->seq, p->loops) + 2 * SYNTH_RATE, 0);
        set_length(p, info, d->file_size);
        return true;
    }

    // A run without voices finds the sounds. The loop once more, its start
    // may be played with other programs then.
    synth_t *s = &p->synth;
    want_t *want = calloc(WANTS, sizeof(*want));
    if (want)
    {
        s->want = want;
        s->wants_room = WANTS;
        restart(p);
        bool ok = events(p, UINT64_MAX, false, 1);
        s->want = NULL;
        if (ok) load_banks(d, &s->bank, want, s->wants);
        free(want);
    }
    if (!s->bank.presets)
    {
        snprintf(d->error, sizeof(d->error), want ? "No instruments" : "Out of memory");
        return false;
    }
    s->fx = fx_open();              // Works without
    if (!measure(p)) { snprintf(d->error, sizeof(d->error), "Stopped"); return false; }
    set_length(p, info, d->file_size);
    p->clock.pos = go(p, 0);
    return true;
}

static int read16(decoder_t *d, int16_t *out, int max)
{
    player_t *p = d->priv;
    int want = synth_want(&p->clock, max), done = 0;
    while (done < want)
    {
        if (p->from == BLOCK)
        {
            // The synthesizer writes whole frames.
            unsigned blocks = (uintptr_t)out & 3 ? 0 : (want - done) / BLOCK;
            if (blocks)
            {
                render(p, out + 2 * done, blocks);
                done += blocks * BLOCK;
                continue;
            }
            render(p, NULL, 1);
            p->from = 0;
        }
        int n = BLOCK - p->from;
        if (n > want - done) n = want - done;
        memcpy(out + 2 * done, p->out + 2 * p->from, n * 4);
        p->from += n;
        done += n;
    }
    synth_advance(&p->clock, out, want, 2);
    return want;
}

static uint64_t seek(decoder_t *d, uint64_t frame)
{
    player_t *p = d->priv;
    if (frame >= p->clock.end) return p->clock.pos = p->clock.end;
    return p->clock.pos = go(p, frame);
}

static void close(decoder_t *d)
{
    player_t *p = d->priv;
    if (!p) return;
    bank_free(&p->synth.bank);
    free(p->synth.fx);
    free(p->seq.data);
    free(p);
    d->priv = NULL;
}

static unsigned levels(const decoder_t *d, uint8_t *level)
{
    if (!d->priv) return 0;
    const player_t *p = d->priv;
    unsigned count = 0;
    for (unsigned i = 0; i < CHANNELS; i++)
    {
        level[i] = p->synth.chan[i].view;
        if (p->seq.channels >> i & 1) count = i + 1;
    }
    return count;
}

const decoder_ops_t midi_ops = { .open = open, .read16 = read16, .seek = seek, .close = close, .probe = probe, .levels = levels };
