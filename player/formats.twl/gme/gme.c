// Player for the music of consoles and computers with a sound chip: NSF, NSFe,
// GBS, KSS, AY, HES, SAP and SPC files hold the program of a game, which runs
// here on the chips of ../vgm. GYM files go there as a whole.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "formats.h"
#include "fm.h"
#include "machine.h"
#include "synth.h"

enum {
    SNAPS = 12, HEAD = 4096, LIST = 48 << 10, PATH = 1024,
    LEAD = 2,               // Seconds of silence to leave out at the start
    SILENCE = 6,            // Seconds of silence that end a song
    QUIET = 8,              // Largest sample of silence
#ifdef MUSIC_NTR
    MAX_FILE = 1200 << 10, SNAP_BYTES = 320 << 10,
#else
    MAX_FILE = 3 << 20, SNAP_BYTES = 960 << 10,
#endif
};

// What goes with the states of the machine and the chips into a snapshot.
typedef struct { uint16_t have[MAX_UNITS]; uint32_t rest; } play_t;

typedef struct {
    machine_t m;
    uint8_t *file, *list;
    char *pool;                     // Machine, play, chips; then streams and tables
    uint32_t pool_size;
    play_t *play;
    char *snaps;
    uint32_t snap_step, snap_mask;
    int snap_count;
    synth_clock_t clock;
    uint64_t body;                  // Frames before the fade
    uint32_t fade;
    uint64_t frame;                 // Of the machine, which starts before the song
    uint32_t lead;
    int16_t hold[MIX_FRAMES][2];
    int held, taken;
    bool next, mute;                // hold has the block after the silent ones; silence goes out
    uint32_t ahead, silent;         // Blocks of silence to come, and in a row
} gme_t;

extern const decoder_ops_t vgm_ops;

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

static const machine_ops_t *identify(const uint8_t *h, uint32_t n)
{
    if (n < 16) return NULL;
    if (!memcmp(h, "NESM\x1a", 5)) return &nsf_machine;
    if (!memcmp(h, "NSFE", 4)) return &nsfe_machine;
    if (!memcmp(h, "GBS", 3)) return &gbs_machine;
    if (!memcmp(h, "KSCC", 4) || !memcmp(h, "KSSX", 4)) return &kss_machine;
    if (!memcmp(h, "ZXAYEMUL", 8)) return &ay_machine;
    if (!memcmp(h, "HESM", 4)) return &hes_machine;
    if (!memcmp(h, "SAP\r\n", 5) || !memcmp(h, "SAP\n", 4)) return &sap_machine;
    if (!memcmp(h, "SNES-SPC700 Sou", 15)) return &spc_machine;
    return NULL;
}

// --- For the machines -----------------------------------------------------------------

int machine_chip(machine_t *m, const chip_ops_t *ops, uint32_t clock, unsigned type, uint32_t gain)
{
    if (m->parts >= MAX_PARTS) return -1;
    m->part[m->parts].ops = ops;
    m->part[m->parts].setup = (setup_t){.clock = clock, .rate = m->rate, .gain = gain, .type = type};
    return m->parts++;
}

void machine_tag(machine_t *m, track_info_t *info, const char *key, uint32_t at, uint32_t n)
{
    if (!machine_has(m, at, n)) return;
    const char *text = (const char *)m->file + at;
    while (n && *text == ' ') text++, n--;
    n = strnlen(text, n);
    if (!n || (n == 1 && *text == '?') || (n == 3 && !memcmp(text, "<?>", 3))) return;
    format_tag(info, key, TEXT_LEGACY, text, n);
}

// --- Playlists ----------------------------------------------------------------------------
// "Game.nsf::NSF,3,Title,2:05,1:10,0:08" in a file with the name of the song.

typedef struct { char *file, *track, *title, *time, *loop, *fade; } entry_t;

// Cuts a line into fields. False if it is not one of these.
static bool list_entry(char *line, entry_t *e)
{
    while (*line == ' ' || *line == '\t') line++;
    char *mark = strstr(line, "::"), *out;
    if (*line == '#' || !mark) return false;
    *mark = 0;
    e->file = line;
    char *slash = strrchr(line, '/'), *back = strrchr(line, '\\');
    if (slash) e->file = slash + 1;
    if (back && back + 1 > e->file) e->file = back + 1;
    char *in = strchr(mark + 2, ',');
    if (!in) return false;
    in++;
    char **field[5] = {&e->track, &e->title, &e->time, &e->loop, &e->fade};
    for (int i = 0; i < 5; i++)
    {
        *field[i] = out = in;
        for (; *in && *in != ','; in++)
        {
            if (*in == '\\' && in[1]) in++;
            *out++ = *in;
        }
        if (*in) in++;
        *out = 0;
    }
    return true;
}

