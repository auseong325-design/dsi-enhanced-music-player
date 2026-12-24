// Vorbis I decoder, 32-bit fixed point. Spectra are Q24, VQ values are 16-bit
// mantissas with one exponent per codebook, codewords resolve through one table
// read in nearly all cases.
#include <stdlib.h>
#include <string.h>
#include "imdct.h"
#include "trig.h"
#include "vorbis.h"
#include "../alac/mix.h"
#include "../../codecs/helix/player_buffers.h"

enum { MAX_CHANNELS = 8, FAST = 10, RESIDUE_Q = 14, POSTS = 65 };

typedef struct {
    uint32_t *fast;             // length | payload << 6, or 0 | first << 6 | count << 22
    uint32_t *code;             // Left-aligned codewords above FAST bits, sorted
    uint32_t *other;            // Their length | payload << 6
    int16_t *value;
    uint32_t entries, others;
    uint16_t dim;
    uint8_t bits, shift;
} book_t;

typedef struct {
    uint8_t partitions, classes, multiplier, posts;
    uint8_t part_class[31];
    uint8_t dim[16], sub[16], master[16];
    int16_t book[16][8];
    uint16_t x[POSTS];
    uint8_t order[POSTS], low[POSTS], high[POSTS];
} floor_t;

typedef struct {
    uint8_t type, classes, classbook, passes;
    uint32_t begin, end, size;
    int16_t book[64][8];
    uint8_t *split;             // Class numbers for each entry of the class book
} residue_t;

typedef struct {
    uint8_t submaps, steps;
    uint8_t mag[256], ang[256];
    uint8_t mux[MAX_CHANNELS], floor[16], residue[16];
} mapping_t;

struct vorbis {
    unsigned channels, out;
    unsigned size[2];
    imdct_t *transform[2];
    int32_t *slope[2];          // Rising half of the window, size / 2 values
    book_t *book;
    floor_t *floor;
    residue_t *residue;
    mapping_t *mapping;
    unsigned books, floors, residues, mappings, modes, mode_bits;
    uint8_t mode_long[64], mode_map[64];
    unsigned last;              // Block length before this one, 0 after a restart
    int32_t *spectrum[MAX_CHANNELS];
    int32_t *tail[MAX_CHANNELS];        // Second half of the last block
    int32_t *y;                 // The block
    int32_t *fast;              // In its place, without cache misses
    int32_t *joint;             // Interleaved residue
    uint8_t *classes;
    int32_t gain[256];          // Floor amplitudes, Q31
    mix_t mix;
    int16_t curve[MAX_CHANNELS][POSTS];
    struct chunk { struct chunk *next; size_t used, size; uint8_t data[] __attribute__((aligned(8))); } *heap;
};

typedef struct {
    const uint32_t *w;
    uint32_t pos, end;
} bits_t;

// The next 32 bits. Codewords and fields come least significant bit first.
static inline uint32_t peek(const uint32_t *w, uint32_t pos)
{
    const uint32_t *p = w + (pos >> 5);
    unsigned s = pos & 31;
    return p[0] >> s | p[1] << 1 << (31 - s);
}

static inline uint32_t get(bits_t *b, unsigned n)
{
    if (b->end - b->pos < n || b->pos > b->end)
    {
        b->pos = b->end + 1;
        return 0;
    }
    uint32_t v = n ? peek(b->w, b->pos) << (32 - n) >> (32 - n) : 0;
    b->pos += n;
    return v;
}

static inline bool over(const bits_t *b) { return b->pos > b->end; }

// Setup data in a few big blocks, freed together.
static void *take(vorbis_t *v, size_t bytes)
{
    bytes = (bytes + 7) & ~(size_t)7;
    struct chunk *c = v->heap;
    if (!c || c->size - c->used < bytes)
    {
        size_t size = bytes > 8192 ? bytes : 16384;
        if (bytes > 4u << 20 || !(c = malloc(sizeof(*c) + size))) return NULL;
        c->used = 0;
        c->size = size;
        // A big block goes behind the current one, which still has room.
        if (v->heap && bytes > 8192) c->next = v->heap->next, v->heap->next = c;
        else c->next = v->heap, v->heap = c;
    }
    void *p = c->data + c->used;
    c->used += bytes;
    return memset(p, 0, bytes);
}

static unsigned ilog(uint32_t v) { return v ? 32 - __builtin_clz(v) : 0; }

static uint32_t reverse(uint32_t x)
{
    x = x >> 16 | x << 16;
    x = (x >> 8 & 0x00ff00ff) | (x << 8 & 0xff00ff00);
    x = (x >> 4 & 0x0f0f0f0f) | (x << 4 & 0xf0f0f0f0);
    x = (x >> 2 & 0x33333333) | (x << 2 & 0xcccccccc);
    return (x >> 1 & 0x55555555) | (x << 1 & 0xaaaaaaaa);
}

