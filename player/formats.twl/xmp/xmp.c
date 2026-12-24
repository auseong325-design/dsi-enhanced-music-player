// Tracker modules: libxmp's loaders and player with our own mixer (libxmp/mixer.c).
//
// Output is made in blocks of 256 frames. A block leaves one block late, so the
// limiter lowers the gain before a peak instead of clipping it.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libxmp/common.h"
#include "libxmp/extras.h"
#include "libxmp/far_extras.h"
#include "libxmp/format.h"
#include "libxmp/med_extras.h"
#include "libxmp/mixer.h"
#include "libxmp/player.h"
#include "formats.h"
#include "synth.h"
#include "tags.h"

#define BLOCK MIX_BLOCK
#define UNITY (1u << 28)            // Gain
#define CEILING (124 << 20)         // Highest sum of a block, of 128 << 20
#define TAIL 1024                   // Frames of the cut at a natural end
#define STILL (2 * SYNTH_RATE)      // A song that ends in a loop shorter than this has ended
#define WIDTH 60                    // Percent of the hard left and right of the Amiga
#define LEAD 6                      // Least and
#define LONG_LEAD 12                // most seconds played before the target after a jump
#define PREROLL 16                  // Blocks rendered before the target of a seek
#define HISTORY 2048                // Levels of the limiter that are kept

#ifdef MUSIC_NTR
#define FILE_LIMIT (700 << 10)
#define DATA_LIMIT (1400 << 10)
#define STATE_LIMIT (64 << 10)
#define FAST 300                    // Seconds of music a seek may skip through, by channels
#else
#define FILE_LIMIT (2000 << 10)
#define DATA_LIMIT (3300 << 10)
#define STATE_LIMIT (384 << 10)
#define FAST 600
#endif

enum { REGIONS = 9, POINTS = 64 };

typedef struct { void *data; uint32_t words; } region_t;
typedef struct { uint64_t pos; uint32_t at, words, level; int left; } point_t;

typedef struct {
    struct context_data *ctx;
    int32_t mix[2][BLOCK * 2];
    uint32_t need[2];               // Highest gain each block allows
    int now;                        // The block that plays, the other one is next
    int used;                       // Frames of it already read
    int left;                       // Frames until the next tick
    uint32_t gain, next;            // At the start and end of the block
    uint32_t level;                 // The limiter's part of next
    uint32_t *history;              // The level after every 1 << grid blocks, 0: unknown
    int grid;
    bool sure;                      // The level is that of playing from the start
    uint64_t made;                  // Frames mixed
    uint64_t pos, end, body;        // Frames read, and in the song
    uint64_t first, again;          // Length of the first and of every later pass
    uint32_t fade;
    int sequence, width;
    bool stopped;
    bool rough;                     // State after a jump: a guess, not worth keeping
    // States of the player at known positions
    uint32_t *pool, pool_words;
    region_t region[REGIONS];
    int regions, points;
    uint32_t interval;
    point_t point[POINTS];
} xmp_t;

// ---- Playing ----

static void tick(xmp_t *x)
{
    x->left = 0;
    if (!x->stopped && libxmp_play_frame(x->ctx) == 0) x->left = x->ctx->s.ticksize;
    if (x->left <= 0)
    {
        x->stopped = true;
        x->left = BLOCK;
    }
}

// Mixes frames, or passes them without output.
static void advance(xmp_t *x, int32_t *out, int frames)
{
    x->made += frames;
    while (frames > 0)
    {
        if (x->left <= 0) tick(x);
        int n = x->left < frames ? x->left : frames;
        if (!x->stopped) libxmp_mixer_render(x->ctx, out, n);
        if (out) out += n * 2;
        x->left -= n;
        frames -= n;
    }
}

