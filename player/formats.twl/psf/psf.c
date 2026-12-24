// PlayStation music (.psf, .minipsf): a program that plays one song.
#include <stdlib.h>
#include <string.h>
#include "container.h"
#include "psx.h"
#include "synth.h"
#include "tags.h"

enum {
    VERSION = 0x01, HEADER = 0x800, HEAD = 0x38, BLOCK = 512,
    ALL_LINES = LINES + (SPU_RAM >> LINE_BITS), LINE = 1 << LINE_BITS,
    CHECKPOINTS = 16, CHECK_SECONDS = 8, SLOTS = 512, UNDO = 4096, EMPTY = 0xffff,
};

// Checkpoints keep the state of the chips, and an undo log the memory: the
// first write to a line after a checkpoint saves what was there.
typedef struct { uint16_t line, slot; } undo_t;     // slot EMPTY: the line was all zero

typedef struct {
    uint64_t frame;
    unsigned undo;              // First entry of the log that belongs to it
} checkpoint_t;

typedef struct {
    psfc_sink_t sink;
    decoder_t *d;
    psx_t psx;
    uint8_t head[HEAD];
    uint32_t text, pc, gp, sp;
    bool have_program, european;
    psfc_tags_t tags;
    synth_clock_t clock;
    int16_t held[BLOCK * 2];    // One block of output
    int held_at, held_count;
    uint64_t made;              // Frames taken from the machine
    checkpoint_t check[CHECKPOINTS];
    unsigned checks, undos, unused;
    uint32_t check_every;
    bool broken;                // The log has no room even for the first checkpoint
    uint8_t *states;            // Of the chips
    size_t state_bytes;
    uint8_t *slots;
    undo_t undo[UNDO];
    uint16_t free_slot[SLOTS];
} psf_t;