static double power(int e)
{
    double v = 1, f = e < 0 ? 0.5 : 2;
    for (unsigned n = e < 0 ? -e : e; n; n >>= 1, f *= f)
        if (n & 1) v *= f;
    return v;
}

static double real(uint32_t v)
{
    double m = v & 0x1fffff;
    return (v >> 31 ? -m : m) * power((int)(v >> 21 & 1023) - 788);
}

// Fills the fast table and the sorted list of long codewords. length[i] 0: unused.
static bool codewords(vorbis_t *v, book_t *b, const uint8_t *length, bool vectors)
{
    unsigned used = 0, longest = 0, others = 0;
    for (uint32_t i = 0; i < b->entries; i++)
        if (length[i])
        {
            used++;
            if (length[i] > longest) longest = length[i];
            if (length[i] > FAST) others++;
        }
    if (!used) return true;
    b->bits = longest < FAST ? longest : FAST;
    b->fast = take(v, sizeof(uint32_t) << b->bits);
    if (!b->fast) return false;
    if (others)
    {
        b->code = take(v, others * 4);
        b->other = take(v, others * 4);
        if (!b->code || !b->other) return false;
    }
    if (used == 1)              // One entry: any single bit stands for it
    {
        uint32_t i = 0;
        while (!length[i]) i++;
        uint32_t e = 1 | (vectors ? i * b->dim : i) << 6;
        b->bits = 1;
        b->fast = take(v, 8);
        if (!b->fast) return false;
        b->fast[0] = b->fast[1] = e;
        return true;
    }
    // The lowest free node of the tree at each length, left aligned.
    uint32_t free_node[33] = {0};
    bool begun = false;
    for (uint32_t i = 0; i < b->entries; i++)
    {
        unsigned n = length[i], z = n;
        if (!n) continue;
        uint32_t code;
        if (!begun)
        {
            code = 0;
            begun = true;
            for (unsigned k = 1; k <= n; k++) free_node[k] = 1u << (32 - k);
        }
        else
        {
            while (z && !free_node[z]) z--;
            if (!z) return false;                   // More codewords than the tree holds
            code = free_node[z];
            free_node[z] = 0;
            for (unsigned k = n; k > z; k--) free_node[k] = code + (1u << (32 - k));
        }
        uint32_t payload = (vectors ? i * b->dim : i) << 6 | n;
        if (n <= FAST)
            for (uint32_t k = reverse(code); k < 1u << b->bits; k += 1u << n) b->fast[k] = payload;
        else
        {
            // Insertion sort is fine: codewords nearly come in order.
            uint32_t at = b->others++;
            for (; at && b->code[at-1] > code; at--)
            {
                b->code[at] = b->code[at-1];
                b->other[at] = b->other[at-1];
            }
            b->code[at] = code;
            b->other[at] = payload;
        }
    }
    for (uint32_t i = 0; i < b->others;)
    {
        uint32_t prefix = b->code[i] >> (32 - FAST), first = i;
        while (i < b->others && b->code[i] >> (32 - FAST) == prefix) i++;
        uint32_t count = i - first > 1023 ? 1023 : i - first;
        b->fast[reverse(prefix << (32 - FAST))] = first << 6 | count << 22;
    }
    return true;
}