// The next block. Returns the gain it allows.
static uint32_t block(xmp_t *x, int32_t *out)
{
    memset(out, 0, BLOCK * 8);
    advance(x, out, BLOCK);

    uint32_t bits = 0;
    for (int i = 0; i < BLOCK * 2; i += 4)
    {
        int32_t a = out[i], b = out[i + 1], c = out[i + 2], e = out[i + 3];
        bits |= (a ^ a >> 31) | (b ^ b >> 31);
        bits |= (c ^ c >> 31) | (e ^ e >> 31);
    }
    if (bits < CEILING) return UNITY;
    uint32_t peak = 0;
    for (int i = 0; i < BLOCK * 2; i++)
    {
        uint32_t v = out[i] ^ out[i] >> 31;
        if (v > peak) peak = v;
    }
    return peak <= CEILING ? UNITY : (uint32_t)(((uint64_t)CEILING << 28) / peak);
}

// Share of the gain that the end of the song leaves at a position.
static uint32_t faded(const xmp_t *x, uint64_t pos, uint32_t gain)
{
    if (pos >= x->end) return 0;
    uint64_t left = x->end - pos;
    if (left >= x->fade) return gain;
    uint32_t part = (uint32_t)((left << 16) / x->fade);
    return (uint64_t)((uint64_t)part * part >> 16) * gain >> 16;
}

static void follow(xmp_t *x)
{
    // The gain recovers by about 3 dB per second.
    uint32_t need = x->need[0] < x->need[1] ? x->need[0] : x->need[1];
    x->level += x->level >> 9;
    if (x->level > need) x->level = need;
    x->gain = x->next;
    x->next = faded(x, x->made - BLOCK, x->level);
    uint32_t block = (uint32_t)(x->made / BLOCK) - 1, slot = block >> x->grid;
    if (x->history && x->sure && !(block & ((1 << x->grid) - 1)) && slot < HISTORY && !x->history[slot])
        x->history[slot] = x->level;
}

static void keep(xmp_t *x);

static void turn(xmp_t *x)
{
    if (x->points && !x->rough && x->made >= x->point[x->points - 1].pos + x->interval) keep(x);
    x->now ^= 1;
    x->used = 0;
    x->need[x->now ^ 1] = block(x, x->mix[x->now ^ 1]);
    follow(x);
}

// Fills both blocks. The state is at the start of the first one. known: the
// level after it, or 0.
static void prime(xmp_t *x, uint32_t known)
{
    x->now = 1;
    x->need[0] = x->need[1] = block(x, x->mix[1]);
    if (known)
    {
        // The block may miss a fade, so its need is not quite right.
        x->level = known;
        x->need[1] = x->need[1] < known + (known >> 7) ? known : UNITY;
    }
    else if (x->level > x->need[1]) x->level = x->need[1];
    x->next = faded(x, x->made - BLOCK, x->level);
    x->need[0] = block(x, x->mix[0]);
    follow(x);
    x->used = 0;
}

static int xmp_read(decoder_t *d, int32_t *out, int max)
{
    xmp_t *x = d->priv;
    int done = 0;
    if ((uint64_t)max > x->end - x->pos) max = (int)(x->end - x->pos);
    while (done < max)
    {
        if (x->used == BLOCK) turn(x);
        int n = max - done < BLOCK - x->used ? max - done : BLOCK - x->used;
        const int32_t *in = x->mix[x->now] + x->used * 2;
        if (x->gain == UNITY && x->next == UNITY)
        {
            for (int i = 0; i < n * 2; i += 2)
            {
                int32_t l = in[i], r = in[i + 1];
                out[i] = l << 4;
                out[i + 1] = r << 4;
            }
        }
        else
        {
            int32_t step = (int32_t)(x->next - x->gain) / BLOCK;
            int32_t gain = (int32_t)x->gain + step * x->used;
            for (int i = 0; i < n * 2; i += 2)
            {
                out[i] = (int32_t)((int64_t)in[i] * gain >> 32) << 8;
                out[i + 1] = (int32_t)((int64_t)in[i + 1] * gain >> 32) << 8;
                gain += step;
            }
        }
        out += n * 2;
        x->used += n;
        done += n;
    }
    x->pos += done;
    return done;
}

// ---- Seeking ----

static void add_region(xmp_t *x, void *data, size_t size)
{
    if (!data || !size) return;
    x->region[x->regions++] = (region_t){data, size / 4};
}

