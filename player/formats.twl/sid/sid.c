// Music of the Commodore 64: PSID and RSID files hold a program for it, which
// runs here on the machine of c64.c with the chips of chip.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "c64.h"
#include "formats.h"
#include "synth.h"
#include "tags.h"

enum {
    HEAD = 0x7c, MAX_FILE = HEAD + 2 + 0x10000 + 0x1000,
    SKIP = 16 * BLOCK,      // Frames at once without sound
    WARM = 4096,            // Frames that settle the filters before the target of a seek
    BEGIN = 12,             // Seconds that a program may take until the first note
    LEAD = 2,               // Seconds of silence after it to leave out at most
    SILENCE = 6,            // Seconds of silence that end a song
    QUIET = 8,              // Largest sample of silence
    SNAPS = 12,
#ifdef MUSIC_NTR
    SNAP_BYTES = 320 << 10,
#else
    SNAP_BYTES = 960 << 10,
#endif
    PAL = 985248, NTSC = 1022727,
};

typedef struct {
    bool rsid, ntsc, timer;
    uint16_t init, play, load;
    uint32_t data, size;            // Of the program in the file
    int songs, song, chips;
    uint8_t slot[SID_MOST];
    bool mos8580[SID_MOST];
} head_t;

// What a snapshot holds
typedef struct {
    c64_t c;
    uint32_t base, rest;            // Clock at the start of the next block, and its fraction of 1 / rate
} state_t;

typedef struct {
    head_t head;
    uint8_t *file, *rom, *room;
    state_t *state;                 // In room
    model_t *model[2];
    int16_t *tables[2];
    analog_t *analog;
    beat_t beat;
    desk_t desk;
    uint32_t rate, clock;
    uint32_t tail;                  // Time in the next block at which this one ended
    bool drawn;                     // The block before had sound
    uint8_t *snaps;
    uint32_t snap_step, snap_mask;
    int snap_count;
    synth_clock_t length;
    uint64_t body;                  // Frames before the fade
    uint32_t fade;
    uint64_t frame;                 // Of the machine, which starts before the song
    uint32_t lead, first;           // Frames before the song, and the first of them with sound
    int32_t mix[BLOCK], wide[BLOCK][2];
    int16_t hold[BLOCK * 2];
    int held, taken;
    bool next, mute;                // hold has the block after the silent ones; silence goes out
    uint32_t ahead, silent;         // Blocks of silence to come, and in a row
} play_t;

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

// --- Header ---------------------------------------------------------------------------------

