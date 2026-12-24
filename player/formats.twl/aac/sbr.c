// Spectral band replication of ISO/IEC 14496-3, 4.6.18: high quality version with
// complex bands, 32-bit fixed point.
#include <stdlib.h>
#include <string.h>
#include "bands.h"
#include "num.h"
#include "ps.h"
#include "sbr.h"
#include "sbr_tables.h"

enum { FIXFIX, FIXVAR, VARFIX, VARVAR };
enum { MAX_BANDS = 48, MAX_NOISE = 5, MAX_ENVELOPES = 5, MAX_PATCHES = 6, LEAD = 8, TAIL = 8, LOW_WIDTH = BANDS_LOW };
enum { TENV15, FENV15, TENV15B, FENV15B, TENV30, FENV30, TENV30B, FENV30B, TNOISE30, TNOISE30B };

typedef struct { int32_t re1, im1, re2, im2; } filter_t;        // Q29

typedef struct {
    uint8_t start, stop, cross, scale, alter, noise;            // A change of these resets the tables
    uint8_t coarse, limiter, limit, single, rough;              // rough: no smoothing
} header_t;

typedef struct {
    uint8_t envelopes, noises, coarse;
    uint8_t edge[MAX_ENVELOPES + 1], noise_edge[3];             // In pairs of slots
    uint8_t fine[MAX_ENVELOPES + 1];                            // The first: last of the frame before
    int8_t attack, attack_before;
    uint8_t time_env, time_noise;                               // Bit per envelope: difference in time
    uint8_t mode[MAX_NOISE], mode_before[MAX_NOISE];
    bool harmonics;
    uint8_t harmonic[MAX_BANDS], sine_before[MAX_BANDS];
    int8_t level[MAX_ENVELOPES + 1][MAX_BANDS], noise[3][MAX_NOISE];
    uint32_t chirp[MAX_NOISE];                                  // Q31
    unsigned noise_at, sine_at;
    unsigned over;                                              // Slots in tail, with these bands
    uint8_t first, bands;
    // Gains of the frame: 24 bits of mantissa and a shift to the left, noise and sines
    int32_t gain[MAX_ENVELOPES][MAX_BANDS], hiss[MAX_ENVELOPES][MAX_BANDS], sine[MAX_ENVELOPES][MAX_BANDS];
    int32_t old_gain[4][MAX_BANDS], old_hiss[4][MAX_BANDS];
    cpx_t low[LEAD][32], tail[TAIL][MAX_BANDS];
} channel_t;

struct sbr_tools {
    num_tables_t num;
    // The work of one channel, slot by slot
    cpx_t low[LEAD + SBR_SLOTS][LOW_WIDTH];
    cpx_t high[SBR_SLOTS + TAIL][MAX_BANDS + 4];
    qmf_t qmf;
    union
    {
        struct { uint64_t sum[MAX_BANDS]; num_t have[MAX_BANDS], gain[MAX_BANDS], hiss[MAX_BANDS], sine[MAX_BANDS]; } gains;
        struct { int32_t gain[4][MAX_BANDS], hiss[4][MAX_BANDS]; } last;
    } work;
};

struct sbr {
    sbr_tools_t *tools;
    unsigned channels, slots, rate;         // rate: index
    header_t header;
    bool ready, reset, fresh, coupled, active;
    uint8_t k0, k2, masters, master[MAX_BANDS + 1];
    uint8_t count[2], band[2][MAX_BANDS + 1];                   // Coarse and fine
    uint8_t noises, noise[MAX_NOISE + 1];
    uint8_t limits, limit[MAX_BANDS / 2 + MAX_PATCHES + 2];
    uint8_t patches, patch[MAX_PATCHES], from[MAX_PATCHES];
    uint8_t first, bands;
    ps_t *ps;
    channel_t channel[];
};

void num_open(num_tables_t *t)
{
    for (unsigned i = 0; i < 128; i++)
    {
        t->inverse[i] = (0x1000000u + 128) / (257 + 2 * i);
        uint64_t v = (1ull << 38) / (2 * i + 1);
        uint32_t r = 0;
        for (uint32_t bit = i < 32 ? 0 : 0x8000; bit; bit >>= 1) if ((uint64_t)(r + bit) * (r + bit) <= v) r += bit;
        t->root[i] = r;
    }
}

sbr_tools_t *sbr_tools_open(void)
{
    sbr_tools_t *t = malloc(sizeof(*t));
    if (!t) return NULL;
    num_open(&t->num);
    qmf_open(&t->qmf);
    return t;
}

const qmf_t *sbr_qmf(const sbr_tools_t *t) { return &t->qmf; }

sbr_t *sbr_open(sbr_tools_t *t, int rate, unsigned channels, unsigned frame)
{
    static const uint32_t least[8] = {92017, 75132, 55426, 46009, 37566, 27713, 23004, 18783};
    sbr_t *s = calloc(1, sizeof(*s) + channels * sizeof(channel_t));
    if (!s) return NULL;
    s->tools = t;
    s->channels = channels;
    s->slots = frame / 32;
    while (s->rate < 8 && (uint32_t)rate < least[s->rate]) s->rate++;
    sbr_restart(s);
    return s;
}

void sbr_close(sbr_t *s)
{
    if (!s) return;
    free(s->ps);
    free(s);
}

void sbr_restart(sbr_t *s)
{
    memset(s->channel, 0, s->channels * sizeof(channel_t));
    for (unsigned c = 0; c < s->channels; c++) s->channel[c].attack = s->channel[c].attack_before = -1;
    s->fresh = s->active = s->ready = false;
    s->reset = true;
    if (s->ps) ps_restart(s->ps);
}

// --- Frequency tables ------------------------------------------------------------