// 2^exponent bounds the values, which become 16-bit mantissas.
static bool vectors(vorbis_t *v, book_t *b, bits_t *in, unsigned type, const uint8_t *length)
{
    double low = real(get(in, 32)), step = real(get(in, 32));
    unsigned bits = get(in, 4) + 1;
    bool chain = get(in, 1);
    uint32_t n = b->entries * b->dim;
    if (type == 1)
    {
        // The largest n with n^dim <= entries
        for (n = 1; ; n++)
        {
            uint64_t p = 1;
            for (unsigned k = 0; k < b->dim && p <= b->entries; k++) p *= n + 1;
            if (p > b->entries) break;
        }
    }
    if (over(in) || in->end - in->pos < (uint64_t)n * bits) return false;
    uint16_t *raw = malloc(n * sizeof(*raw));
    int32_t *level = malloc(n * sizeof(*level));
    b->value = take(v, (size_t)b->entries * b->dim * sizeof(int16_t));
    bool ok = raw && level && b->value;
    if (ok)
    {
        unsigned top = 0;
        for (uint32_t i = 0; i < n; i++)
        {
            raw[i] = get(in, bits);
            if (raw[i] > top) top = raw[i];
        }
        double a = low < 0 ? -low : low, z = low + step * top, bound = z < 0 ? -z : z;
        if (a > bound) bound = a;
        if (chain) bound *= b->dim;
        int e = -RESIDUE_Q - 1;
        double unit = 1.0 / (1 << (RESIDUE_Q + 1));
        while (bound > unit && e < 17) e++, unit *= 2;
        double scale = 1073741824.0 / unit;             // Q30 against the bound
        for (uint32_t i = 0; i < n; i++)
        {
            double x = (low + step * raw[i]) * scale;
            level[i] = x >= 1073741824.0 ? 1 << 30 : x <= -1073741824.0 ? -(1 << 30) : (int32_t)(x < 0 ? x - 0.5 : x + 0.5);
        }
        // value = mantissa * 2^(e - 15), residue = value * 2^RESIDUE_Q
        int down = 15, up = e - 15 + RESIDUE_Q;
        if (up < 0) down -= up, up = 0;
        b->shift = up;
        for (uint32_t i = 0; i < b->entries; i++)
        {
            if (!length[i]) continue;
            int32_t last = 0;
            uint32_t divisor = 1;
            for (unsigned k = 0; k < b->dim; k++)
            {
                int32_t x = level[type == 1 ? i / divisor % n : i * b->dim + k] + last;
                if (chain) last = x;
                if (type == 1) divisor *= n;
                x = down > 31 ? 0 : (int32_t)(((int64_t)x + (1LL << (down - 1))) >> down);
                b->value[i * b->dim + k] = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
            }
        }
    }
    free(raw);
    free(level);
    return ok;
}

static bool read_book(vorbis_t *v, book_t *b, bits_t *in)
{
    if (get(in, 24) != 0x564342) return false;
    b->dim = get(in, 16);
    b->entries = get(in, 24);
    if (!b->entries || b->entries > 65536 || b->dim > 256 || (uint64_t)b->entries * b->dim > 1 << 20) return false;
    uint8_t *length = malloc(b->entries);
    if (!length) return false;
    bool ok = true;
    if (get(in, 1))             // Ordered
    {
        unsigned n = get(in, 5) + 1;
        for (uint32_t i = 0; i < b->entries && ok; n++)
        {
            uint32_t count = get(in, ilog(b->entries - i));
            if (n > 32 || count > b->entries - i || over(in)) ok = false;
            else memset(length + i, n, count), i += count;
        }
    }
    else
    {
        bool sparse = get(in, 1);
        for (uint32_t i = 0; i < b->entries; i++) length[i] = sparse && !get(in, 1) ? 0 : get(in, 5) + 1;
        ok = !over(in);
    }
    unsigned type = get(in, 4);
    ok = ok && type <= 2 && (!type || (b->dim && vectors(v, b, in, type, length))) && codewords(v, b, length, type != 0);
    free(length);
    return ok && !over(in);
}

static bool read_floor(vorbis_t *v, floor_t *f, bits_t *in)
{
    unsigned classes = 0;
    f->partitions = get(in, 5);
    for (unsigned i = 0; i < f->partitions; i++)
    {
        f->part_class[i] = get(in, 4);
        if (f->part_class[i] >= classes) classes = f->part_class[i] + 1;
    }
    for (unsigned i = 0; i < classes; i++)
    {
        f->dim[i] = get(in, 3) + 1;
        f->sub[i] = get(in, 2);
        if (f->sub[i] && (f->master[i] = get(in, 8)) >= v->books) return false;
        for (unsigned k = 0; k < 1u << f->sub[i]; k++)
            if ((f->book[i][k] = (int)get(in, 8) - 1) >= (int)v->books) return false;
    }
    f->multiplier = get(in, 2) + 1;
    unsigned range = get(in, 4), n = 2;
    f->x[0] = 0;
    f->x[1] = 1 << range;
    for (unsigned i = 0; i < f->partitions; i++)
        for (unsigned k = 0; k < f->dim[f->part_class[i]]; k++)
        {
            if (n == POSTS) return false;
            f->x[n++] = get(in, range);
        }
    f->posts = n;
    for (unsigned i = 0; i < n; i++)
    {
        unsigned at = i;
        for (; at && f->x[f->order[at-1]] > f->x[i]; at--) f->order[at] = f->order[at-1];
        if (at && f->x[f->order[at-1]] == f->x[i]) return false;
        f->order[at] = i;
        f->low[i] = 0;
        f->high[i] = 1;
        for (unsigned k = 0; k < i; k++)
        {
            if (f->x[k] < f->x[i] && f->x[k] > f->x[f->low[i]]) f->low[i] = k;
            if (f->x[k] > f->x[i] && f->x[k] < f->x[f->high[i]]) f->high[i] = k;
        }
    }
    return !over(in);
}