// Everything that changes while playing, except what loaders attach to channels.
static void list_regions(xmp_t *x)
{
    struct context_data *c = x->ctx;
    struct player_data *p = &c->p;
    add_region(x, &p->ord, offsetof(struct player_data, sequence_control) - offsetof(struct player_data, ord));
    add_region(x, &p->gvol, offsetof(struct player_data, flow.loop) - offsetof(struct player_data, gvol));
    add_region(x, &p->flow.num_rows, offsetof(struct player_data, scan) - offsetof(struct player_data, flow.num_rows));
    add_region(x, &p->st26_speed, 8);
    add_region(x, &p->virt.virt_used, 4);
    add_region(x, p->flow.loop, p->virt.virt_channels * sizeof(struct pattern_loop));
    add_region(x, &c->s, sizeof(c->s));
    add_region(x, &c->rng, sizeof(c->rng));
    if (HAS_FAR_MODULE_EXTRAS(c->m)) add_region(x, c->m.extra, sizeof(struct far_module_extras));
}

// Zero words are most of the state: a count of them, then a count of others.
typedef struct { uint32_t *out, *end, *head; uint32_t zeros; } packer_t;

static void pack(packer_t *k, const void *data, uint32_t words)
{
    const uint32_t *in = data;
    for (uint32_t i = 0; i < words; i++)
    {
        if (in[i] == 0 && k->zeros < 0xffff) { k->zeros++; continue; }
        if (!k->out) return;
        if (k->zeros || !k->head || (*k->head & 0xffff) == 0xffff)
        {
            if (k->end - k->out < 2) { k->out = NULL; return; }
            k->head = k->out++;
            *k->head = k->zeros << 16;
            k->zeros = 0;
        }
        if (k->out == k->end) { k->out = NULL; return; }
        ++*k->head;
        *k->out++ = in[i];
    }
}

typedef struct { const uint32_t *in; uint32_t zeros, others; } unpacker_t;

static void unpack(unpacker_t *k, void *data, uint32_t words)
{
    uint32_t *out = data;
    for (uint32_t i = 0; i < words; i++)
    {
        if (!k->zeros && !k->others)
        {
            k->zeros = *k->in >> 16;
            k->others = *k->in++ & 0xffff;
        }
        if (k->zeros) { out[i] = 0; k->zeros--; }
        else { out[i] = *k->in++; k->others--; }
    }
}

// Channels, voices and what loaders attach to a channel.
static uint32_t *extra(const struct module_data *m, const struct channel_data *xc, uint32_t *words)
{
    *words = 0;
    if (HAS_MED_MODULE_EXTRAS(*m)) *words = sizeof(struct med_channel_extras) / 4;
    else if (HAS_FAR_MODULE_EXTRAS(*m)) *words = sizeof(struct far_channel_extras) / 4;
    return *words ? xc->extra : NULL;
}

static void keep(xmp_t *x)
{
    struct context_data *c = x->ctx;
    struct virt_control *v = &c->p.virt;
    if (!x->pool || x->stopped) return;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        const point_t *last = x->points ? &x->point[x->points - 1] : NULL;
        uint32_t at = last ? last->at + last->words : 0;
        packer_t k = {x->pool + at, x->pool + x->pool_words, NULL, 0};
        if (x->points < POINTS)
        {
            for (int i = 0; i < x->regions; i++) pack(&k, x->region[i].data, x->region[i].words);
            pack(&k, c->p.xc_data, v->virt_channels * sizeof(struct channel_data) / 4);
            pack(&k, v->virt_channel, v->virt_channels * sizeof(struct virt_channel) / 4);
            pack(&k, v->voice_array, v->maxvoc * sizeof(struct mixer_voice) / 4);
            for (int i = 0; i < v->virt_channels; i++)
            {
                uint32_t words, *data = extra(&c->m, &c->p.xc_data[i], &words);
                if (data) pack(&k, data, words);
            }
            if (k.out && k.out < k.end)
            {
                *k.out++ = k.zeros << 16;
                x->point[x->points++] = (point_t){x->made, at, k.out - x->pool - at, x->level, x->left};
                return;
            }
        }
        // Full: every second one goes, and new ones come half as often.
        if (x->points < 2) return;
        int left = 0;
        at = 0;
        for (int i = 0; i < x->points; i += 2)
        {
            point_t p = x->point[i];
            memmove(x->pool + at, x->pool + p.at, p.words * 4);
            p.at = at;
            at += p.words;
            x->point[left++] = p;
        }
        x->points = left;
        x->interval *= 2;
        if (x->made < x->point[left - 1].pos + x->interval) return;
    }
}