// Windows-1252 as the format has it. "<?>" is for unknown.
static void text(track_info_t *info, const char *key, const uint8_t *in)
{
    static const uint16_t high[32] = {
        0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
        0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
    char out[32 * 3];
    int n = 0;
    if (!memcmp(in, "<?>", 4)) return;
    for (int i = 0; i < 32 && in[i]; i++)
    {
        unsigned c = in[i] >= 0x80 && in[i] < 0xa0 ? high[in[i] - 0x80] : in[i];
        if (c >= 0x800) out[n++] = 0xe0 | c >> 12, out[n++] = 0x80 | (c >> 6 & 63), out[n++] = 0x80 | (c & 63);
        else if (c >= 0x80) out[n++] = 0xc0 | c >> 6, out[n++] = 0x80 | (c & 63);
        else out[n++] = c < 32 ? ' ' : c;
    }
    if (n) format_tag(info, key, TEXT_UTF8, out, n);
}

// The place of a chip from bits 4 to 11 of its address, or -1.
static int slot_of(unsigned part)
{
    if (part & 1 || part < 0x42 || (part >= 0x80 && part < 0xe0)) return -1;
    return part < 0x80 ? (part - 0x40) >> 1 : 32 + ((part - 0xe0) >> 1);
}

static bool describe(decoder_t *d, play_t *p, const uint8_t *h, uint32_t got, uint32_t size, track_info_t *info)
{
    head_t *e = &p->head;
    if (got < 0x76 + 2 || (memcmp(h, "PSID", 4) && memcmp(h, "RSID", 4))) return fail(d, "Unknown music format");
    e->rsid = h[0] == 'R';
    unsigned version = be16(h + 4), flags = version >= 2 && got >= HEAD ? be16(h + 0x76) : 0;
    e->data = be16(h + 6);
    if (e->data < 0x76 || e->data + 3 > size) return fail(d, "Damaged SID file");
    e->load = be16(h + 8);
    e->init = be16(h + 10);
    e->play = e->rsid ? 0 : be16(h + 12);
    e->songs = be16(h + 14);
    if (e->songs < 1) e->songs = 1;
    if (e->songs > 256) e->songs = 256;
    int first = be16(h + 16);
    if (first < 1 || first > e->songs) first = 1;
    if (d->song > e->songs) return fail(d, "No such song");
    e->song = d->song ? d->song : first;
    if (flags & 1) return fail(d, "Unsupported Sidplayer data");
    if (e->rsid && flags & 2) return fail(d, "Unsupported BASIC program");
    // One bit for each song: 0 for the frames of the screen, 1 for the timer
    uint32_t speed = be32(h + 18);
    int bit = e->song - 1;
    if (bit > 31) bit = version >= 2 && !(flags & 2) ? 31 : bit & 31;
    e->timer = speed >> bit & 1;
    e->ntsc = (flags >> 2 & 3) == 2;
    // Music that does not care gets the newer chip, that from before the flag the older one.
    e->mos8580[0] = (flags >> 4 & 3) >= 2;
    e->chips = 1;
    for (int i = 1; i < SID_MOST && version >= 2u + i && got >= HEAD; i++)
    {
        int slot = slot_of(h[0x79 + i]);
        unsigned type = flags >> (4 + 2 * i) & 3;
        if (slot < 0 || (e->chips == 2 && slot == e->slot[1])) break;
        e->mos8580[i] = type ? type >= 2 : e->mos8580[0];
        e->slot[e->chips++] = slot;
    }
    text(info, "TITLE", h + 0x16);
    text(info, "ARTIST", h + 0x36);
    text(info, "ALBUM", h + 0x56);
    if (e->songs > 1)
    {
        char number[8];
        snprintf(number, sizeof(number), "%d", e->song);
        format_tag(info, "TRACKNUMBER", TEXT_LEGACY, number, strlen(number));
    }
    p->rate = SYNTH_RATE;
    p->clock = e->ntsc ? NTSC : PAL;
    p->body = (uint64_t)SYNTH_SECONDS * p->rate;
    p->fade = SYNTH_FADE * p->rate;
    synth_length(&p->length, p->body, p->fade);
    if (e->chips > 1) snprintf(info->codec, sizeof(info->codec), "%cSID", '0' + e->chips);
    else strcpy(info->codec, "SID");
    info->rate = p->rate;
    info->channels = e->chips > 1 ? 2 : 1;
    info->bits = 16;
    info->gapless = true;
    info->total_frames = p->length.end;
    info->songs = e->songs > 1 ? e->songs : 0;
    return true;
}

// --- The machine ----------------------------------------------------------------------------

static void start(play_t *p)
{
    const head_t *e = &p->head;
    c64_t *c = &p->state->c;
    p->desk.queued = 0;
    c64_reset(c, p->rom, &p->desk, e->ntsc);
    memcpy(c->ram + e->load, p->file + e->data, e->size);
    c->chips = e->chips;
    for (int i = 0; i < e->chips; i++)
    {
        if (i) c->slot[e->slot[i]] = i;
        sid_reset(c->chip + i, e->mos8580[i]);
    }
    p->state->base = p->state->rest = 0;
    p->frame = 0;
    p->drawn = false;
    if (e->rsid || (!e->play && e->timer)) c->cia[0].mask = 1;
    else if (!e->play) c->vic[0x1a] = 1;
    c->call = e->play;
    c->timer = e->timer;
    c->play = e->play;
    c->bank_play = c64_bank(e->play);
    c->play_at = c64_line(c) * c64_lines(c);
    if (!e->rsid) c->p |= 4;
    c64_call(c, e->init, e->song - 1, e->rsid ? 0x37 : c64_bank(e->init));
}

static bool build(play_t *p)
{
    const head_t *e = &p->head;
    p->room = malloc(sizeof(state_t) + 256);
    p->rom = malloc(ROM_SIZE);
    p->analog = calloc(e->chips, sizeof(*p->analog));
    if (!p->room || !p->rom || !p->analog) return false;
    p->state = c64_place(p->room);
    c64_rom(p->rom);
    for (int i = 0; i < e->chips; i++)
    {
        int kind = e->mos8580[i];
        if (!p->model[kind])
        {
            p->model[kind] = malloc(sizeof(model_t));
            p->tables[kind] = malloc(MODEL_TABLES * sizeof(int16_t));
            if (!p->model[kind] || !p->tables[kind]) return false;
            model_init(p->model[kind], kind, p->rate, p->tables[kind]);
        }
        p->desk.sid[i] = (sid_t){p->state->c.chip + i, p->analog + i, p->model[kind], &p->beat};
    }
    p->beat.scale = ((uint64_t)p->rate << (TIME + 16)) / p->clock;
    p->beat.clocks = ((uint64_t)p->clock << 24) / p->rate;
    p->snap_count = SNAP_BYTES / sizeof(state_t);
    if (p->snap_count > SNAPS) p->snap_count = SNAPS;
    p->snaps = malloc(p->snap_count * sizeof(state_t));
    if (!p->snaps) p->snap_count = 1, p->snaps = malloc(sizeof(state_t));
    if (!p->snaps) return false;
    p->snap_step = ((p->length.end + (uint64_t)(BEGIN + LEAD) * p->rate) / p->snap_count / SKIP + 1) * SKIP;
    return true;
}

static void keep(play_t *p)
{
    uint32_t i = p->frame / p->snap_step;
    if (p->frame % p->snap_step || i >= (uint32_t)p->snap_count || p->snap_mask >> i & 1) return;
    memcpy(p->snaps + i * sizeof(state_t), p->state, sizeof(state_t));
    p->snap_mask |= 1u << i;
}

// n: a multiple of BLOCK up to SKIP, with sound one of them.
static void run(play_t *p, int n, bool sound)
{
    state_t *s = p->state;
    beat_t *b = &p->beat;
    keep(p);
    if (sound && !p->drawn) for (int i = 0; i < p->head.chips; i++) sid_clear(p->desk.sid + i);
    // The program stops up to an instruction late. That is where the next block starts.
    b->sound = sound;
    b->start = s->c.now;
    b->offset = ((uint64_t)(s->c.now - s->base + 1) * b->scale >> 16) - s->rest * (b->scale >> 16) / p->rate;
    // Rounding must not count a frame twice.
    if (p->drawn && (b->offset - 1) >> TIME != (p->tail - 1) >> TIME) b->offset = p->tail;
    uint32_t total = s->rest + n * p->clock, clocks = total / p->rate;
    s->rest = total - clocks * p->rate;
    s->base += clocks;
    p->frame += n;
    c64_run(&s->c, s->base);
    sid_flush(&p->desk);
    for (int i = 0; i < p->head.chips; i++) sid_run(p->desk.sid + i, s->c.now);
    p->drawn = sound;
    if (sound) p->tail = sid_time(b, s->c.now) - (BLOCK << TIME);
}

static inline int16_t clip(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

// One block with sound to hold.
static void draw(play_t *p)
{
    run(p, BLOCK, true);
    int chips = p->head.chips;
    if (chips == 1)
    {
        memset(p->mix, 0, sizeof(p->mix));
        sid_output(p->desk.sid, p->mix);
        for (int i = 0; i < BLOCK; i++) p->hold[i] = clip(p->mix[i] * 3 >> 13);
        return;
    }
    // Left, right and the middle, not all the way to the sides. One chip alone would be as loud as above.
    static const uint8_t sides[SID_MOST][2] = {{18, 8}, {8, 18}, {12, 12}};
    int32_t (*sum)[2] = p->wide;
    memset(sum, 0, sizeof(p->wide));
    for (int k = 0; k < chips; k++)
    {
        memset(p->mix, 0, sizeof(p->mix));
        sid_output(p->desk.sid + k, p->mix);
        int left = sides[k][0], right = sides[k][1];
        for (int i = 0; i < BLOCK; i++)
        {
            int32_t v = p->mix[i] >> 6;
            sum[i][0] += v * left;
            sum[i][1] += v * right;
        }
    }
    for (int i = 0; i < BLOCK; i++) p->hold[i * 2] = clip(sum[i][0] >> 10), p->hold[i * 2 + 1] = clip(sum[i][1] >> 10);
}

static int channels(const play_t *p) { return p->head.chips > 1 ? 2 : 1; }

static bool silent(const play_t *p)
{
    for (int i = 0; i < BLOCK * channels(p); i++) if ((unsigned)(p->hold[i] + QUIET) > 2 * QUIET) return false;
    return true;
}

// The next block to hear. In silence the machine runs ahead, to find out
// whether anything comes. False: nothing.
static bool block(play_t *p)
{
    for (int i = 0; i < 3 && !p->next; i++)
    {
        draw(p);
        if (!silent(p)) { p->silent = 0, p->next = true; break; }
        p->ahead++;
        if (++p->silent * BLOCK >= SILENCE * p->rate) return false;
    }
    p->mute = p->ahead;
    if (p->ahead) p->ahead--;
    else p->next = false;
    p->held = BLOCK;
    p->taken = 0;
    return true;
}

static void forget(play_t *p)
{
    p->held = p->taken = 0;
    p->ahead = p->silent = 0;
    p->next = p->mute = false;
}

// --- Decoder --------------------------------------------------------------------------------

static int psid_read(decoder_t *d, int16_t *out, int max_frames)
{
    play_t *p = d->priv;
    int n = synth_want(&p->length, max_frames), done = 0, wide = channels(p);
    while (done < n)
    {
        if (p->taken == p->held && !block(p))
        {
            synth_length(&p->length, p->length.pos + done, 0);
            n = done;
            break;
        }
        int count = p->held - p->taken;
        if (count > n - done) count = n - done;
        if (p->mute) memset(out + done * wide, 0, count * wide * 2);
        else memcpy(out + done * wide, p->hold + p->taken * wide, count * wide * 2);
        p->taken += count;
        done += count;
    }
    synth_advance(&p->length, out, n, wide);
    return n;
}

static uint64_t psid_seek(decoder_t *d, uint64_t frame)
{
    play_t *p = d->priv;
    synth_length(&p->length, p->body, p->fade);
    if (frame > p->length.end) frame = p->length.end;
    // Whole blocks, and a little sound before the target to settle.
    uint64_t full = frame + p->lead, target = full / BLOCK * BLOCK, quiet = target > p->first + WARM ? target - WARM : p->first;
    uint32_t best = quiet / p->snap_step;
    if (best >= (uint32_t)p->snap_count) best = p->snap_count - 1;
    while (!(p->snap_mask >> best & 1)) best--;
    uint64_t snap = (uint64_t)best * p->snap_step;
    if (p->frame > quiet || p->frame < snap)
    {
        memcpy(p->state, p->snaps + best * sizeof(state_t), sizeof(state_t));
        p->frame = snap;
    }
    p->drawn = false;
    forget(p);
    while (p->frame < quiet)
    {
        uint32_t n = SKIP - p->frame % SKIP;
        run(p, quiet - p->frame < n ? quiet - p->frame : n, false);
        // Stopped: from here on.
        if (!decoder_continue()) quiet = p->frame, target = quiet + WARM, full = target;
    }
    while (p->frame < target) draw(p);
    if (full > target && block(p)) p->taken = full - target;
    p->length.pos = full > p->lead ? full - p->lead : 0;
    if (p->length.pos > p->length.end) p->length.pos = p->length.end;
    return p->length.pos;
}

static void psid_close(decoder_t *d)
{
    play_t *p = d->priv;
    if (!p) return;
    free(p->file);
    free(p->rom);
    free(p->room);
    free(p->analog);
    free(p->snaps);
    for (int i = 0; i < 2; i++) free(p->model[i]), free(p->tables[i]);
    free(p);
    d->priv = NULL;
}

// Nothing to hear from the chips, whatever time passes.
static bool asleep(const play_t *p)
{
    for (int i = 0; i < p->head.chips; i++) if (!sid_silent(p->state->c.chip + i)) return false;
    return true;
}

static bool psid_open(decoder_t *d, track_info_t *info)
{
    play_t *p = calloc(1, sizeof(*p));
    d->priv = p;
    if (!p) return fail(d, "Out of memory");
    uint32_t size;
    p->file = dio_load(d, MAX_FILE, &size);
    if (!p->file) return false;
    head_t *e = &p->head;
    if (!describe(d, p, p->file, size, size, info)) return false;
    // Without an address in the header it comes before the program.
    if (!e->load) e->load = le16(p->file + e->data), e->data += 2;
    if (!e->init) e->init = e->load;
    e->size = size - e->data;
    if (e->size > 0x10000u - e->load) e->size = 0x10000 - e->load;
    if (d->probing) return true;
    if (!build(p)) return fail(d, "Out of memory");
    // The song starts with its first note, however long the program takes to begin.
    start(p);
    // Samples through the volume register count as notes.
    uint32_t most = BEGIN * p->rate / BLOCK * BLOCK, begin = 0;
    for (unsigned volume = 0, now, moves = 0; p->frame < most && asleep(p) && moves < 4 && decoder_continue(); volume = now)
    {
        run(p, BLOCK, false);
        now = p->state->c.chip[0].regs[24] & 15;
        moves = now != volume ? moves + 1 : 0;
        begin = p->frame > (moves + 1) * BLOCK ? p->frame - (moves + 1) * BLOCK : 0;
    }
    start(p);
    p->snap_mask = 0;
    while (p->frame < begin && decoder_continue()) run(p, begin - p->frame < SKIP ? begin - p->frame : SKIP, false);
    p->first = p->frame;
    begin = p->frame + LEAD * p->rate / BLOCK * BLOCK;
    while (p->frame < begin && !p->next && decoder_continue())
    {
        draw(p);
        p->next = !silent(p);
    }
    p->lead = p->frame - (p->next ? BLOCK : 0);
    // Some numbers have no song. Those are over soon, but not at once: players
    // take a song without any frame for a broken one.
    while (!p->next && decoder_continue())
    {
        draw(p);
        if (!silent(p)) { p->silent = 0, p->next = true; break; }
        p->ahead++;
        if (++p->silent * BLOCK < SILENCE * p->rate) continue;
        p->held = BLOCK;
        p->mute = true;
        info->total_frames = p->body = p->rate / 2;
        synth_length(&p->length, p->body, p->fade = 0);
        break;
    }
    return true;
}

static bool psid_probe(decoder_t *d, track_info_t *info)
{
    uint8_t head[HEAD + 4] = {0};
    size_t got = dio_read(d, head, sizeof(head));
    play_t *p = calloc(1, sizeof(*p));
    if (!p) return fail(d, "Out of memory");
    bool good = false;
    // Packed files need a look at the whole.
    bool packed = head[0] == 0x1f && head[1] == 0x8b;
    if (!packed) good = describe(d, p, head, got, d->file_size, info);
    free(p);
    if (!packed) return good;
    dio_seek(d, 0, SEEK_SET);
    bool was = d->probing;
    d->probing = true;
    good = psid_open(d, info);
    psid_close(d);
    d->probing = was;
    return good;
}

static unsigned psid_levels(const decoder_t *d, uint8_t level[DECODER_LEVELS])
{
    const play_t *p = d->priv;
    unsigned n = 0;
    if (!p || !p->state || p->mute) return 0;
    for (int i = 0; i < p->head.chips; i++) n += sid_levels(p->state->c.chip + i, p->desk.sid[i].model, level + n);
    return n;
}

const decoder_ops_t sid_ops = {.open = psid_open, .seek = psid_seek, .close = psid_close, .read16 = psid_read, .probe = psid_probe,
    .levels = psid_levels};