static void sort(uint8_t *v, unsigned n)
{
    for (unsigned i = 1; i < n; i++)
        for (unsigned j = i; j && v[j - 1] > v[j]; j--) { uint8_t t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
}

// Widths of n bands from lo to hi in equal ratios
static void divide(uint8_t *width, unsigned lo, unsigned hi, unsigned n)
{
    uint32_t root = 1u << 28;                   // (hi / lo)^(1 / n), Q28
    for (uint32_t bit = 1u << 30; bit; bit >>= 1)
    {
        uint64_t p = (uint64_t)lo << 28;
        for (unsigned i = 0; i < n && p >> 28 <= hi; i++) p = (p * (root + bit) + (1u << 27)) >> 28;
        if (p <= (uint64_t)hi << 28) root += bit;
    }
    uint64_t p = (uint64_t)lo << 28;
    for (unsigned i = 0, last = lo; i < n; i++)
    {
        p = (p * root + (1u << 27)) >> 28;
        unsigned now = (uint32_t)((p + (1u << 27)) >> 28);
        width[i] = now - last;
        last = now;
    }
}

// round(k * log2(hi / lo) * factor / 2^12), log2 in Q28
static unsigned octaves(unsigned lo, unsigned hi, unsigned factor)
{
    return (uint32_t)(((uint64_t)(uint32_t)(sbr_log2[hi] - sbr_log2[lo]) * factor + (1ull << 39)) >> 40);
}

static bool make_master(sbr_t *s)
{
    const header_t *h = &s->header;
    unsigned k0 = sbr_start[s->rate][h->start];
    unsigned k2 = h->stop < 14 ? sbr_stop[s->rate][h->stop] : k0 * (h->stop - 12);
    if (k2 > 64) k2 = 64;
    if (k2 <= k0 || k2 - k0 > (s->rate <= 3 ? 32 : s->rate == 4 ? 35 : 48)) return false;
    s->k0 = k0;
    s->k2 = k2;
    uint8_t width[2 * MAX_BANDS + 8];
    unsigned n;
    if (!h->scale)
    {
        unsigned step = h->alter ? 2 : 1;
        n = h->alter ? (k2 - k0 + 2) >> 2 << 1 : (k2 - k0) >> 1 << 1;
        if (!n) return false;
        int rest = (int)(k2 - k0) - (int)(n * step);
        memset(width, step, n);
        if (rest < 0) for (unsigned i = 0; rest && i < n; i++, rest++) width[i]--;
        else for (unsigned i = n; rest && i; rest--) width[--i]++;
    }
    else
    {
        unsigned half = 7 - h->scale, k1 = 49 * k2 > 110 * k0 ? 2 * k0 : k2;
        n = 2 * octaves(k0, k1, half << 12);
        if (!n || n > MAX_BANDS) return false;
        divide(width, k0, k1, n);
        sort(width, n);
        if (!width[0]) return false;
        if (k1 != k2)
        {
            unsigned more = 2 * octaves(k1, k2, h->alter ? (half << 12) * 10 / 13 : half << 12);
            uint8_t *upper = width + n;
            if (!more || n + more > MAX_BANDS) return false;
            divide(upper, k1, k2, more);
            sort(upper, more);
            if (upper[0] < width[n - 1])
            {
                unsigned change = width[n - 1] - upper[0], most = (upper[more - 1] - upper[0]) / 2;
                if (change > most) change = most;
                upper[0] += change;
                upper[more - 1] -= change;
                sort(upper, more);
            }
            if (!upper[0]) return false;
            n += more;
        }
    }
    if (n > MAX_BANDS) return false;
    s->masters = n;
    s->master[0] = k0;
    for (unsigned i = 0; i < n; i++) s->master[i + 1] = s->master[i] + width[i];
    return true;
}

static bool make_patches(sbr_t *s)
{
    unsigned k0 = s->k0, first = s->first, top = first + s->bands, goal = sbr_goal[s->rate];
    unsigned msb = k0, usb = first, k = s->masters, sb;
    if (goal < top) for (k = 0; s->master[k] < goal; k++) {}
    s->patches = 0;
    unsigned loops = 0;
    do
    {
        unsigned j = k, odd;
        for (;; j--)
        {
            sb = s->master[j];
            odd = (sb + k0) & 1;
            if (sb + odd + 1 <= k0 + msb) break;
            if (!j) return false;
        }
        if (sb > usb)
        {
            if (s->patches == MAX_PATCHES || k0 < odd + (sb - usb)) return false;
            s->patch[s->patches] = sb - usb;
            s->from[s->patches++] = k0 - odd - (sb - usb);
            usb = msb = sb;
        }
        else msb = first;
        if (s->master[k] < sb + 3) k = s->masters;
        if (++loops > 32) return false;
    }
    while (sb != top);
    if (s->patches > 1 && s->patch[s->patches - 1] < 3) s->patches--;
    return s->patches > 0;
}

static void make_limits(sbr_t *s)
{
    // 2^(0.49 / n) for 1.2, 2 and 3 bands per octave, Q16
    static const uint32_t ratio[3] = {86976, 77665, 73392};
    unsigned coarse = s->count[0], n = 0;
    const uint8_t *edge = s->band[0];
    if (!s->header.limiter)
    {
        s->limit[0] = 0;
        s->limit[1] = s->bands;
        s->limits = 1;
        return;
    }
    uint8_t border[MAX_PATCHES + 1], all[MAX_BANDS / 2 + MAX_PATCHES + 2];
    border[0] = s->first;
    for (unsigned i = 0; i < s->patches; i++) border[i + 1] = border[i] + s->patch[i];
    for (unsigned i = 0; i <= coarse; i++) all[n++] = edge[i];
    for (unsigned i = 1; i < s->patches; i++) all[n++] = border[i];
    sort(all, n);
    uint32_t factor = ratio[s->header.limiter - 1];
    unsigned kept = 0;
    for (unsigned i = 1; i < n; i++)
    {
        bool here = memchr(border, all[i], s->patches + 1), before = memchr(border, all[kept], s->patches + 1);
        if ((uint32_t)all[i] << 16 >= all[kept] * factor) all[++kept] = all[i];
        else if (all[i] == all[kept] || !here) continue;
        else if (!before) all[kept] = all[i];
        else all[++kept] = all[i];
    }
    s->limits = kept;
    for (unsigned i = 0; i <= kept; i++) s->limit[i] = all[i] - s->first;
}

static bool make_tables(sbr_t *s)
{
    if (!make_master(s)) return false;
    unsigned cross = s->header.cross;
    if (cross >= s->masters) return false;
    unsigned fine = s->masters - cross, coarse = (fine + 1) >> 1, odd = fine & 1;
    s->count[1] = fine;
    s->count[0] = coarse;
    memcpy(s->band[1], s->master + cross, fine + 1);
    s->band[0][0] = s->band[1][0];
    for (unsigned i = 1; i <= coarse; i++) s->band[0][i] = s->band[1][2 * i - odd];
    s->first = s->band[1][0];
    s->bands = s->band[1][fine] - s->first;
    if (s->first > 32 || !s->bands || s->bands > MAX_BANDS) return false;
    unsigned n = octaves(s->first, s->k2, s->header.noise << 12);
    if (!n) n = 1;
    if (n > MAX_NOISE || n > coarse) return false;
    s->noises = n;
    s->noise[0] = s->band[0][0];
    for (unsigned i = 1, at = 0; i <= n; i++) s->noise[i] = s->band[0][at += (coarse - at) / (n + 1 - i)];
    if (!make_patches(s)) return false;
    make_limits(s);
    return true;
}

// --- Bit stream --------------------------------------------------------------------

static int symbol(bits_t *b, unsigned book)
{
    const sbr_book_t *h = &sbr_books[book];
    uint32_t w = bits_peek(b);
    unsigned start = 0, count = 0, map = h->offset;
    if (b->at >= b->end) return 0;
    for (unsigned n = 0; n < 20; n++)
    {
        start = (start + count) << 1;
        map += count;
        count = h->count[n];
        unsigned t = (w >> (31 - n)) - start;
        if (t < count)
        {
            b->at += n + 1;
            return sbr_symbols[map + t];
        }
    }
    b->at += 20;
    return 0;
}

static bool read_header(sbr_t *s, bits_t *b)
{
    header_t h = {.scale = 2, .alter = 1, .noise = 2, .limiter = 2, .limit = 2, .single = 1, .rough = 1};
    h.coarse = bits_get(b, 1);
    h.start = bits_get(b, 4);
    h.stop = bits_get(b, 4);
    h.cross = bits_get(b, 3);
    bits_get(b, 2);
    unsigned more = bits_get(b, 2);
    if (more & 2)
    {
        h.scale = bits_get(b, 2);
        h.alter = bits_get(b, 1);
        h.noise = bits_get(b, 2);
    }
    if (more & 1)
    {
        h.limiter = bits_get(b, 2);
        h.limit = bits_get(b, 2);
        h.single = bits_get(b, 1);
        h.rough = bits_get(b, 1);
    }
    bool same = s->ready && !memcmp(&h, &s->header, __builtin_offsetof(header_t, coarse));
    bool limiter = h.limiter != s->header.limiter;
    s->header = h;
    if (same)
    {
        if (limiter) make_limits(s);
        return true;
    }
    s->reset = true;
    return s->ready = make_tables(s);
}

static bool read_grid(const sbr_t *s, bits_t *b, channel_t *c)
{
    static const uint8_t pointer_bits[6] = {0, 1, 2, 2, 3, 3};
    unsigned pairs = s->slots / 2, kind, n, end = pairs, pointer = 0;
    uint8_t *edge = c->edge;
    c->fine[0] = c->fine[c->envelopes];
    c->attack_before = c->attack == (int)c->envelopes ? 0 : -1;
    c->attack = -1;
    c->coarse = s->header.coarse;
    kind = bits_get(b, 2);
    if (kind == FIXFIX)
    {
        n = 1 << bits_get(b, 2);
        if (n > 4) return false;
        if (n == 1) c->coarse = 0;
        for (unsigned i = 0; i < n; i++) edge[i] = i * ((pairs + n / 2) / n);
        memset(c->fine + 1, bits_get(b, 1), n);
    }
    else
    {
        unsigned lead = 0, trail = 0;
        edge[0] = kind == FIXVAR ? 0 : bits_get(b, 2);
        if (kind != VARFIX) end += bits_get(b, 2);
        if (kind != FIXVAR) lead = bits_get(b, 2);
        if (kind != VARFIX) trail = bits_get(b, 2);
        n = lead + trail + 1;
        if (n > MAX_ENVELOPES) return false;
        for (unsigned i = 0; i < lead; i++) edge[i + 1] = edge[i] + 2 * bits_get(b, 2) + 2;
        edge[n] = end;
        for (unsigned i = 0; i < trail; i++)
        {
            unsigned step = 2 * bits_get(b, 2) + 2;
            if (edge[n - i] < step) return false;
            edge[n - 1 - i] = edge[n - i] - step;
        }
        pointer = bits_get(b, pointer_bits[n]);
        if (pointer > n + 1) return false;
        if (kind == VARFIX) c->attack = pointer > 1 ? (int)pointer - 1 : -1;
        else if (pointer) c->attack = n + 1 - pointer;
        for (unsigned i = 0; i < n; i++) c->fine[kind == FIXVAR ? n - i : i + 1] = bits_get(b, 1);
    }
    edge[n] = end;
    c->envelopes = n;
    for (unsigned i = 0; i < n; i++) if (edge[i] >= edge[i + 1]) return false;
    c->noises = n > 1 ? 2 : 1;
    unsigned middle = kind == FIXFIX ? n / 2 : kind == VARFIX ? (!pointer ? 1 : pointer == 1 ? n - 1 : pointer - 1) :
                      n - (pointer > 1 ? pointer - 1 : 1);
    if (middle > n) return false;
    c->noise_edge[0] = edge[0];
    c->noise_edge[1] = edge[n > 1 ? middle : n];
    c->noise_edge[2] = edge[n];
    return true;
}

static void read_directions(bits_t *b, channel_t *c)
{
    c->time_env = c->time_noise = 0;
    for (unsigned i = 0; i < c->envelopes; i++) c->time_env |= bits_get(b, 1) << i;
    for (unsigned i = 0; i < c->noises; i++) c->time_noise |= bits_get(b, 1) << i;
}

static void read_modes(const sbr_t *s, bits_t *b, channel_t *c)
{
    memcpy(c->mode_before, c->mode, sizeof(c->mode));
    for (unsigned i = 0; i < s->noises; i++) c->mode[i] = bits_get(b, 2);
}

static bool read_levels(const sbr_t *s, bits_t *b, channel_t *c, bool balance, unsigned before)
{
    unsigned time = c->coarse ? balance ? TENV30B : TENV30 : balance ? TENV15B : TENV15, freq = time + 1;
    unsigned width = 7 - c->coarse - balance;
    memcpy(c->level[0], c->level[before], sizeof(c->level[0]));
    for (unsigned e = 1; e <= c->envelopes; e++)
    {
        int8_t *now = c->level[e];
        const int8_t *old = c->level[e - 1];
        unsigned fine = c->fine[e], n = s->count[fine], same = fine == c->fine[e - 1];
        const uint8_t *band = s->band[fine], *other = s->band[!fine];
        int v = 0;
        if (!(c->time_env >> (e - 1) & 1))
            for (unsigned i = 0; i < n; i++)
            {
                v += (i ? symbol(b, freq) : (int)bits_get(b, width)) << balance;
                if (v < 0 || v > 127) return false;
                now[i] = v;
            }
        else
            for (unsigned i = 0, j = 0; i < n; i++)
            {
                if (same) j = i;
                else if (fine) while (j + 1 < s->count[0] && other[j + 1] <= band[i]) j++;
                else while (j + 1 < s->count[1] && other[j] != band[i]) j++;
                v = old[j] + (symbol(b, time) << balance);
                if (v < 0 || v > 127) return false;
                now[i] = v;
            }
    }
    return true;
}

static bool read_noise(const sbr_t *s, bits_t *b, channel_t *c, bool balance, unsigned before)
{
    unsigned time = balance ? TNOISE30B : TNOISE30, freq = balance ? FENV30B : FENV30;
    memcpy(c->noise[0], c->noise[before], sizeof(c->noise[0]));
    for (unsigned e = 1; e <= c->noises; e++)
        for (unsigned i = 0, v = 0; i < s->noises; i++)
        {
            if (c->time_noise >> (e - 1) & 1) v = c->noise[e - 1][i] + (symbol(b, time) << balance);
            else v += (i ? symbol(b, freq) : (int)bits_get(b, 5)) << balance;
            if (v > 30) return false;
            c->noise[e][i] = v;
        }
    return true;
}

static void read_harmonics(const sbr_t *s, bits_t *b, channel_t *c)
{
    memset(c->harmonic, 0, sizeof(c->harmonic));
    c->harmonics = bits_get(b, 1);
    if (c->harmonics) for (unsigned i = 0; i < s->count[1]; i++) c->harmonic[i] = bits_get(b, 1);
}

static bool read_data(sbr_t *s, bits_t *b, bool pair)
{
    channel_t *l = &s->channel[0], *r = &s->channel[1];
    bool stereo = s->channels > 1;
    unsigned was[2] = {l->envelopes, stereo ? r->envelopes : 0}, noisy[2] = {l->noises, stereo ? r->noises : 0};
    if (bits_get(b, 1)) bits_get(b, stereo ? 8 : 4);
    s->coupled = stereo && bits_get(b, 1);
    if (!read_grid(s, b, l)) return false;
    if (s->coupled)
    {
        r->fine[0] = r->fine[was[1]];
        r->attack_before = r->attack == (int)was[1] ? 0 : -1;
        r->attack = l->attack;
        r->envelopes = l->envelopes;
        r->noises = l->noises;
        r->coarse = l->coarse;
        memcpy(r->edge, l->edge, sizeof(r->edge));
        memcpy(r->noise_edge, l->noise_edge, sizeof(r->noise_edge));
        memcpy(r->fine + 1, l->fine + 1, sizeof(r->fine) - 1);
        read_directions(b, l);
        read_directions(b, r);
        read_modes(s, b, l);
        memcpy(r->mode_before, r->mode, sizeof(r->mode));
        memcpy(r->mode, l->mode, sizeof(r->mode));
        if (!read_levels(s, b, l, false, was[0]) || !read_noise(s, b, l, false, noisy[0])) return false;
        if (!read_levels(s, b, r, true, was[1]) || !read_noise(s, b, r, true, noisy[1])) return false;
    }
    else
    {
        if (stereo && !read_grid(s, b, r)) return false;
        read_directions(b, l);
        if (stereo) read_directions(b, r);
        read_modes(s, b, l);
        if (stereo) read_modes(s, b, r);
        if (!read_levels(s, b, l, false, was[0])) return false;
        if (stereo && !read_levels(s, b, r, false, was[1])) return false;
        if (!read_noise(s, b, l, false, noisy[0])) return false;
        if (stereo && !read_noise(s, b, r, false, noisy[1])) return false;
    }
    read_harmonics(s, b, l);
    if (stereo) read_harmonics(s, b, r);
    if (bits_get(b, 1))
    {
        unsigned n = bits_get(b, 4);
        if (n == 15) n += bits_get(b, 8);
        bits_t part = {b->word, b->at, b->at + 8 * n};
        b->at += 8 * n;
        if (b->at > b->end) return false;
        if (n && bits_get(&part, 2) == 2 && pair && !stereo && (s->ps || (s->ps = ps_open()))) ps_read(s->ps, &part);
    }
    return b->at <= b->end;
}

bool sbr_read(sbr_t *s, bits_t *b, bool crc, bool pair)
{
    if (crc) bits_get(b, 10);
    if (bits_get(b, 1) && !read_header(s, b)) return false;
    s->fresh = s->ready && read_data(s, b, pair);
    if (!s->fresh) s->ready = false;            // Differences need all frames before.
    return s->fresh;
}

// --- High bands --------------------------------------------------------------------

// Linear prediction over two slots for one low band
static void predict(const sbr_t *s, const cpx_t *x, filter_t *f)
{
    const num_tables_t *t = &s->tools->num;
    enum { W = LOW_WIDTH };
    unsigned n = s->slots + 6;
    // Sums over n pairs from the first slot: energy, lag 1 and lag 2
    int64_t e = 0, ar = 0, ai = 0, br = 0, bi = 0;
    int32_t r0 = x[0].re, i0 = x[0].im, r1 = x[W].re, i1 = x[W].im;
    int32_t r2 = r0, i2 = i0, r3 = r1, i3 = i1;
    for (const cpx_t *p = x + 2 * W, *end = x + (n + 2) * W; p < end; p += W)
    {
        int32_t r = p->re, i = p->im;
        e += (int64_t)r2 * r2;   e += (int64_t)i2 * i2;
        ar += (int64_t)r3 * r2;  ar += (int64_t)i3 * i2;
        ai += (int64_t)i3 * r2;  ai -= (int64_t)r3 * i2;
        br += (int64_t)r * r2;   br += (int64_t)i * i2;
        bi += (int64_t)i * r2;   bi -= (int64_t)r * i2;
        r2 = r3, i2 = i3, r3 = r, i3 = i;
    }
    // Here 2 is slot n and 3 is slot n + 1.
    int64_t e1 = e - (int64_t)r0 * r0 - (int64_t)i0 * i0 + (int64_t)r2 * r2 + (int64_t)i2 * i2;
    int64_t cr = ar - (int64_t)r1 * r0 - (int64_t)i1 * i0 + (int64_t)r3 * r2 + (int64_t)i3 * i2;
    int64_t ci = ai - (int64_t)i1 * r0 + (int64_t)r1 * i0 + (int64_t)i3 * r2 - (int64_t)r3 * i2;
    *f = (filter_t){0, 0, 0, 0};
#define SIZE(v) (uint64_t)((v) ^ (v) >> 63)
    uint64_t top = SIZE(e) | SIZE(e1) | SIZE(ar) | SIZE(ai) | SIZE(br) | SIZE(bi) | SIZE(cr) | SIZE(ci);
#undef SIZE
    int down = 34 - (top >> 32 ? __builtin_clz((uint32_t)(top >> 32)) : 32 + __builtin_clz((uint32_t)top | 1));
    if (down < 0) down = 0;                     // All fit 30 bits and the sign.
    int32_t p22 = e >> down, p11 = e1 >> down, p12r = ar >> down, p12i = ai >> down;
    int32_t p01r = cr >> down, p01i = ci >> down, p02r = br >> down, p02i = bi >> down;
    if (p11 <= 0) return;
    int64_t cross = (int64_t)p12r * p12r + (int64_t)p12i * p12i;
    int64_t d = (int64_t)p22 * p11 - (cross - (cross >> 20) - (cross >> 25) - (cross >> 26));
    int32_t a1r = 0, a1i = 0;
    if (d > 0)
    {
        int64_t re = (int64_t)p01r * p12r - (int64_t)p01i * p12i - (int64_t)p02r * p11;
        int64_t im = (int64_t)p01r * p12i + (int64_t)p01i * p12r - (int64_t)p02i * p11;
        if ((re < 0 ? -re : re) >> 2 >= d || (im < 0 ? -im : im) >> 2 >= d) return;
        uint32_t high = (uint64_t)d >> 32;
        int up = high ? __builtin_clz(high) : 32 + __builtin_clz((uint32_t)d);
        uint32_t inverse = num_inverse32(t, (uint32_t)((uint64_t)d << up >> 32));
        a1r = (int64_t)(int32_t)((re >> 3 << up) >> 32) * inverse >> 31;
        a1i = (int64_t)(int32_t)((im >> 3 << up) >> 32) * inverse >> 31;
    }
    int64_t re = ((int64_t)p01r << 29) + (int64_t)a1r * p12r + (int64_t)a1i * p12i;
    int64_t im = ((int64_t)p01i << 29) + (int64_t)a1i * p12r - (int64_t)a1r * p12i;
    if ((re < 0 ? -re : re) >> 31 >= p11 || (im < 0 ? -im : im) >> 31 >= p11) return;
    int up = __builtin_clz(p11);
    uint32_t inverse = num_inverse32(t, (uint32_t)p11 << up);
    int32_t a0r = -((int64_t)(int32_t)(re << up >> 32) * inverse >> 31);
    int32_t a0i = -((int64_t)(int32_t)(im << up >> 32) * inverse >> 31);
    if ((int64_t)a0r * a0r + (int64_t)a0i * a0i >= 1ll << 62 || (int64_t)a1r * a1r + (int64_t)a1i * a1i >= 1ll << 62) return;
    *f = (filter_t){a0r, a0i, a1r, a1i};
}

static void update_chirp(const sbr_t *s, channel_t *c)
{
    static const uint32_t factor[4] = {0, 0x60000000, 0x73333333, 0x7d70a3d7};
    for (unsigned i = 0; i < s->noises; i++)
    {
        unsigned mode = c->mode[i], old = c->mode_before[i];
        uint32_t now = mode + old == 1 ? 0x4ccccccd : factor[mode], was = c->chirp[i];
        now = now < was ? now / 4 * 3 + was / 4 : now / 32 * 29 + was / 32 * 3;
        c->chirp[i] = now < 1u << 25 ? 0 : now;
    }
}

// Two Q29 factors times one in Q31, as Q13
static uint32_t pack13(int32_t a, int32_t b, uint32_t scale)
{
    int x = ((int32_t)((int64_t)a * scale >> 46) + 1) >> 1, y = ((int32_t)((int64_t)b * scale >> 46) + 1) >> 1;
    return (uint16_t)(x > 32767 ? 32767 : x) | (uint32_t)(y > 32767 ? 32767 : y) << 16;
}

// Copies the low bands up through the prediction filters, for the slots of all envelopes.
static void make_high(const sbr_t *s, channel_t *c)
{
    sbr_tools_t *t = s->tools;
    struct { uint8_t to, from, count; bool filtered; } part[MAX_PATCHES + MAX_NOISE];
    uint32_t filter[MAX_BANDS][2];
    unsigned parts = 0, made = 0;
    for (unsigned i = 0, m = 0, q = 0; i < s->patches; i++)
        for (unsigned done = 0; done < s->patch[i] && m < s->bands; )
        {
            while (q + 1 < s->noises && s->noise[q + 1] <= s->first + m) q++;
            unsigned n = s->patch[i] - done, room = s->noise[q + 1] - s->first - m, from = s->from[i] + done;
            if (n > room) n = room;
            part[parts].to = m;
            part[parts].from = from;
            part[parts].count = n;
            uint32_t chirp = c->chirp[q], square = (uint64_t)chirp * chirp >> 31;
            if ((part[parts++].filtered = chirp))
                for (unsigned k = 0; k < n; k++)
                {
                    filter_t f;
                    predict(s, &t->low[0][from + k], &f);
                    filter[m + k][0] = pack13(f.re1, f.im1, chirp);
                    filter[m + k][1] = pack13(f.re2, f.im2, square);
                }
            m += n;
            done += n;
            made = m;
        }
    unsigned end = 2 * c->edge[c->envelopes];
    for (unsigned i = 2 * c->edge[0]; i < end; i++)
    {
        memset(t->high[i] + made, 0, (s->bands - made) * sizeof(cpx_t));
        for (unsigned p = 0; p < parts; p++)
        {
            const cpx_t *x = &t->low[i + 2][part[p].from];
            cpx_t *y = &t->high[i][part[p].to];
            if (part[p].filtered) bands_predict(y, x, filter + part[p].to, part[p].count);
            else memcpy(y, x, part[p].count * sizeof(*y));
        }
    }
}

// --- Envelope ------------------------------------------------------------------------

// 2^(halves / 2 + e)
static inline num_t power(int halves, int e)
{
    return (num_t){halves & 1 ? 0xb504f334u : 0x80000000u, (halves >> 1) + e - 31};
}

// Energies of the stream in the format of the bands, 2^10 above that of the standard
static num_t wanted(const sbr_t *s, unsigned ch, unsigned e, unsigned i)
{
    const channel_t *l = &s->channel[0], *c = &s->channel[ch];
    unsigned wide = l->coarse;
    if (!s->coupled) return power(c->level[e][i] << c->coarse, 16);
    // Sum and balance
    num_t sum = power(l->level[e][i] << wide, 17), one = power(0, 0);
    num_t turn = power(ch ? (s->channel[1].level[e][i] << wide) - 24 : 24 - (s->channel[1].level[e][i] << wide), 0);
    return num_mul(sum, num_inverse(&s->tools->num, num_add(one, turn)));
}

static num_t wanted_noise(const sbr_t *s, unsigned ch, unsigned e, unsigned i)
{
    if (!s->coupled) return power(2 * (6 - s->channel[ch].noise[e][i]), 0);
    num_t sum = power(2 * (7 - s->channel[0].noise[e][i]), 0), one = power(0, 0);
    int turn = 12 - s->channel[1].noise[e][i];
    return num_mul(sum, num_inverse(&s->tools->num, num_add(one, power(ch ? -2 * turn : 2 * turn, 0))));
}

// The energy of each band in the slots of an envelope
static void measure(const sbr_t *s, unsigned lo, unsigned hi, uint64_t *sum)
{
    memset(sum, 0, s->bands * sizeof(*sum));
    for (; lo < hi; lo++) bands_energy(sum, s->tools->high[lo], s->bands);
}

// The factor in 24 bits and a shift by the low byte: x * g = (x * word >> 32) << word
static int32_t pack(num_t g)
{
    if (!g.m) return 0;
    int shift = g.e + 33;
    uint32_t m = g.m >> 1;
    if (shift < 0) m = shift < -31 ? 0 : m >> -shift, shift = 0;
    if (shift > 24) shift = 24;
    return (m & ~255u) | shift;
}

// An amplitude, doubled
static int32_t whole(num_t a)
{
    int e = a.e + 1;
    if (!a.m || e < -31) return 0;
    return e > -1 ? INT32_MAX : (int32_t)(a.m >> -e);
}

static void make_gains(const sbr_t *s, unsigned ch, channel_t *c, unsigned e, const uint8_t *sines)
{
    const num_tables_t *t = &s->tools->num;
    uint64_t *sum = s->tools->work.gains.sum;
    num_t *have = s->tools->work.gains.have, *gain = s->tools->work.gains.gain, *hiss = s->tools->work.gains.hiss;
    num_t *sine = s->tools->work.gains.sine;
    unsigned lo = 2 * c->edge[e], hi = 2 * c->edge[e + 1], fine = c->fine[e + 1], first = s->first;
    measure(s, lo, hi, sum);
    num_t share = num_inverse(t, num_make(hi - lo, 0));
    for (unsigned m = 0; m < s->bands; m++) have[m] = num_mul(num_make(sum[m], 0), share);
    if (!s->header.single)
        for (unsigned i = 0; i < s->count[fine]; i++)
        {
            unsigned a = s->band[fine][i] - first, b = s->band[fine][i + 1] - first;
            num_t all = {0, -4096};
            for (unsigned m = a; m < b; m++) all = num_add(all, have[m]);
            all = num_mul(all, num_inverse(t, num_make(b - a, 0)));
            for (unsigned m = a; m < b; m++) have[m] = all;
        }
    bool quiet = (int)e == c->attack || (int)e == c->attack_before;
    unsigned at = c->noises > 1 && c->edge[e] >= c->noise_edge[1] ? 2 : 1;
    const num_t one = power(0, 0), unit = power(0, 10), tiny = power(0, -13), most = power(0, 57);
    // The squares of the limits
    static const num_t limits[4] = {{0x804e329eu, -32}, {0x80000000u, -31}, {0xff64fb9bu, -31}, {0xad78ebc6u, 35}};
    const uint8_t *band = s->band[fine];
    unsigned q = 0, i = 0;
    num_t noisy = one, clean = one, want = one;
    bool tonal = false;
    for (unsigned k = 0, m = 0; k < s->limits; k++)
    {
        unsigned from = m, end = s->limit[k + 1];
        num_t wants = tiny, haves = tiny;
        for (; m < end; m++)
        {
            if (!m || s->noise[q + 1] <= first + m)
            {
                if (m) q++;
                noisy = wanted_noise(s, ch, at, q);
                clean = num_inverse(t, num_add(one, noisy));
                noisy = num_mul(noisy, clean);
            }
            if (!m || band[i + 1] <= first + m)
            {
                if (m) i++;
                want = wanted(s, ch, e + 1, i);
                tonal = false;
                for (unsigned j = band[i] - first; j < band[i + 1] - first; j++) tonal |= sines[j];
            }
            wants = num_add(wants, want);
            haves = num_add(haves, have[m]);
            num_t g = num_mul(want, num_inverse(t, num_add(unit, have[m])));
            gain[m] = tonal ? num_mul(g, noisy) : quiet ? g : num_mul(g, clean);
            hiss[m] = num_mul(want, noisy);
            sine[m] = sines[m] ? num_mul(want, clean) : (num_t){0, -4096};
        }
        num_t limit = num_mul(num_mul(wants, num_inverse(t, haves)), limits[s->header.limit]);
        num_t cap = {0x9502f900u, 2};                   // 10^10
        if (num_less(cap, limit)) limit = cap;
        num_t total = tiny;
        for (m = from; m < end; m++)
        {
            if (num_less(limit, gain[m]))
            {
                hiss[m] = num_mul(num_mul(hiss[m], limit), num_inverse(t, gain[m]));
                gain[m] = limit;
            }
            total = num_add(total, num_mul(have[m], gain[m]));
            if (sine[m].m) total = num_add(total, sine[m]);
            else if (!quiet) total = num_add(total, hiss[m]);
        }
        num_t boost = num_mul(wants, num_inverse(t, total));
        static const num_t boosts = {0xa0c2bf4du, -30};         // 1.584893192^2
        if (num_less(boosts, boost)) boost = boosts;
        for (m = from; m < end; m++)
        {
            // Nothing may leave the range of the numbers.
            num_t g = num_mul(gain[m], boost), h = num_mul(num_make(sum[m], 0), g);
            if (num_less(most, h)) g = num_mul(g, num_mul(most, num_inverse(t, h)));
            c->gain[e][m] = pack(num_root(t, g));
            c->hiss[e][m] = sine[m].m || quiet ? 0 : whole(num_root(t, num_mul(hiss[m], boost)));
            c->sine[e][m] = sine[m].m ? whole(num_root(t, num_mul(sine[m], boost))) >> 1 : 0;
        }
    }
}

static void adjust(sbr_t *s, unsigned ch)
{
    channel_t *c = &s->channel[ch];
    uint8_t sines[MAX_BANDS];
    for (unsigned e = 0; e < c->envelopes; e++)
    {
        memset(sines, 0, sizeof(sines));
        for (unsigned i = 0; i < s->count[1] && c->harmonics; i++)
        {
            unsigned m = (s->band[1][i] + s->band[1][i + 1]) / 2 - s->first;
            sines[m] = c->harmonic[i] && ((int)e >= c->attack || c->sine_before[m]);
        }
        make_gains(s, ch, c, e, sines);
    }
    memcpy(c->sine_before, sines, sizeof(sines));
}

// --- Slots ----------------------------------------------------------------------------

static const int32_t smooth[5] = {0x2aaaaaab, 0x2697a512, 0x1becfa68, 0x0ebdb043, 0x04130598};     // Q31

static int32_t smooth_gain(const int32_t *const word[5], unsigned m)
{
    unsigned top = 0;
    for (unsigned i = 0; i < 5; i++) if ((word[i][m] & 255u) > top) top = word[i][m] & 255;
    int64_t sum = 0;
    for (unsigned i = 0; i < 5; i++) sum += (int64_t)(word[i][m] >> (top - (word[i][m] & 255))) * smooth[i];
    return ((int32_t)(sum >> 31) & ~255) | top;
}

static int32_t smooth_hiss(const int32_t *const word[5], unsigned m)
{
    int64_t sum = 0;
    for (unsigned i = 0; i < 5; i++) sum += (int64_t)word[i][m] * smooth[i];
    return sum >> 31;
}

// The high bands of a slot with their final level, noise and sines
static void finish_high(const sbr_t *s, const channel_t *c, unsigned slot, cpx_t *out)
{
    unsigned e = 0, n = s->bands, since = slot - 2 * c->edge[0];
    while (slot >= 2u * c->edge[e + 1]) e++;
    const int32_t *gain = c->gain[e], *hiss = c->hiss[e];
    int32_t made[2][MAX_BANDS];
    unsigned inside = slot - 2 * c->edge[e];
    if (!s->header.rough && inside < 4 && (int)e != c->attack && (int)e != c->attack_before)
    {
        const int32_t *g[5], *h[5];
        for (int i = 0, back = e; i < 5; i++)
        {
            int at = (int)slot - i;
            while (back >= 0 && at < 2 * c->edge[back]) back--;
            g[i] = back >= 0 ? c->gain[back] : c->old_gain[4 + at - 2 * c->edge[0]];
            h[i] = back >= 0 ? c->hiss[back] : c->old_hiss[4 + at - 2 * c->edge[0]];
        }
        for (unsigned m = 0; m < n; m++)
        {
            made[0][m] = smooth_gain(g, m);
            made[1][m] = c->sine[e][m] ? 0 : smooth_hiss(h, m);
        }
        gain = made[0];
        hiss = made[1];
    }
    const cpx_t *x = s->tools->high[slot];
    const int16_t (*v)[2] = &sbr_noise[(c->noise_at + since * n + 1) & 511];
    bands_level(out, x, gain, hiss, v, n);
    if (!c->harmonics) return;
    unsigned turn = (c->sine_at + since) & 3;
    for (unsigned m = 0; m < n; m++)
    {
        int32_t a = c->sine[e][m];
        if (!a) continue;
        if (turn & 2) a = -a;
        if (!(turn & 1)) out[m].re += a;
        else out[m].im += (s->first + m) & 1 ? -a : a;
    }
}

void sbr_prepare(sbr_t *s, unsigned ch, int32_t *time)
{
    sbr_tools_t *t = s->tools;
    channel_t *c = &s->channel[ch];
    unsigned slots = s->slots;
    for (unsigned i = 0; i < LEAD; i++) memcpy(t->low[i], c->low[i], sizeof(c->low[i]));
    for (unsigned i = 0; i < slots; i++) qmf_analyse(&t->qmf, time + 32 * i, t->low[LEAD + i]);
    for (unsigned i = 0; i < LEAD; i++) memcpy(c->low[i], t->low[slots + i], sizeof(c->low[i]));
    memcpy(time, time + 32 * slots, QMF_PAST * sizeof(*time));
    if (!ch) s->active = s->fresh;
    if (!s->active) return;
    update_chirp(s, c);
    make_high(s, c);
    adjust(s, ch);
    if (!s->reset) return;
    c->noise_at = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        memcpy(c->old_gain[i], c->gain[0], sizeof(c->gain[0]));
        memcpy(c->old_hiss[i], c->hiss[0], sizeof(c->hiss[0]));
    }
}