static void recall(xmp_t *x, const point_t *p)
{
    struct context_data *c = x->ctx;
    struct virt_control *v = &c->p.virt;
    unpacker_t k = {x->pool + p->at, 0, 0};
    for (int i = 0; i < x->regions; i++) unpack(&k, x->region[i].data, x->region[i].words);
    unpack(&k, c->p.xc_data, v->virt_channels * sizeof(struct channel_data) / 4);
    unpack(&k, v->virt_channel, v->virt_channels * sizeof(struct virt_channel) / 4);
    unpack(&k, v->voice_array, v->maxvoc * sizeof(struct mixer_voice) / 4);
    for (int i = 0; i < v->virt_channels; i++)
    {
        uint32_t words, *data = extra(&c->m, &c->p.xc_data[i], &words);
        if (data) unpack(&k, data, words);
    }
    x->made = p->pos;
    x->left = p->left;
    x->level = p->level;
    x->stopped = x->rough = false;
}

static bool start(xmp_t *x)
{
    struct player_data *p = &x->ctx->p;
    x->made = 0;
    x->left = 0;
    x->rough = false;
    x->level = x->next = UNITY;
    x->stopped = libxmp_start_player(x->ctx) < 0;
    x->ctx->s.mix = x->width;
    if (x->stopped) return false;
    if (x->sequence)
    {
        p->sequence = x->sequence;
        p->pos = x->ctx->m.seq_data[x->sequence].entry_point;
        p->flow.force_reposition = 1;
    }
    return true;
}

static void rewind_player(xmp_t *x)
{
    if (x->points) recall(x, &x->point[0]);
    else start(x);
}

// Far away and nothing kept near it: starts at an order some seconds before the
// frame. Notes and effects that began earlier are missing.
static bool leap(xmp_t *x, uint64_t frame, uint64_t from, int seconds)
{
    const struct module_data *m = &x->ctx->m;
    uint64_t base = frame >= x->first && x->again ? ((frame - x->first) / x->again + 1) * x->again : 0;
    uint64_t lead = (uint64_t)x->ctx->s.freq * (seconds < LONG_LEAD ? seconds : LONG_LEAD);
    if (frame < base + lead) return false;
    int64_t limit = (int64_t)(frame - base - lead) << 16, best = 0;
    int order = -1;
    for (int i = 0; i < m->mod.len; i++)
    {
        const struct ord_data *info = &m->xxo_info[i];
        if (x->ctx->p.sequence_control[i] != x->sequence || info->start_row) continue;
        if (info->time <= best || info->time > limit) continue;
        best = info->time;
        order = i;
    }
    if (order < 0 || base + (best >> 16) <= from) return false;
    uint32_t level = x->level;
    rewind_player(x);
    if (x->stopped) return false;
    x->ctx->p.pos = order;
    x->ctx->p.flow.force_reposition = 1;
    x->ctx->s.tick_frac = best & 0xffff;
    x->made = base + (best >> 16);
    x->left = 0;
    x->level = level;
    x->rough = true;
    return true;
}