static bool read_residue(vorbis_t *v, residue_t *r, bits_t *in)
{
    r->type = get(in, 16);
    r->begin = get(in, 24);
    r->end = get(in, 24);
    r->size = get(in, 24) + 1;
    r->classes = get(in, 6) + 1;
    r->classbook = get(in, 8);
    if (r->type > 2 || r->classbook >= v->books || r->end < r->begin) return false;
    uint8_t cascade[64];
    for (unsigned i = 0; i < r->classes; i++)
    {
        cascade[i] = get(in, 3);
        if (get(in, 1)) cascade[i] |= get(in, 5) << 3;
    }
    for (unsigned i = 0; i < r->classes; i++)
        for (unsigned k = 0; k < 8; k++)
        {
            r->book[i][k] = -1;
            if (!(cascade[i] >> k & 1)) continue;
            unsigned n = get(in, 8);
            if (n >= v->books || !v->book[n].value) return false;
            r->book[i][k] = n;
            if (r->passes <= k) r->passes = k + 1;
        }
    const book_t *b = &v->book[r->classbook];
    if (over(in) || !b->dim || !(r->split = take(v, b->entries * b->dim))) return false;
    for (uint32_t i = 0; i < b->entries; i++)
    {
        uint32_t e = i;
        for (unsigned k = b->dim; k--; e /= r->classes) r->split[i * b->dim + k] = e % r->classes;
    }
    return true;
}

static bool read_mapping(vorbis_t *v, mapping_t *m, bits_t *in)
{
    if (get(in, 16)) return false;
    m->submaps = get(in, 1) ? get(in, 4) + 1 : 1;
    if (get(in, 1))
    {
        unsigned bits = ilog(v->channels - 1);
        m->steps = get(in, 8) + 1;                  // 256 wraps to 0, not used by any encoder
        for (unsigned i = 0; i < m->steps; i++)
        {
            m->mag[i] = get(in, bits);
            m->ang[i] = get(in, bits);
            if (m->mag[i] == m->ang[i] || m->mag[i] >= v->channels || m->ang[i] >= v->channels) return false;
        }
    }
    if (get(in, 2)) return false;
    if (m->submaps > 1)
        for (unsigned i = 0; i < v->channels; i++)
            if ((m->mux[i] = get(in, 4)) >= m->submaps) return false;
    for (unsigned i = 0; i < m->submaps; i++)
    {
        get(in, 8);
        m->floor[i] = get(in, 8);
        m->residue[i] = get(in, 8);
        if (m->floor[i] >= v->floors || m->residue[i] >= v->residues) return false;
    }
    return !over(in);
}

static const char *read_setup(vorbis_t *v, bits_t *in)
{
    static const char memory[] = "Out of memory", damaged[] = "Damaged Vorbis header";
    v->books = get(in, 8) + 1;
    if (!(v->book = take(v, v->books * sizeof(*v->book)))) return memory;
    for (unsigned i = 0; i < v->books; i++)
        if (!read_book(v, &v->book[i], in)) return damaged;
    for (unsigned n = get(in, 6) + 1; n; n--)
        if (get(in, 16)) return damaged;
    v->floors = get(in, 6) + 1;
    if (!(v->floor = take(v, v->floors * sizeof(*v->floor)))) return memory;
    for (unsigned i = 0; i < v->floors; i++)
    {
        unsigned type = get(in, 16);
        if (type == 0) return "Vorbis floor 0 not supported";
        if (type != 1 || !read_floor(v, &v->floor[i], in)) return damaged;
    }
    v->residues = get(in, 6) + 1;
    if (!(v->residue = take(v, v->residues * sizeof(*v->residue)))) return memory;
    for (unsigned i = 0; i < v->residues; i++)
        if (!read_residue(v, &v->residue[i], in)) return damaged;
    v->mappings = get(in, 6) + 1;
    if (!(v->mapping = take(v, v->mappings * sizeof(*v->mapping)))) return memory;
    for (unsigned i = 0; i < v->mappings; i++)
        if (!read_mapping(v, &v->mapping[i], in)) return damaged;
    v->modes = get(in, 6) + 1;
    v->mode_bits = ilog(v->modes - 1);
    for (unsigned i = 0; i < v->modes; i++)
    {
        v->mode_long[i] = get(in, 1);
        if (get(in, 32) || (v->mode_map[i] = get(in, 8)) >= v->mappings) return damaged;
    }
    return get(in, 1) && !over(in) ? NULL : damaged;
}