// "1:02:03.5" in ms, or -1.
static int32_t list_time(const char *t)
{
    uint32_t whole = 0, last = 0, part = 0, unit = 1000;
    while (*t == ' ') t++;
    if (*t < '0' || *t > '9') return -1;
    for (; (*t >= '0' && *t <= '9') || *t == ':'; t++)
    {
        if (*t == ':') whole = (whole + last) * 60, last = 0;
        else last = last * 10 + *t - '0';
        if (whole + last > 1000000) return -1;
    }
    if (*t == '.') while (*++t >= '0' && *t <= '9' && unit > 1) unit /= 10, part += (*t - '0') * unit;
    return (whole + last) * 1000 + part;
}

static char *list_load(decoder_t *d)
{
    size_t n = d->path ? format_split(d->path, NULL) : 0, dot = n;
    while (dot && d->path[dot - 1] != '.' && d->path[dot - 1] != '/') dot--;
    if (!dot || d->path[dot - 1] != '.' || dot + 4 > PATH) return NULL;
    char *text = malloc(PATH);
    if (!text) return NULL;
    memcpy(text, d->path, dot);
    strcpy(text + dot, "m3u");
    FILE *f = fopen(text, "rb");
    free(text);
    if (!f) return NULL;
    long size = fseek(f, 0, SEEK_END) ? 0 : ftell(f);
    text = size > 0 && size <= LIST && !fseek(f, 0, SEEK_SET) ? malloc(size + 1) : NULL;
    if (text) text[fread(text, 1, size, f)] = 0;
    fclose(f);
    return text;
}

// Takes the wanted song from the list. Returns how many there are for this file.
static int list_song(decoder_t *d, machine_t *m, char *text, track_info_t *info, bool strict)
{
    size_t n = format_split(d->path, NULL), at = n;
    while (at && d->path[at - 1] != '/' && d->path[at - 1] != ':') at--;
    const char *own = d->path + at;
    n -= at;
    int count = 0, wanted = d->song ? d->song : 1;
    char *first = NULL;
    for (char *line = text, *end; *line; line = end)
    {
        end = line + strcspn(line, "\r\n");
        while (*end == '\r' || *end == '\n') *end++ = 0;
        entry_t e;
        if (!list_entry(line, &e)) continue;
        if (strict ? strncasecmp(e.file, own, n) || e.file[n] : first && strcasecmp(e.file, first)) continue;
        if (!first) first = e.file;
        const char *t = e.track;
        while (*t == ' ') t++;
        bool hex = *t == '$';
        if (!hex && (*t < '0' || *t > '9')) continue;
        long track = strtol(t + hex, NULL, hex ? 16 : 10);
        // Numbers start at 1, those in hex and those of KSS at 0.
        if (!hex && m->ops != &kss_machine) track--;
        if (track < 0 || track > 255) continue;
        if (++count != wanted) continue;
        m->song = track;
        m->length = list_time(e.time);
        m->fade = list_time(e.fade);
        if (*e.title) format_tag(info, "TITLE", TEXT_LEGACY, e.title, strlen(e.title));
        char number[8];
        snprintf(number, sizeof(number), "%d", count);
        format_tag(info, "TRACKNUMBER", TEXT_LEGACY, number, strlen(number));
    }
    return count;
}

// --- Opening ------------------------------------------------------------------------------

static uint64_t frames_of(const machine_t *m, int32_t ms) { return (uint64_t)ms * m->rate / 1000; }