void sbr_bands(const sbr_t *s, unsigned ch, unsigned slot, cpx_t *band)
{
    const channel_t *c = &s->channel[ch];
    const cpx_t *low = s->tools->low[slot + 2];
    unsigned first = s->active ? s->first : 32, n = s->active ? s->bands : 0;
    if (slot < c->over)
    {
        first = c->first;
        n = c->bands;
        memcpy(band + first, c->tail[slot], n * sizeof(*band));
    }
    else if (n && slot >= 2u * c->edge[0] && slot < 2u * c->edge[c->envelopes]) finish_high(s, c, slot, band + first);
    else n = 0;
    memcpy(band, low, first * sizeof(*band));
    memset(band + first + n, 0, (64 - first - n) * sizeof(*band));
}

bool sbr_paired(const sbr_t *s) { return s->ps; }

void sbr_pair(sbr_t *s, unsigned slot, cpx_t *left, cpx_t *right)
{
    if (!slot) ps_begin(s->ps, &s->tools->num, s->slots);
    ps_slot(s->ps, &s->tools->num, slot, s->tools->low[slot + 2], LOW_WIDTH, left, right);
}

void sbr_advance(sbr_t *s, unsigned ch)
{
    if (s->ps) ps_end(s->ps, s->tools->low[s->slots - 4], LOW_WIDTH);
    channel_t *c = &s->channel[ch];
    c->over = c->bands = 0;
    if (s->active)
    {
        unsigned from = 2 * c->edge[0], end = 2 * c->edge[c->envelopes];
        for (unsigned i = s->slots; i < end; i++) finish_high(s, c, i, c->tail[i - s->slots]);
        c->over = end > s->slots ? end - s->slots : 0;
        c->first = s->first;
        c->bands = s->bands;
        c->noise_at = (c->noise_at + (end - from) * s->bands) & 511;
        c->sine_at = (c->sine_at + end - from) & 3;
        int32_t (*gain)[MAX_BANDS] = s->tools->work.last.gain, (*hiss)[MAX_BANDS] = s->tools->work.last.hiss;
        if (!s->header.rough)
            for (int i = 0, e = c->envelopes - 1; i < 4; i++)
            {
                int at = (int)end - 1 - i;
                while (e >= 0 && at < 2 * c->edge[e]) e--;
                memcpy(gain[3 - i], e >= 0 ? c->gain[e] : c->old_gain[4 + at - (int)from], sizeof(gain[0]));
                memcpy(hiss[3 - i], e >= 0 ? c->hiss[e] : c->old_hiss[4 + at - (int)from], sizeof(hiss[0]));
            }
        if (!s->header.rough)
        {
            memcpy(c->old_gain, gain, sizeof(c->old_gain));
            memcpy(c->old_hiss, hiss, sizeof(c->old_hiss));
        }
    }
    if (ch + 1 == s->channels) s->fresh = s->reset = false;
}