vorbis_t *vorbis_open(const uint8_t *id, const uint8_t *setup, uint32_t bytes, const char **error)
{
    *error = "Damaged Vorbis header";
    vorbis_t *v = calloc(1, sizeof(*v));
    if (!v)
    {
        *error = "Out of memory";
        return NULL;
    }
    v->channels = id[11];
    v->size[0] = 1u << (id[28] & 15);
    v->size[1] = 1u << (id[28] >> 4);
    if (memcmp(id, "\1vorbis\0\0\0\0", 11) || !v->channels || v->size[0] < 64 || v->size[1] > 8192 ||
        v->size[0] > v->size[1] || !(id[29] & 1) || bytes < 8 || memcmp(setup, "\5vorbis", 7)) goto fail;
    if (v->channels > MAX_CHANNELS)
    {
        *error = "Too many channels";
        goto fail;
    }
    v->out = v->channels > 2 ? 2 : v->channels;
    // Vorbis puts the centre second and the LFE last. The mix wants WAVE order.
    mix_setup(&v->mix, v->channels, 0);
    if (v->channels > 2)
    {
        static const uint8_t place[6][8] = {{0, 2, 1}, {0, 1, 2, 3}, {0, 2, 1, 3, 4}, {0, 2, 1, 4, 5, 3},
                                            {0, 2, 1, 5, 6, 4, 3}, {0, 2, 1, 6, 7, 4, 5, 3}};
        mix_t m = v->mix;
        for (unsigned k = 0; k < v->channels; k++)
            for (int c = 0; c < 2; c++) v->mix.gain[c][k] = m.gain[c][place[v->channels - 3][k]];
    }
    double g = 2147483647.0;
    for (int i = 255; i >= 0; i--, g *= 0.938979872786) v->gain[i] = (int32_t)(g + 0.5);
    bits_t in = {(const uint32_t *)setup, 56, bytes * 8};
    const char *text = read_setup(v, &in);
    if (text)
    {
        *error = text;
        goto fail;
    }
    unsigned half = v->size[1] / 2;
    uint32_t most = 1;
    for (unsigned i = 0; i < v->residues; i++)
    {
        const residue_t *r = &v->residue[i];
        uint32_t n = r->type == 2 ? half * v->channels : half;
        if (n > r->end) n = r->end;
        n = n > r->begin ? (n - r->begin) / r->size + v->book[r->classbook].dim : 1;
        if (r->type != 2) n *= v->channels;
        if (n > most) most = n;
    }
    *error = "Out of memory";
    v->classes = take(v, most);
    v->joint = take(v, half * v->channels * 4 + 64);
    v->y = take(v, half * 4);
    bool ok = v->classes && v->joint && v->y;
    for (unsigned c = 0; c < v->channels && ok; c++)
        ok = (v->spectrum[c] = take(v, half * 4)) && (v->tail[c] = take(v, half / 2 * 4));
    for (unsigned k = 0; k < 2 && ok; k++)
    {
        unsigned n = v->size[k];
        v->transform[k] = imdct_open(n);
        v->slope[k] = take(v, n / 2 * 4);
        ok = v->transform[k] && v->slope[k];
        for (unsigned i = 0; i < n / 2 && ok; i++)
        {
            int32_t s, c;
            sincos31((2 * i + 1) * (0x40000000u / n), &s, &c);
            sincos31((uint32_t)((int64_t)s * s >> 32), &s, &c);
            v->slope[k][i] = s;
        }
    }
    if (ok) return v;
fail:
    vorbis_close(v);
    return NULL;
}

void vorbis_close(vorbis_t *v)
{
    if (!v) return;
    while (v->heap)
    {
        struct chunk *c = v->heap;
        v->heap = c->next;
        free(c);
    }
    fast_give(v->fast);
    free(v->transform[0]);
    free(v->transform[1]);
    free(v);
}

unsigned vorbis_channels(const vorbis_t *v) { return v->out; }
unsigned vorbis_max_frames(const vorbis_t *v) { return v->size[1] / 2; }
void vorbis_restart(vorbis_t *v) { v->last = 0; }

unsigned vorbis_block(const vorbis_t *v, uint8_t first)
{
    unsigned mode = first >> 1 & ((1u << v->mode_bits) - 1);
    return first & 1 || mode >= v->modes ? 0 : v->size[v->mode_long[mode]];
}

unsigned vorbis_frames(const vorbis_t *v, uint8_t first)
{
    unsigned n = vorbis_block(v, first);
    return n && v->last ? v->last / 4 + n / 4 : 0;
}

void vorbis_skip(vorbis_t *v, uint8_t first) { v->last = vorbis_block(v, first); }

// length | payload << 6 of a codeword that the fast table does not hold. 0: none.
static __attribute__((noinline)) uint32_t long_word(const book_t *b, uint32_t e, uint32_t ahead)
{
    uint32_t lo = e >> 6 & 0xffff, n = e >> 22, code = reverse(ahead);
    if (!n) return 0;
    if (n == 1023) n = b->others - lo;
    while (n > 1)
    {
        uint32_t half = n / 2;
        if (b->code[lo + half] <= code) lo += half, n -= half;
        else n = half;
    }
    e = b->other[lo];
    return (code ^ b->code[lo]) >> (32 - (e & 63)) ? 0 : e;
}