// Everything about the song from the header and the list.
static bool describe(decoder_t *d, gme_t *e, track_info_t *info)
{
    machine_t *m = &e->m;
    m->rate = SYNTH_RATE;
    m->song = d->song ? d->song - 1 : -1;
    m->length = m->fade = -1;
    int listed = 0;
    char *text = list_load(d);
    if (text)
    {
        // The list cuts the text, so a second look needs a fresh one.
        listed = list_song(d, m, text, info, true);
        free(text);
        if (!listed && (text = list_load(d))) listed = list_song(d, m, text, info, false), free(text);
    }
    if (listed && d->song > listed) return fail(d, "No such song");
    int32_t length = m->length, fade = m->fade;
    const char *why = m->ops->open(m, info);
    if (why) return fail(d, why);
    if (m->song < 0) m->song = 0;
    if (m->song >= m->songs) return fail(d, "No such song");
    if (length > 0) m->length = length, m->fade = fade;
    // Without a length the song fades out some time.
    bool known = m->length > 0;
    e->body = known ? frames_of(m, m->length) : (uint64_t)SYNTH_SECONDS * m->rate;
    e->fade = known && m->fade >= 0 ? frames_of(m, m->fade) : SYNTH_FADE * m->rate;
    synth_length(&e->clock, e->body, e->fade);
    snprintf(info->codec, sizeof(info->codec), "%s", m->ops->codec);
    info->rate = m->rate;
    info->channels = 2;
    info->bits = 16;
    info->gapless = true;
    info->total_frames = e->clock.end;
    info->songs = listed ? listed : m->songs > 1 ? m->songs : 0;
    return true;
}

static uint32_t chip_state(const chip_ops_t *ops, const setup_t *u)
{
    return aligned(ops->size + (ops->init == fm_ops.init ? fm_size(u->type) : 0));
}

static bool build(gme_t *e)
{
    machine_t *m = &e->m;
    rack_t *r = &m->rack;
    uint32_t size = aligned(m->state_size), state_at[MAX_PARTS], stream_at[MAX_PARTS], tables_at[MAX_PARTS], more = 0;
    uint32_t play_at = size;
    size += aligned(sizeof(play_t));
    for (int i = 0; i < m->parts; i++)
    {
        const chip_ops_t *ops = m->part[i].ops;
        const setup_t *u = &m->part[i].setup;
        state_at[i] = size;
        size += chip_state(ops, u);
        stream_at[i] = more;
        if (ops->native) more += aligned(stream_size(ops->native(u), m->rate, ops->stereo));
        tables_at[i] = more;
        if (ops->tables) more += aligned(ops->tables(u));
    }
    uint32_t extra_at = size + more;
    e->pool = calloc(1, extra_at + m->extra_size);
    if (!m->ops->render) r->mix = calloc(1, sizeof(mix_t));
    if (!e->pool || (!r->mix && !m->ops->render)) return false;
    e->pool_size = size;
    e->play = (play_t *)(e->pool + play_at);
    m->state = e->pool;
    m->extra = e->pool + extra_at;
    r->count = m->parts;
    for (int i = 0; i < m->parts; i++)
    {
        unit_t *unit = r->units + i;
        setup_t *u = &m->part[i].setup;
        const chip_ops_t *ops = m->part[i].ops;
        unit->ops = ops;
        unit->state = e->pool + state_at[i];
        u->rom = &unit->rom;
        u->tables = e->pool + size + tables_at[i];
        ops->init(unit->state, u);
        if (!ops->native) { r->steps = true; continue; }
        rack_stream(r, unit, (stream_t *)(e->pool + size + stream_at[i]), ops->native(u), m->rate, ops->stereo, u->gain);
    }
    m->scale = m->clock ? (((uint64_t)m->rate << 36) + m->clock / 2) / m->clock : 0;
    m->ops->start(m);
    e->snap_count = SNAP_BYTES / size;
    if (e->snap_count < 1) e->snap_count = 1;
    if (e->snap_count > SNAPS) e->snap_count = SNAPS;
    e->snaps = malloc(e->snap_count * size);
    if (!e->snaps && e->snap_count > 1) e->snap_count = 1, e->snaps = malloc(size);
    if (!e->snaps) return false;
    e->snap_step = ((e->clock.end + (uint64_t)LEAD * m->rate) / e->snap_count / SKIP + 1) * SKIP;
    return true;
}

// --- Playing ------------------------------------------------------------------------------

static void keep(gme_t *e)
{
    uint32_t i = e->frame / e->snap_step;
    if (e->frame % e->snap_step || i >= (uint32_t)e->snap_count || e->snap_mask >> i & 1) return;
    rack_keep(&e->m.rack, e->play->have);
    memcpy(e->snaps + i * e->pool_size, e->pool, e->pool_size);
    e->snap_mask |= 1u << i;
}