static bool fail(decoder_t *d, const char *text)
{
    if (!d->error[0]) snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

// --- Loading ----------------------------------------------------------------

static bool begin(psfc_sink_t *sink, unsigned depth)
{
    memset(((psf_t *)sink)->head, 0, HEAD);
    return true;
}

static bool data(psfc_sink_t *sink, uint32_t at, const uint8_t *in, uint32_t n)
{
    psf_t *s = (psf_t *)sink;
    if (at < HEAD)
    {
        uint32_t k = HEAD - at < n ? HEAD - at : n;
        memcpy(s->head + at, in, k);
        in += k;
        n -= k;
        at += k;
        if (at < HEAD) return true;
        if (memcmp(s->head, "PS-X EXE", 8)) return fail(s->d, "No PlayStation program in this file");
        s->text = le32(s->head + 0x18);
        if (!s->have_program)
        {
            // The first one is the deepest library. It decides where to start.
            s->pc = le32(s->head + 0x10);
            s->gp = le32(s->head + 0x14);
            s->sp = le32(s->head + 0x30) + le32(s->head + 0x34);
        }
        s->have_program = true;
    }
    if (at < HEADER)
    {
        uint32_t k = HEADER - at < n ? HEADER - at : n;
        // "Sony Computer Entertainment Inc. for Europe area"
        for (uint32_t i = 0; i + 10 <= k; i++) if (!memcmp(in + i, "for Europe", 10)) s->european = true;
        in += k;
        n -= k;
        at += k;
    }
    if (n > PSX_RAM || at - HEADER > PSX_RAM) return fail(s->d, "Program too large");
    uint32_t to = (s->text + (at - HEADER)) & (PSX_RAM - 1);
    while (n)
    {
        uint32_t k = PSX_RAM - to < n ? PSX_RAM - to : n;
        memcpy(s->psx.ram + to, in, k);
        in += k;
        n -= k;
        to = 0;
    }
    return true;
}

static bool end(psfc_sink_t *sink, uint32_t size) { return size >= HEADER; }

// Everything as it is at the start of the song.
static bool load(psf_t *s)
{
    psx_t *p = &s->psx;
    memset(p->ram - LINES, 0, LINES + PSX_RAM);
    mips_flush(p->trans);
    psx_reset(p);
    s->have_program = s->european = false;
    if (!psfc_load(s->d, VERSION, &s->tags, &s->sink)) return false;
    if (!s->have_program) return fail(s->d, "No program in this file");
    psx_refresh(p, s->tags.refresh ? s->tags.refresh : s->european ? 50 : 60);
    p->pc = s->pc & ~3u;
    p->r[28] = s->gp;
    p->r[29] = p->r[30] = s->sp ? s->sp : 0x801fff00;
    p->r[31] = p->pc;
    s->made = 0;
    return true;
}

// --- Checkpoints ------------------------------------------------------------

static uint8_t *line_at(psf_t *s, unsigned line)
{
    return line < LINES ? s->psx.ram + (line << LINE_BITS) : spu_ram(s->psx.spu) + ((line - LINES) << LINE_BITS);
}

static bool empty(const uint8_t *p)
{
    const uint32_t *w = (const uint32_t *)p;
    for (unsigned i = 0; i < LINE / 4; i += 4) if (w[i] | w[i+1] | w[i+2] | w[i+3]) return false;
    return true;
}

// Saves or restores all but the memory. Returns the size.
static size_t chips(psf_t *s, uint8_t *at, bool load)
{
    psx_t *p = &s->psx;
    void *part[3] = {p->r, &p->time};
    size_t n[3] = {offsetof(psx_t, ram), offsetof(psx_t, spu) - offsetof(psx_t, time)}, all = 0;
    n[2] = spu_state(p->spu, &part[2]);
    for (unsigned i = 0; i < 3; i++)
    {
        if (at && load) memcpy(part[i], at + all, n[i]);
        else if (at) memcpy(at + all, part[i], n[i]);
        all += (n[i] + 7) & ~(size_t)7;
    }
    return all;
}

// Forgets checkpoint k, which is not the first one. A line that also has an
// older entry in the log of the one before does not need the newer one.
static void forget(psf_t *s, unsigned k)
{
    uint32_t seen[ALL_LINES / 32] = {0};
    unsigned from = s->check[k-1].undo, mid = s->check[k].undo, to = k + 1 < s->checks ? s->check[k+1].undo : s->undos, at = mid;
    for (unsigned i = from; i < mid; i++) seen[s->undo[i].line >> 5] |= 1u << (s->undo[i].line & 31);
    for (unsigned i = mid; i < to; i++)
    {
        undo_t u = s->undo[i];
        if (!(seen[u.line >> 5] >> (u.line & 31) & 1)) s->undo[at++] = u;
        else if (u.slot != EMPTY) s->free_slot[s->unused++] = u.slot;
    }
    unsigned gone = to - at;
    memmove(s->undo + at, s->undo + to, (s->undos - to) * sizeof(undo_t));
    s->undos -= gone;
    for (unsigned i = k; i + 1 < s->checks; i++)
    {
        s->check[i] = s->check[i+1];
        s->check[i].undo -= gone;
        memcpy(s->states + i * s->state_bytes, s->states + (i + 1) * s->state_bytes, s->state_bytes);
    }
    s->checks--;
}

static void touch(psx_t *p, unsigned line)
{
    psf_t *s = p->owner;
    if (s->broken || !s->checks) return;
    const uint8_t *at = line_at(s, line);
    bool zero = empty(at);
    while (s->undos == UNDO || (!zero && !s->unused))
    {
        if (s->checks == 1)
        {
            // Going back means to load the song again.
            s->broken = true;
            s->checks = 0;
            return;
        }
        // The shortest step goes, of those the oldest.
        unsigned best = 1;
        uint64_t least = ~0ull;
        for (unsigned i = 1; i < s->checks; i++)
        {
            uint64_t span = (i + 1 < s->checks ? s->check[i+1].frame : s->made) - s->check[i-1].frame;
            if (span < least) best = i, least = span;
        }
        forget(s, best);
    }
    undo_t u = {line, EMPTY};
    if (!zero)
    {
        u.slot = s->free_slot[--s->unused];
        memcpy(s->slots + u.slot * LINE, at, LINE);
    }
    s->undo[s->undos++] = u;
}

static void all_clean(psf_t *s)
{
    uint32_t *map = (uint32_t *)psx_map(&s->psx);
    for (unsigned i = 0; i < LINES / 4; i++) map[i] |= MAP_CLEAN * 0x01010101u;
    memset(spu_clean(s->psx.spu), 1, SPU_RAM >> LINE_BITS);
}

static void save(psf_t *s)
{
    if (s->broken || (s->checks && s->made < s->check[s->checks-1].frame + s->check_every)) return;
    if (s->checks == CHECKPOINTS)
    {
        for (unsigned i = 1; i < s->checks; i++) forget(s, i);      // Every second one
        s->check_every *= 2;
        if (s->made < s->check[s->checks-1].frame + s->check_every) return;
    }
    s->check[s->checks] = (checkpoint_t){s->made, s->undos};
    chips(s, s->states + s->checks++ * s->state_bytes, false);
    all_clean(s);
}

static void restore(psf_t *s, unsigned k)
{
    uint32_t seen[ALL_LINES / 32] = {0};
    spu_quiet(s->psx.spu);
    for (unsigned i = s->check[k].undo; i < s->undos; i++)
    {
        undo_t u = s->undo[i];
        if (u.slot != EMPTY) s->free_slot[s->unused++] = u.slot;
        if (seen[u.line >> 5] >> (u.line & 31) & 1) continue;
        seen[u.line >> 5] |= 1u << (u.line & 31);
        if (u.slot == EMPTY) memset(line_at(s, u.line), 0, LINE);
        else memcpy(line_at(s, u.line), s->slots + u.slot * LINE, LINE);
    }
    s->undos = s->check[k].undo;
    s->checks = k + 1;
    mips_flush(s->psx.trans);
    memset(psx_map(&s->psx), 0, LINES);
    all_clean(s);
    chips(s, s->states + k * s->state_bytes, true);
    spu_restored(s->psx.spu);
    s->made = s->check[k].frame;
}

// --- Decoder ----------------------------------------------------------------

static void psf_close(decoder_t *d)
{
    psf_t *s = d->priv;
    if (!s) return;
    psx_free(&s->psx);
    free(s->states);
    free(s->slots);
    free(s);
    d->priv = NULL;
}

static void describe(const psfc_tags_t *tags, track_info_t *info, synth_clock_t *clock)
{
    uint64_t body;
    uint32_t fade;
    psfc_length(tags, PSX_RATE, &body, &fade);
    synth_length(clock, body, fade);
    strcpy(info->codec, "PSF");
    info->rate = PSX_RATE;
    info->channels = 2;
    info->bits = 16;
    info->total_frames = clock->end;
}

static bool psf_probe(decoder_t *d, track_info_t *info)
{
    psfc_tags_t tags;
    synth_clock_t clock = {0};
    if (!psfc_tags(d, info, VERSION, &tags)) return false;
    describe(&tags, info, &clock);
    return true;
}

static bool psf_open(decoder_t *d, track_info_t *info)
{
    psf_t *s = calloc(1, sizeof(*s));
    if (!s) return fail(d, "Out of memory");
    d->priv = s;
    s->d = d;
    s->sink = (psfc_sink_t){begin, data, end, NULL, NULL};
    if (!psfc_tags(d, info, VERSION, &s->tags)) return false;
    describe(&s->tags, info, &s->clock);
    s->psx.owner = s;
    if (!psx_init(&s->psx)) return fail(d, "Out of memory");
    if (!(s->tags.trial & 2)) s->psx.trans = mips_open(&s->psx);
    s->state_bytes = chips(s, NULL, false);
    s->states = malloc(s->state_bytes * CHECKPOINTS);
    s->slots = malloc(SLOTS * LINE);
    if (!s->states || !s->slots) return fail(d, "Out of memory");
    if (!load(s)) return false;
    for (unsigned i = 0; i < SLOTS; i++) s->free_slot[s->unused++] = SLOTS - 1 - i;
    s->check_every = CHECK_SECONDS * PSX_RATE;
    s->psx.touch = touch;
    save(s);
    return true;
}

static void step(psf_t *s, int16_t *out, int frames)
{
    spu_open_block(s->psx.spu, out, frames);
    psx_run(&s->psx, (int64_t)(s->made + frames) * SPU_CYCLES);
    s->made += frames;
}

// The next block of the machine, into held.
static void make(psf_t *s)
{
    step(s, s->held, BLOCK);
    s->held_at = 0;
    s->held_count = BLOCK;
}

static int psf_read16(decoder_t *d, int16_t *out, int max)
{
    psf_t *s = d->priv;
    int n = synth_want(&s->clock, max);
    if (n <= 0) return 0;
    if (s->held_at == s->held_count)
    {
        spu_borrow(s->psx.spu);
        save(s);
        make(s);
    }
    if (n > s->held_count - s->held_at) n = s->held_count - s->held_at;
    const int16_t *p = s->held + 2 * s->held_at;
    if (s->tags.gain == 4096) memcpy(out, p, n * 4);
    else
        for (int i = 0; i < 2 * n; i++)
        {
            int32_t v = (int32_t)(p[i] * (int64_t)s->tags.gain >> 12);
            out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
    s->held_at += n;
    synth_advance(&s->clock, out, n, 2);
    return n;
}

// Without the file there is only silence.
static bool again(psf_t *s)
{
    // A song that is half loaded would be of no use, so this cannot be stopped.
    bool (*poll)(void) = decoder_poll;
    decoder_poll = NULL;
    const bool done = load(s);
    decoder_poll = poll;
    return done;
}

static uint64_t psf_seek(decoder_t *d, uint64_t frame)
{
    enum { SETTLE = PSX_RATE / 4 };         // Rendered before the target, for the reverb
    psf_t *s = d->priv;
    if (frame > s->clock.end) frame = s->clock.end;
    // Blocks keep their places, so that the result does not depend on the way.
    uint64_t block = frame / BLOCK * BLOCK, loud = block > SETTLE ? (block - SETTLE) / BLOCK * BLOCK : 0;
    s->held_at = s->held_count = 0;
    if (s->made > block || s->made < loud)
    {
        int best = -1;
        for (unsigned i = 0; i < s->checks; i++) if (s->check[i].frame <= loud) best = i;
        if (s->made > block || (best >= 0 && s->check[best].frame > s->made))
        {
            if (best >= 0) restore(s, best);
            else if (!again(s))
            {
                s->psx.dead = true;
                s->clock.pos = s->clock.end;
                return s->clock.end;
            }
        }
        spu_mute(s->psx.spu, true);
        bool on = true;
        while (s->made < block && (s->made < loud || !spu_echoes(s->psx.spu)) && (on = decoder_continue()))
        {
            save(s);
            step(s, NULL, BLOCK);
        }
        spu_mute(s->psx.spu, false);
        if (!on) frame = block = s->made;
    }
    while (s->made < block && decoder_continue()) make(s);
    if (s->made < block) frame = block = s->made;
    s->held_at = s->held_count = 0;
    if (frame > block && frame < s->clock.end)
    {
        make(s);
        s->held_at = (int)(frame - block);
    }
    s->clock.pos = frame;
    return frame;
}

static unsigned psf_levels(const decoder_t *d, uint8_t level[DECODER_LEVELS])
{
    const psf_t *s = d->priv;
    return spu_levels(s->psx.spu, level);
}

const decoder_ops_t psf_ops = {
    .open = psf_open, .seek = psf_seek, .close = psf_close, .read16 = psf_read16, .probe = psf_probe, .levels = psf_levels,
};