static uint64_t xmp_seek(decoder_t *d, uint64_t frame)
{
    xmp_t *x = d->priv;
    if (frame > x->end) frame = x->end;
    // Where the limiter's level is known, if it is.
    uint32_t to = (uint32_t)(frame / BLOCK), known = 0;
    to = to > PREROLL ? to - PREROLL : 0;
    if (x->history && to >> x->grid < HISTORY) known = x->history[to >> x->grid];
    if (known || !(to >> x->grid)) to = to >> x->grid << x->grid;
    uint64_t aim = (uint64_t)to * BLOCK;
    bool near = frame + 2 * BLOCK >= x->made && frame <= x->made + 2 * PREROLL * BLOCK;
    if (!near)
    {
        const point_t *p = NULL;
        for (int i = 0; i < x->points && x->point[i].pos <= aim; i++) p = &x->point[i];
        uint64_t from = p ? p->pos : 0;
        bool here = x->made <= aim && x->made >= from && !x->stopped;
        if (here) from = x->made;
        int seconds = FAST / (x->ctx->m.mod.chn + 1);
        if (seconds < LEAD) seconds = LEAD;
        if (d->exact_seek || aim - from < (uint64_t)seconds * x->ctx->s.freq || !leap(x, frame, from, seconds))
        {
            if (!here && p) recall(x, p);
            else if (!here) rewind_player(x);
        }
        while (x->made < aim && !x->stopped)
        {
            if (!decoder_continue()) { frame = x->made; break; }
            if (x->points && !x->rough && x->made >= x->point[x->points - 1].pos + x->interval) keep(x);
            advance(x, NULL, aim - x->made < 16 * BLOCK ? (int)(aim - x->made) : 16 * BLOCK);
        }
        if (x->made != aim) known = 0;
        x->sure = known || x->made == 0;
        prime(x, known);
    }
    while (frame >= x->made - BLOCK && x->made - BLOCK < x->end) turn(x);
    x->used = (int)(frame - (x->made - 2 * BLOCK));
    return x->pos = frame;
}

// ---- Opening ----