// n: a multiple of MIX_FRAMES, with sound one of them.
static void run(gme_t *e, int n, bool sound)
{
    machine_t *m = &e->m;
    keep(e);
    m->sound = sound;
    e->frame += n;
    if (m->ops->render)
    {
        m->ops->render(m, sound ? e->hold : NULL, n);
        return;
    }
    for (int at = 0; at < n; at += MIX_FRAMES)
    {
        uint32_t total = e->play->rest + MIX_FRAMES * m->clock, clocks = total / m->rate;
        e->play->rest = total - clocks * m->rate;
        m->base = (uint32_t)at << STEP_TIME;
        m->limit = m->base + ((uint32_t)MIX_FRAMES << STEP_TIME);
        m->ops->run(m, clocks);
    }
    rack_run(&m->rack, n, sound);
    if (sound) rack_mix(&m->rack, e->hold, n);
}

static bool silent(const gme_t *e)
{
    for (int i = 0; i < MIX_FRAMES; i++)
        if ((unsigned)(e->hold[i][0] + QUIET) > 2 * QUIET || (unsigned)(e->hold[i][1] + QUIET) > 2 * QUIET) return false;
    return true;
}

// The next block to hear. In silence the machine runs ahead, to find out
// whether anything comes. False: nothing.
static bool block(gme_t *e)
{
    for (int i = 0; i < 3 && !e->next; i++)
    {
        run(e, MIX_FRAMES, true);
        if (!silent(e)) { e->silent = 0, e->next = true; break; }
        e->ahead++;
        if (++e->silent * MIX_FRAMES >= SILENCE * e->m.rate) return false;
    }
    e->mute = e->ahead;
    if (e->ahead) e->ahead--;
    else e->next = false;
    e->held = MIX_FRAMES;
    e->taken = 0;
    return true;
}

static void forget(gme_t *e)
{
    e->held = e->taken = 0;
    e->ahead = e->silent = 0;
    e->next = e->mute = false;
}

static int gme_read(decoder_t *d, int16_t *out, int max_frames)
{
    gme_t *e = d->priv;
    int n = synth_want(&e->clock, max_frames), done = 0;
    while (done < n)
    {
        if (e->taken == e->held && !block(e))
        {
            synth_length(&e->clock, e->clock.pos + done, 0);
            n = done;
            break;
        }
        int count = e->held - e->taken;
        if (count > n - done) count = n - done;
        if (e->mute) memset(out + done * 2, 0, count * 4);
        else memcpy(out + done * 2, e->hold[e->taken], count * 4);
        e->taken += count;
        done += count;
    }
    synth_advance(&e->clock, out, n, 2);
    return n;
}

static uint64_t gme_seek(decoder_t *d, uint64_t frame)
{
    gme_t *e = d->priv;
    machine_t *m = &e->m;
    synth_length(&e->clock, e->body, e->fade);
    if (frame > e->clock.end) frame = e->clock.end;
    // Whole blocks, and a little sound before the target to settle.
    uint64_t full = frame + e->lead, target = full / MIX_FRAMES * MIX_FRAMES, quiet = target > WARM ? target - WARM : 0;
    uint32_t best = quiet / e->snap_step;
    if (best >= (uint32_t)e->snap_count) best = e->snap_count - 1;
    while (!(e->snap_mask >> best & 1)) best--;
    uint64_t snap = (uint64_t)best * e->snap_step;
    if (e->frame > quiet || e->frame < snap)
    {
        memcpy(e->pool, e->snaps + best * e->pool_size, e->pool_size);
        e->frame = snap;
        rack_seek(&m->rack, snap, e->play->have);
    }
    forget(e);
    while (e->frame < quiet)
    {
        uint32_t n = SKIP - e->frame % SKIP;
        run(e, quiet - e->frame < n ? quiet - e->frame : n, false);
        // Stopped: from here on.
        if (!decoder_continue()) quiet = e->frame, target = quiet + WARM, full = target;
    }
    if (!m->ops->render) rack_clear(&m->rack);
    while (e->frame < target)
    {
        run(e, MIX_FRAMES, true);
        if (quiet && !m->ops->render) rack_settle(&m->rack, e->hold, e->frame - quiet);
    }
    if (full > target && block(e)) e->taken = full - target;
    e->clock.pos = full > e->lead ? full - e->lead : 0;
    if (e->clock.pos > e->clock.end) e->clock.pos = e->clock.end;
    return e->clock.pos;
}

