// Game Boy Advance music (.gsf, .minigsf): a cartridge that plays one song.
#include <stdlib.h>
#include <string.h>
#include "container.h"
#include "gba.h"
#include "synth.h"
#include "tags.h"

enum {
    VERSION = 0x22, HEADER = 12,
    // ROM_LIMIT: pages with data, of 32 KiB each
#ifdef MUSIC_NTR
    ROM_LIMIT = 32, CHECK_BYTES = 128 * 1024,
#else
    ROM_LIMIT = 200, CHECK_BYTES = 512 * 1024,
#endif
    CHECKPOINTS = 24, CHECK_SECONDS = 8,
    CHUNK_BITS = 10, CHUNKS = (EWRAM + IWRAM) >> CHUNK_BITS,
};

// A library in memory. Songs of a set share it, and the next song usually
// opens while the last one still plays.
typedef struct library {
    struct library *next;
    char *path;
    uint32_t bytes, entry;
    unsigned users;
    uint8_t *page[ROM_PAGES];
} library_t;
static library_t *libraries;

typedef struct {
    uint64_t frame;
    uint32_t bytes;
    uint8_t *data;              // Machine, sound, driver, map of RAM chunks, chunks
} checkpoint_t;

typedef struct {
    psfc_sink_t sink;
    decoder_t *d;
    gba_t gba;
    library_t *library;
    uint8_t *page[ROM_PAGES];   // Own pages, library pages or the empty page
    uint8_t own[ROM_PAGES / 8];
    uint8_t *empty;
    unsigned pages;
    uint32_t entry, base;       // Load address of the program being read
    uint32_t start;
    bool have_entry, clean;     // clean: only the library is loaded so far
    uint8_t head[HEADER];
    psfc_tags_t tags;
    synth_clock_t clock;
    int32_t gain;
    int16_t *held;              // One block of output
    int held_at, held_count;
    uint64_t made;              // Frames taken from the machine
    checkpoint_t check[CHECKPOINTS];
    unsigned checks;
    uint8_t *pool;              // Data of all checkpoints, in order
    uint32_t pool_bytes, check_bytes, check_every;
} gsf_t;