// The payload of the next codeword, or -1 at the end of the packet.
static int scalar(const book_t *b, bits_t *in)
{
    if (!b->bits) return -1;
    uint32_t ahead = peek(in->w, in->pos), e = b->fast[ahead & ((1u << b->bits) - 1)];
    if (!(e & 63) && !(e = long_word(b, e, ahead)))
    {
        in->pos = in->end + 1;
        return -1;
    }
    in->pos += e & 63;
    return in->pos > in->end ? -1 : (int)(e >> 6);
}

// The entry of a book that is not used for vectors.
static int entry(const book_t *b, bits_t *in)
{
    int e = scalar(b, in);
    return e > 0 && b->value ? e / b->dim : e;
}

// Adds n values as a run of vectors. False at the end of the packet.
static bool run(const book_t *b, bits_t *in, int32_t *out, int n)
{
    const uint32_t *w = in->w, *fast = b->fast, mask = (1u << b->bits) - 1;
    const int16_t *value = b->value;
    uint32_t pos = in->pos, end = in->end;
    int dim = b->dim, shift = b->shift;
    if (!b->bits) return true;
#define WORD(vector) \
        uint32_t ahead = peek(w, pos), e = fast[ahead & mask]; \
        if (__builtin_expect(!(e & 63), 0) && !(e = long_word(b, e, ahead))) goto stop; \
        pos += e & 63; \
        if (pos > end) goto stop; \
        const int16_t *vector = value + (e >> 6)
    if (dim == 2)
        for (; n >= 2; n -= 2, out += 2)
        {
            WORD(p);
            int32_t a = out[0], c = out[1];
            a += p[0] << shift;
            c += p[1] << shift;
            out[0] = a;
            out[1] = c;
        }
    else if (!(dim & 3))
        for (; n > 0; n -= dim)
        {
            WORD(p);
            int left = dim < n ? dim : n;
            for (; left > 3; left -= 4, out += 4, p += 4)
            {
                int32_t a = out[0], c = out[1], g = out[2], h = out[3];
                a += p[0] << shift;
                c += p[1] << shift;
                g += p[2] << shift;
                h += p[3] << shift;
                out[0] = a;
                out[1] = c;
                out[2] = g;
                out[3] = h;
            }
            for (; left > 0; left--) *out++ += *p++ << shift;
        }
    else
        for (; n > 0; n -= dim)
        {
            WORD(p);
            int left = dim < n ? dim : n;
            do *out++ += *p++ << shift; while (--left);
        }
    in->pos = pos;
    return true;
stop:
    in->pos = end + 1;
    return false;
}

// Residue type 0: the values of a vector lie n / dim apart.
static bool scattered(const book_t *b, bits_t *in, int32_t *out, int n)
{
    int step = n / b->dim;
    if (!b->bits) return true;
    for (int i = 0; i < step; i++)
    {
        int e = scalar(b, in);
        if (e < 0) return false;
        for (unsigned k = 0; k < b->dim; k++) out[i + k * step] += b->value[e + k] << b->shift;
    }
    return true;
}

// Decodes the residue of count vectors into vec[], which start at zero.
static void residue(vorbis_t *v, const residue_t *r, bits_t *in, int32_t **vec, unsigned count, uint32_t length)
{
    uint32_t begin = r->begin < length ? r->begin : length, end = r->end < length ? r->end : length;
    uint32_t parts = (end - begin) / r->size;
    const book_t *phrase = &v->book[r->classbook];
    unsigned words = phrase->dim, stride = parts + words;
    for (unsigned pass = 0; pass < r->passes; pass++)
        for (uint32_t part = 0; part < parts;)
        {
            if (!pass)
                for (unsigned j = 0; j < count; j++)
                {
                    int e = scalar(phrase, in);
                    if (e < 0) return;
                    // With a value table the payload is already multiplied
                    memcpy(v->classes + j * stride + part, r->split + (phrase->value ? (unsigned)e : e * words), words);
                }
            for (unsigned i = 0; i < words && part < parts; i++, part++)
                for (unsigned j = 0; j < count; j++)
                {
                    int n = r->book[v->classes[j * stride + part]][pass];
                    if (n < 0) continue;
                    int32_t *out = vec[j] + begin + part * r->size;
                    if (!(r->type ? run : scattered)(&v->book[n], in, out, r->size)) return;
                }
        }
}