static void gme_close(decoder_t *d)
{
    gme_t *e = d->priv;
    if (!e) return;
    free(e->file);
    free(e->pool);
    free(e->snaps);
    free(e->m.rack.mix);
    free(e);
    d->priv = NULL;
}

static bool gme_open(decoder_t *d, track_info_t *info)
{
    uint8_t head[16] = {0};
    size_t got = dio_read(d, head, sizeof(head));
    dio_seek(d, 0, SEEK_SET);
    // Packed files, and those that are none of ours, may be GYM.
    bool packed = head[0] == 0x1f && head[1] == 0x8b;
    if (!identify(head, got) && !packed && (head[0] <= 3 || !memcmp(head, "GYMX", 4) || !memcmp(head, "Vgm ", 4)))
    {
        d->ops = &vgm_ops;
        return vgm_ops.open(d, info);
    }
    gme_t *e = calloc(1, sizeof(*e));
    d->priv = e;
    if (!e) return fail(d, "Out of memory");
    e->file = dio_load(d, MAX_FILE, &e->m.size);
    if (!e->file) return false;
    e->m.file = e->file;
    e->m.whole = e->m.size;
    e->m.ops = identify(e->file, e->m.size);
    if (!e->m.ops && packed)
    {
        gme_close(d);
        dio_seek(d, 0, SEEK_SET);
        d->ops = &vgm_ops;
        return vgm_ops.open(d, info);
    }
    if (!e->m.ops) return fail(d, "Unknown music format");
    if (!describe(d, e, info)) return false;
    if (d->probing) return true;
    if (!build(e)) return fail(d, "Out of memory");
    // Sound starts at once, however long the program takes to begin.
    uint32_t most = LEAD * e->m.rate / MIX_FRAMES * MIX_FRAMES;
    while (e->frame < most && !e->next && decoder_continue())
    {
        run(e, MIX_FRAMES, true);
        e->next = !silent(e);
    }
    e->lead = e->frame - (e->next ? MIX_FRAMES : 0);
    // KSS and HES files have numbers without a song. Those are over soon, but
    // not at once: players take a song without any frame for a broken one.
    while (!e->next && decoder_continue())
    {
        run(e, MIX_FRAMES, true);
        if (!silent(e)) { e->silent = 0, e->next = true; break; }
        e->ahead++;
        if (++e->silent * MIX_FRAMES < SILENCE * e->m.rate) continue;
        e->held = e->m.rate / 2;
        e->mute = true;
        info->total_frames = e->body = e->held;
        synth_length(&e->clock, e->body, e->fade = 0);
        break;
    }
    return true;
}

// Most headers are at the start of the file.
static bool gme_probe(decoder_t *d, track_info_t *info)
{
    gme_t *e = calloc(1, sizeof(*e));
    uint8_t *head = e ? malloc(HEAD + 16) : NULL;
    bool good = false;
    if (head)
    {
        e->m.file = head;
        e->m.size = dio_read(d, head, HEAD);
        e->m.whole = d->file_size;
        memset(head + e->m.size, 0, 16);
        e->m.ops = identify(head, e->m.size);
        good = e->m.ops && describe(d, e, info) && !e->m.cut;
    }
    free(head);
    free(e);
    if (good) return true;
    memset(info, 0, sizeof(*info));
    d->error[0] = 0;
    dio_seek(d, 0, SEEK_SET);
    bool was = d->probing;
    d->probing = true;
    good = gme_open(d, info);
    d->ops->close(d);
    d->probing = was;
    return good;
}

static unsigned gme_levels(const decoder_t *d, uint8_t level[DECODER_LEVELS])
{
    const gme_t *e = d->priv;
    if (!e || !e->pool || e->mute) return 0;
    return e->m.ops->levels ? e->m.ops->levels(e->m.state, level) : rack_levels(&e->m.rack, level);
}

const decoder_ops_t gme_ops = {.open = gme_open, .seek = gme_seek, .close = gme_close, .read16 = gme_read, .probe = gme_probe,
    .levels = gme_levels};