static bool fail(decoder_t *d, const char *text)
{
    snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

// --- Loading ----------------------------------------------------------------

static void drop(library_t *l)
{
    if (!l || --l->users) return;
    for (library_t **p = &libraries; *p; p = &(*p)->next)
        if (*p == l)
        {
            *p = l->next;
            break;
        }
    for (unsigned i = 0; i < ROM_PAGES; i++) free(l->page[i]);
    free(l->path);
    free(l);
}

static bool cached(psfc_sink_t *sink, const char *path, uint32_t bytes)
{
    gsf_t *s = (gsf_t *)sink;
    if (!s->clean || s->library) return false;
    for (library_t *l = libraries; l; l = l->next)
        if (l->bytes == bytes && !strcmp(l->path, path))
        {
            l->users++;
            s->library = l;
            memcpy(s->page, l->page, sizeof(s->page));
            s->entry = l->entry;
            s->have_entry = true;
            s->clean = false;
            return true;
        }
    return false;
}

static void loaded(psfc_sink_t *sink, const char *path, uint32_t bytes)
{
    gsf_t *s = (gsf_t *)sink;
    // The first library with everything it needs, before the song itself.
    if (!s->clean || !s->have_entry || s->entry >> 24 != 8) return;
    s->clean = false;
    size_t n = strlen(path) + 1;
    library_t *l = calloc(1, sizeof(*l));
    if (!l || !(l->path = malloc(n)))
    {
        free(l);
        return;
    }
    memcpy(l->path, path, n);
    l->bytes = bytes;
    l->entry = s->entry;
    l->users = 1;
    memcpy(l->page, s->page, sizeof(l->page));
    memset(s->own, 0, sizeof(s->own));
    s->library = l;
    l->next = libraries;
    libraries = l;
}

static bool begin(psfc_sink_t *sink, unsigned depth)
{
    gsf_t *s = (gsf_t *)sink;
    if (!depth) s->clean = false;
    memset(s->head, 0, HEADER);
    return true;
}

static uint8_t *own_page(gsf_t *s, unsigned i)
{
    if (s->own[i >> 3] >> (i & 7) & 1) return s->page[i];
    uint8_t *p = s->pages < ROM_LIMIT ? malloc(PAGE + PAD) : NULL;
    if (!p)
    {
        fail(s->d, "Game too large for the memory");
        return NULL;
    }
    if (s->page[i]) memcpy(p, s->page[i], PAGE);
    else memset(p, 0, PAGE);
    s->pages++;
    s->own[i >> 3] |= 1 << (i & 7);
    return s->page[i] = p;
}

static bool zeros(const uint8_t *p, uint32_t n)
{
    for (; n && (uintptr_t)p & 3; n--) if (*p++) return false;
    for (; n >= 4; n -= 4, p += 4) if (*(const uint32_t *)p) return false;
    while (n--) if (*p++) return false;
    return true;
}

static bool data(psfc_sink_t *sink, uint32_t at, const uint8_t *p, uint32_t n)
{
    gsf_t *s = (gsf_t *)sink;
    if (at < HEADER)
    {
        uint32_t k = HEADER - at < n ? HEADER - at : n;
        memcpy(s->head + at, p, k);
        p += k;
        n -= k;
        at += k;
        if (at < HEADER) return true;
        uint32_t entry = le32(s->head);
        s->base = le32(s->head + 4);
        if (!s->have_entry) s->entry = entry;
        s->have_entry = true;
        if (s->base >> 24 != 2) s->base &= 0x01ffffff;
        if (!n) return true;
    }
    uint32_t to = s->base + (at - HEADER);
    if (s->base >> 24 == 2)
    {
        to &= 0xffffff;
        if (to >= EWRAM || n > EWRAM - to) return fail(s->d, "Program too large");
        memcpy(s->gba.ram + to, p, n);
        return true;
    }
    if (at > 0x02000000 || to >= 0x02000000 || n > 0x02000000 - to) return fail(s->d, "Program too large");
    while (n)
    {
        unsigned i = to >> PAGE_BITS, off = to & (PAGE - 1), run = PAGE - off < n ? PAGE - off : n;
        if (s->page[i] || !zeros(p, run))
        {
            uint8_t *page = own_page(s, i);
            if (!page) return false;
            memcpy(page + off, p, run);
        }
        to += run;
        p += run;
        n -= run;
    }
    return true;
}

static bool end(psfc_sink_t *sink, uint32_t size) { return size >= HEADER; }

// Every page is followed by the start of the next one, so that transfers of
// several words need only one look-up.
static void join_pages(gsf_t *s)
{
    for (unsigned i = 0; i < ROM_PAGES; i++) if (!s->page[i]) s->page[i] = s->empty;
    for (unsigned i = 0; i < ROM_PAGES; i++)
    {
        if (s->page[i] == s->empty) continue;
        bool own = s->own[i >> 3] >> (i & 7) & 1;
        // A shared page before an own one keeps what its library had there.
        if (own || !s->library || s->library->users == 1)
            memcpy(s->page[i] + PAGE, s->page[(i + 1) % ROM_PAGES], PAD);
    }
}

// --- Checkpoints ------------------------------------------------------------

typedef struct { uint8_t *at; uint32_t bytes; bool load; } pack_t;

static void pack(pack_t *p, void *data, uint32_t n)
{
    if (p->at)
    {
        if (p->load) memcpy(data, p->at, n);
        else memcpy(p->at, data, n);
        p->at += n;
    }
    p->bytes += n;
}

static uint32_t machine(gsf_t *s, uint8_t *at, bool load)
{
    gba_t *g = &s->gba;
    pack_t p = {at, 0, load};
    void *state;
    size_t n;
    pack(&p, g->r, offsetof(gba_t, page) - offsetof(gba_t, r));
    pack(&p, &g->time, offsetof(gba_t, sound) - offsetof(gba_t, time));
    n = sound_state(g->sound, &state);
    pack(&p, state, n);
    if (g->mp2k && (n = mp2k_state(g->mp2k, &state))) pack(&p, state, n);
    // Only the parts of RAM in use
    uint8_t used[CHUNKS / 8] = {0};
    if (!load)
        for (unsigned i = 0; i < CHUNKS; i++)
            if (!zeros(g->ram + (i << CHUNK_BITS), 1 << CHUNK_BITS)) used[i >> 3] |= 1 << (i & 7);
    pack(&p, used, sizeof(used));
    for (unsigned i = 0; i < CHUNKS; i++)
        if (used[i >> 3] >> (i & 7) & 1) pack(&p, g->ram + (i << CHUNK_BITS), 1 << CHUNK_BITS);
        else if (load) memset(g->ram + (i << CHUNK_BITS), 0, 1 << CHUNK_BITS);
    return p.bytes;
}

static void save(gsf_t *s, uint64_t frame)
{
    if (s->checks && frame < s->check[s->checks - 1].frame + s->check_every) return;
    uint32_t n = machine(s, NULL, false);
    while (s->checks == CHECKPOINTS || s->check_bytes + n > s->pool_bytes)
    {
        // Every second one goes, the first stays.
        if (!s->checks) return;
        unsigned kept = 1;
        uint32_t at = s->check[0].bytes;
        for (unsigned i = 2; i < s->checks; i += 2)
        {
            checkpoint_t c = s->check[i];
            memmove(s->pool + at, c.data, c.bytes);
            c.data = s->pool + at;
            at += c.bytes;
            s->check[kept++] = c;
        }
        bool full = s->checks == 1;
        s->checks = kept;
        s->check_bytes = at;
        s->check_every *= 2;
        if (full || frame < s->check[kept - 1].frame + s->check_every) return;
    }
    uint8_t *p = s->pool + s->check_bytes;
    machine(s, p, false);
    s->check[s->checks++] = (checkpoint_t){frame, n, p};
    s->check_bytes += n;
}

static void restore(gsf_t *s, const checkpoint_t *c)
{
    machine(s, c->data, true);
    trans_flush(s->gba.trans);
}

// --- Decoder ----------------------------------------------------------------

static void gsf_close(decoder_t *d)
{
    gsf_t *s = d->priv;
    if (!s) return;
    gba_free(&s->gba);
    free(s->pool);
    for (unsigned i = 0; i < ROM_PAGES; i++) if (s->own[i >> 3] >> (i & 7) & 1) free(s->page[i]);
    drop(s->library);
    free(s->empty);
    free(s->held);
    free(s);
    d->priv = NULL;
}

static void describe(gsf_t *s, track_info_t *info)
{
    uint64_t body;
    uint32_t fade;
    psfc_length(&s->tags, SYNTH_RATE, &body, &fade);
    synth_length(&s->clock, body, fade);
    strcpy(info->codec, "GSF");
    info->rate = SYNTH_RATE;
    info->channels = 2;
    info->bits = 16;
    info->total_frames = s->clock.end;
}

static bool gsf_probe(decoder_t *d, track_info_t *info)
{
    gsf_t *s = calloc(1, sizeof(*s));
    if (!s) return fail(d, "Out of memory");
    bool ok = psfc_tags(d, info, VERSION, &s->tags);
    if (ok) describe(s, info);
    free(s);
    return ok;
}

// Runs the start of the song in silence, to see whether the program really
// contains the driver that mp2k.c replaces.
static bool try_mixer(gsf_t *s, uint32_t entry)
{
    enum { TRIAL = 5 };
    gba_t *g = &s->gba;
    g->hook = mp2k_address(g->mp2k);
    gba_reset(g, entry);
    sound_mute(g->sound);
    int verdict = 0;
    for (int64_t t = 0; !verdict && t < (int64_t)TRIAL * GBA_CLOCK; t += FRAME_CYCLES)
    {
        if (!decoder_continue()) return fail(s->d, "Stopped");
        gba_run(g, t);
        verdict = mp2k_verdict(g->mp2k);
    }
    g->native = verdict > 0 || (!verdict && mp2k_plausible(g->mp2k));
    if (!g->native)
    {
        g->hook = 0;
        mp2k_close(g->mp2k);
        g->mp2k = NULL;
    }
    memset(g->ram, 0, EWRAM + IWRAM + VRAM);
    trans_flush(g->trans);
    return true;
}

static bool gsf_open(decoder_t *d, track_info_t *info)
{
    gsf_t *s = calloc(1, sizeof(*s));
    if (!s) return fail(d, "Out of memory");
    d->priv = s;
    s->d = d;
    s->sink = (psfc_sink_t){begin, data, end, cached, loaded};
    s->clean = true;
    s->check_every = CHECK_SECONDS * SYNTH_RATE;
    if (!psfc_tags(d, info, VERSION, &s->tags)) return false;
    describe(s, info);
    s->gain = s->tags.gain;
    s->empty = calloc(1, PAGE + PAD);
    s->held = malloc(SOUND_BLOCK * 4);
    if (!s->empty || !s->held || !gba_init(&s->gba, s->page)) return fail(d, "Out of memory");
    if (!psfc_load(d, VERSION, &s->tags, &s->sink)) return false;
    if (!s->have_entry) return fail(d, "No program in this file");
    join_pages(s);
    gba_map(&s->gba);
    bool ram = s->entry >> 24 == 2;
    if (!ram) s->gba.mp2k = s->tags.trial & 1 ? NULL : mp2k_open(&s->gba);
    if (!(s->tags.trial & 2)) s->gba.trans = trans_open(&s->gba);
    uint32_t entry = ram ? s->entry & 0x0203fffc : 0x08000000 | (s->entry & 0x01fffffc);
    if (s->gba.mp2k && !try_mixer(s, entry)) return false;
    gba_reset(&s->gba, entry);
    // With less memory seeking takes longer.
    for (s->pool_bytes = CHECK_BYTES; !(s->pool = malloc(s->pool_bytes)); s->pool_bytes /= 2)
        if (s->pool_bytes < 32 * 1024) return fail(d, "Out of memory");
    save(s, 0);
    if (!s->checks) return fail(d, "Out of memory");
    return true;
}

// The next block of the machine, into held.
static void make(gsf_t *s, int frames)
{
    gba_run(&s->gba, sound_time(s->made + frames + SOUND_LAG));
    sound_take(s->gba.sound, s->held, frames, s->made);
    s->made += frames;
    s->held_at = 0;
    s->held_count = frames;
}

static int gsf_read16(decoder_t *d, int16_t *out, int max)
{
    gsf_t *s = d->priv;
    int n = synth_want(&s->clock, max);
    if (n <= 0) return 0;
    if (s->held_at == s->held_count)
    {
        save(s, s->made);
        make(s, SOUND_BLOCK);
    }
    if (n > s->held_count - s->held_at) n = s->held_count - s->held_at;
    const int16_t *p = s->held + 2 * s->held_at;
    if (s->gain == 4096) memcpy(out, p, n * 4);
    else
        for (int i = 0; i < 2 * n; i++)
        {
            int32_t v = (int32_t)(p[i] * (int64_t)s->gain >> 12);
            out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
    s->held_at += n;
    synth_advance(&s->clock, out, n, 2);
    return n;
}

static uint64_t gsf_seek(decoder_t *d, uint64_t frame)
{
    enum { SETTLE = SYNTH_RATE / 4 };       // Sound rendered before the target
    gsf_t *s = d->priv;
    if (frame > s->clock.end) frame = s->clock.end;
    // Blocks keep their places, so that the result does not depend on the way.
    uint64_t block = frame / SOUND_BLOCK * SOUND_BLOCK;
    uint64_t loud = block > SETTLE ? (block - SETTLE) / SOUND_BLOCK * SOUND_BLOCK : 0;
    if (!(s->made <= block && s->made >= loud))
    {
        unsigned best = 0;
        for (unsigned i = 1; i < s->checks; i++) if (s->check[i].frame <= loud) best = i;
        if (s->made > block || s->check[best].frame > s->made)
        {
            restore(s, s->check + best);
            s->made = s->check[best].frame;
        }
        sound_mute(s->gba.sound);
        bool on = true;
        while (s->made < loud && (on = decoder_continue()))
        {
            save(s, s->made);
            uint64_t left = loud - s->made;
            unsigned n = left < SOUND_BLOCK ? (unsigned)left : SOUND_BLOCK;
            gba_run(&s->gba, sound_time(s->made + n + SOUND_LAG));
            s->made += n;
            // The generators compare times of 32 bits, so they may not fall far behind.
            if (!(s->made / SOUND_BLOCK & 255)) sound_take(s->gba.sound, NULL, 0, 0);
        }
        sound_begin(s->gba.sound, s->made);
        if (!on) block = frame = s->made;
    }
    s->held_at = s->held_count = 0;
    while (s->made < block && decoder_continue()) make(s, SOUND_BLOCK);
    if (s->made < block) frame = block = s->made;
    s->held_at = s->held_count = 0;
    if (frame > block && frame < s->clock.end)
    {
        make(s, SOUND_BLOCK);
        s->held_at = (int)(frame - block);
    }
    s->clock.pos = frame;
    return frame;
}

static unsigned gsf_levels(const decoder_t *d, uint8_t level[DECODER_LEVELS])
{
    const gsf_t *s = d->priv;
    const unsigned n = sound_levels(s->gba.sound, level, !s->gba.native);
    return s->gba.native ? n + mp2k_levels(s->gba.mp2k, level + n) : n;
}

const decoder_ops_t gsf_ops = {
    .open = gsf_open, .seek = gsf_seek, .close = gsf_close, .read16 = gsf_read16, .probe = gsf_probe, .levels = gsf_levels,
};