// Reads the curve of one channel. False: the channel is silent.
static bool read_curve(const vorbis_t *v, const floor_t *f, bits_t *in, int16_t *y)
{
    static const uint16_t ranges[4] = {256, 128, 86, 64};
    int range = ranges[f->multiplier - 1];
    if (!get(in, 1)) return false;
    unsigned bits = ilog(range - 1), n = 2;
    y[0] = get(in, bits);
    y[1] = get(in, bits);
    for (unsigned i = 0; i < f->partitions; i++)
    {
        unsigned c = f->part_class[i], sub = f->sub[c], pick = 0;
        if (sub)
        {
            int e = entry(&v->book[f->master[c]], in);
            if (e < 0) return false;
            pick = e;
        }
        for (unsigned k = 0; k < f->dim[c]; k++, pick >>= sub)
        {
            int b = f->book[c][pick & ((1u << sub) - 1)], e = 0;
            if (b >= 0 && (e = entry(&v->book[b], in)) < 0) return false;
            y[n++] = e;
        }
    }
    if (over(in)) return false;
    // Differences to the line between the neighbours. Bit 15: not on it.
    uint8_t used[POSTS] = {1, 1};
    for (unsigned i = 2; i < n; i++)
    {
        unsigned lo = f->low[i], hi = f->high[i];
        int y0 = y[lo], dy = y[hi] - y0, dx = f->x[hi] - f->x[lo], off = f->x[i] - f->x[lo];
        int line = dy < 0 ? y0 - -dy * off / dx : y0 + dy * off / dx;
        int val = y[i], up = range - line, down = line, room = 2 * (up < down ? up : down);
        if (val)
        {
            used[lo] = used[hi] = used[i] = 1;
            if (val >= room) val = up > down ? val - down + line : line - val + up - 1;
            else val = val & 1 ? line - (val + 1) / 2 : line + val / 2;
        }
        else val = line;
        y[i] = val < 0 ? 0 : val >= range ? range - 1 : val;
    }
    for (unsigned i = 0; i < n; i++) y[i] = used[i] ? y[i] * f->multiplier : -1;
    return true;
}

// Residue Q14 times amplitude Q31 to Q24
static inline int32_t amplify(int32_t r, int32_t gain)
{
    int64_t p = (int64_t)r * gain;
    return (int32_t)((uint32_t)p >> 21 | (uint32_t)(p >> 32) << 11);
}

// Multiplies the spectrum with the curve, drawn as line segments.
static void apply_curve(const vorbis_t *v, const floor_t *f, const int16_t *y, int32_t *s, int n)
{
    int x = 0, level = y[0];
    for (unsigned i = 1; i < f->posts && x < n; i++)
    {
        int next = y[f->order[i]], end = f->x[f->order[i]];
        if (next < 0) continue;
        int dx = end - x, dy = next - level, base = dy / dx, rest = (dy < 0 ? -dy : dy) - (base < 0 ? -base : base) * dx;
        int step = dy < 0 ? -1 : 1, error = 0, at = level, stop = end < n ? end : n;
        for (;;)
        {
            *s = amplify(*s, v->gain[at & 255]);
            s++;
            if (++x >= stop) break;
            at += base;
            error += rest;
            if (error >= dx) error -= dx, at += step;
        }
        x = end;
        level = next;
    }
    for (int32_t g = v->gain[level & 255]; x < n; x++, s++) *s = amplify(*s, g);
}

static void uncouple(int32_t *restrict mag, int32_t *restrict ang, int n)
{
    for (int i = 0; i < n; i++)
    {
        int32_t m = mag[i], a = ang[i], t = m > 0 ? a : -a;
        if (a > 0) ang[i] = m - t;
        else mag[i] = m + t, ang[i] = m;
    }
}

// The common case in one go: interleaved residue, one coupling step.
static void split_pair(const int32_t *restrict in, int32_t *restrict left, int32_t *restrict right, int n)
{
    for (; n > 0; n--, in += 2)
    {
        int32_t m = in[0], a = in[1], t = m > 0 ? a : -a;
        if (a > 0) *left++ = m, *right++ = m - t;
        else *left++ = m + t, *right++ = m;
    }
}

static inline int32_t q31(int64_t p)
{
    int32_t hi = (int32_t)(p >> 32);
    if (hi >> 23 != hi >> 31) return hi >> 31 ^ INT32_MAX;
    return (int32_t)((uint32_t)hi << 8 | (uint32_t)p >> 24);
}

static inline int32_t widen(int32_t v)
{
    return v >> 24 != v >> 31 ? v >> 31 ^ INT32_MAX : (int32_t)((uint32_t)v << 7);
}