static const char *extension(const char *path, char out[8])
{
    const char *dot = path ? strrchr(path, '.') : NULL;
    int n = 0;
    for (; dot && dot[n + 1] && dot[n + 1] != '*' && n < 7; n++)
    {
        char c = dot[n + 1];
        out[n] = c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    out[n] = 0;
    return out;
}

static void describe(track_info_t *info, const char *codec, const char *title)
{
    snprintf(info->codec, sizeof(info->codec), "%s", codec);
    info->rate = SYNTH_RATE;
    info->channels = 2;
    info->bits = 24;
    format_tag(info, "TITLE", TEXT_LEGACY, title, strlen(title));
}

static struct context_data *load(HIO_HANDLE *h, const char *path, const char **codec, int options, int *error)
{
    char ext[8];
    struct context_data *c = libxmp_create(SYNTH_RATE);
    *error = -XMP_ERROR_SYSTEM;
    if (!c) return NULL;
    c->m.smpctl = options;
    c->m.sample_limit = DATA_LIMIT;
    errno = 0;
    *error = libxmp_load(c, h, extension(path, ext), codec);
    if (*error == 0) return c;
    if (*error != -XMP_ERROR_FORMAT && (errno == ENOMEM || c->m.sample_limit < 0)) *error = -XMP_ERROR_SYSTEM;
    libxmp_release(c);
    return NULL;
}

// The main song, or a long one behind a short jingle.
static int choose(const struct context_data *c)
{
    const struct scan_data *scan = c->p.scan;
    int best = 0;
    for (int i = 1; i < c->m.num_sequences; i++)
        if (scan[i].time > scan[best].time) best = i;
    bool jingle = scan[0].time >> 16 < 5 * SYNTH_RATE && scan[best].time > scan[0].time * 10;
    return jingle ? best : 0;
}

// Modules with every channel far left or right were made for the Amiga.
static int width(const struct xmp_module *mod)
{
    bool sides[2] = {false, false};
    for (int i = 0; i < mod->chn; i++)
    {
        int pan = mod->xxc[i].pan;
        if (pan > 0x30 && pan < 0xd0) return 100;
        sides[pan >= 0x80] = true;
    }
    return sides[0] && sides[1] ? WIDTH : 100;
}

static bool xmp_open(decoder_t *d, track_info_t *info)
{
    static const char full[] = "Module too large for the memory";
    uint8_t head[2] = {0}, *mem = NULL;
    HIO_HANDLE h = {.file = d, .size = d->file_size};
    if (dio_read(d, head, 2) == 2 && head[0] == 0x1f && head[1] == 0x8b)
    {
        uint32_t size;
        if (!(mem = dio_load(d, FILE_LIMIT, &size))) return false;
        h = (HIO_HANDLE){.mem = mem, .size = size};
    }
    const char *codec = "MOD";
    int error;
    struct context_data *c = load(&h, d->path, &codec, 0, &error);
    // Once more with 8 bits per sample.
    if (!c && error == -XMP_ERROR_SYSTEM && decoder_continue())
        c = load(&h, d->path, &codec, XMP_SMPCTL_8BIT, &error);
    free(mem);
    if (!c)
    {
        snprintf(d->error, sizeof(d->error), "%s", error == -XMP_ERROR_SYSTEM ? full :
                 error == -XMP_ERROR_FORMAT ? "Unknown module format" : "Damaged module");
        return false;
    }
    xmp_t *x = calloc(1, sizeof(*x));
    if (!x)
    {
        libxmp_release(c);
        snprintf(d->error, sizeof(d->error), full);
        return false;
    }
    d->priv = x;
    x->ctx = c;
    x->width = width(&c->m.mod);

    int samples = 0;
    for (int i = 0; i < c->m.mod.smp; i++) samples += c->m.mod.xxs[i].data != NULL;
    x->sequence = choose(c);
    const struct scan_data *scan = &c->p.scan[x->sequence];
    x->first = scan->time > 0 ? (uint64_t)scan->time >> 16 : 0;
    if (!samples || x->first < TAIL)
    {
        snprintf(d->error, sizeof(d->error), samples ? "The module has no music" : "The module has no samples");
        return false;
    }
    x->end = x->first;
    x->fade = TAIL;
    if (!scan->ends) x->again = x->first - ((uint64_t)libxmp_loop_start(c, x->sequence) >> 16);
    if (x->again < STILL && x->first > 8 * STILL) x->again = 0;
    if (x->again)
    {
        x->fade = SYNTH_FADE * SYNTH_RATE;
        x->end = x->first + (SYNTH_LOOPS - 1) * x->again + x->fade;
    }
    if (!start(x))
    {
        snprintf(d->error, sizeof(d->error), full);
        return false;
    }
    list_regions(x);
    x->interval = 4 * SYNTH_RATE;
    for (uint32_t size = STATE_LIMIT; !x->pool && size >= STATE_LIMIT / 8; size /= 2)
    {
        x->pool = malloc(size);
        x->pool_words = size / 4;
    }
    keep(x);
    while (x->end >> x->grid >= HISTORY * BLOCK) x->grid++;
    x->history = calloc(HISTORY, 4);
    x->sure = true;
    prime(x, 0);

    describe(info, codec, c->m.mod.name);
    info->total_frames = x->end;
    return true;
}

static bool xmp_probe(decoder_t *d, track_info_t *info)
{
    char ext[8], title[XMP_NAME_SIZE] = "";
    HIO_HANDLE h = {.file = d, .size = d->file_size};
    const char *codec;
    uint8_t head[2] = {0};
    extension(d->path, ext);
    if (dio_read(d, head, 2) == 2 && head[0] == 0x1f && head[1] == 0x8b)
    {
        for (char *c = ext; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
        describe(info, ext, "");
        return true;
    }
    if (!libxmp_find_format(&h, ext, title, &codec)) return false;
    describe(info, codec, title);
    return true;
}

static void xmp_close(decoder_t *d)
{
    xmp_t *x = d->priv;
    libxmp_release(x->ctx);
    free(x->pool);
    free(x->history);
    free(x);
    d->priv = NULL;
}

static unsigned xmp_levels(const decoder_t *d, uint8_t *level)
{
    const xmp_t *x = d->priv;
    if (!x) return 0;
    const struct virt_control *v = &x->ctx->p.virt;
    int n = x->ctx->m.mod.chn;
    if (n > DECODER_LEVELS) n = DECODER_LEVELS;
    memset(level, 0, n);
    for (int i = 0; i < v->maxvoc; i++)
    {
        // Also notes that go on below a new one of their channel
        const struct mixer_voice *voice = &v->voice_array[i];
        if (!voice->active || !voice->step || voice->root < 0 || voice->root >= n) continue;
        uint8_t now = decoder_level(voice->vol > 0 ? voice->vol : 0, 10);
        if (now > level[voice->root]) level[voice->root] = now;
    }
    return n;
}

const decoder_ops_t xmp_ops = {
    .open = xmp_open, .read = xmp_read, .seek = xmp_seek, .close = xmp_close, .probe = xmp_probe, .levels = xmp_levels,
};