// Joins the end of the last block with the start of this one. y are middle
// halves of the transforms: tail is x[n/2..], head is x[..n/2] of its block.
static void overlap(const int32_t *tail, unsigned before, const int32_t *head, unsigned now, const int32_t *slope,
                    int32_t *out, unsigned stride)
{
    unsigned h = (before < now ? before : now) / 4;
    for (unsigned i = before / 4 - h; i; i--, out += stride) *out = widen(*tail++);
    int32_t *back = out + (2 * h - 1) * stride;
    const int32_t *up = slope, *down = slope + 2 * h - 1, *p = head + h - 1;
    for (unsigned i = h; i; i--, out += stride, back -= stride)
    {
        int32_t a = *tail++, b = *p--, x = *up++, z = *down--, c = -b;
        *out = q31((int64_t)a * z + (int64_t)c * x);
        *back = q31((int64_t)a * x + (int64_t)b * z);
    }
    out += h * stride;
    head += h;
    for (unsigned i = now / 4 - h; i; i--, out += stride) *out = widen(*head++);
}

int vorbis_decode(vorbis_t *v, const uint8_t *packet, uint32_t bytes, int32_t *out)
{
    bits_t in = {(const uint32_t *)packet, 0, bytes * 8};
    if (!bytes || get(&in, 1)) return -1;
    unsigned mode = get(&in, v->mode_bits);
    if (mode >= v->modes) return -1;
    bool is_long = v->mode_long[mode];
    const mapping_t *m = &v->mapping[v->mode_map[mode]];
    unsigned n = v->size[is_long], half = n / 2, channels = v->channels;
    if (is_long) get(&in, 2);           // The window shapes follow from the neighbours
    if (over(&in)) return -1;

    int16_t (*curve)[POSTS] = v->curve;
    bool sound[MAX_CHANNELS], need[MAX_CHANNELS];
    for (unsigned c = 0; c < channels; c++)
        sound[c] = need[c] = read_curve(v, &v->floor[m->floor[m->mux[c]]], &in, curve[c]);
    for (unsigned i = 0; i < m->steps; i++)
        if (need[m->mag[i]] || need[m->ang[i]]) need[m->mag[i]] = need[m->ang[i]] = true;
    bool paired = false;
    for (unsigned s = 0; s < m->submaps; s++)
    {
        const residue_t *r = &v->residue[m->residue[s]];
        int32_t *vec[MAX_CHANNELS], *all[MAX_CHANNELS];
        unsigned count = 0, total = 0;
        for (unsigned c = 0; c < channels; c++)
            if (m->mux[c] == s)
            {
                all[total++] = v->spectrum[c];
                if (need[c]) vec[count++] = v->spectrum[c];
            }
        if (r->type != 2 || total == 1)
        {
            for (unsigned c = 0; c < total; c++) memset(all[c], 0, half * 4);
            if (count) residue(v, r, &in, vec, count, half);
            continue;
        }
        if (!count)
        {
            for (unsigned c = 0; c < total; c++) memset(all[c], 0, half * 4);
            continue;
        }
        memset(v->joint, 0, half * total * 4);
        residue(v, r, &in, &v->joint, 1, half * total);
        if (total == 2 && m->steps == 1 && all[0] == v->spectrum[m->mag[0]])
        {
            split_pair(v->joint, all[0], all[1], half);
            paired = true;
            continue;
        }
        for (unsigned c = 0; c < total; c++)
            for (unsigned i = 0; i < half; i++) all[c][i] = v->joint[i * total + c];
    }
    if (!paired)
        for (int i = m->steps - 1; i >= 0; i--) uncouple(v->spectrum[m->mag[i]], v->spectrum[m->ang[i]], half);

    if (!v->fast && (v->fast = fast_take(v->size[1] / 2 * 4)))
        imdct_move(v->transform[1], v->fast + v->size[1] / 2, FAST_BYTES - v->size[1] / 2 * 4);
    unsigned before = v->last, frames = before ? before / 4 + n / 4 : 0;
    const int32_t *slope = v->slope[is_long && before == n];
    int32_t *pcm = channels > 2 ? v->joint : out;
    for (unsigned c = 0; c < channels; c++)
    {
        int32_t *y = v->fast ? v->fast : v->y;
        if (sound[c])
        {
            apply_curve(v, &v->floor[m->floor[m->mux[c]]], curve[c], v->spectrum[c], half);
            imdct(v->transform[is_long], v->spectrum[c], y);
        }
        else memset(y, 0, half * 4);
        if (before) overlap(v->tail[c], before, y, n, slope, pcm + c, channels);
        memcpy(v->tail[c], y + half / 2, half / 2 * 4);
    }
    if (channels > 2)
        for (unsigned i = 0; i < frames; i++, pcm += channels, out += 2) mix_frame(&v->mix, pcm, channels, out);
    v->last = n;
    return frames;
}
