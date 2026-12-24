// MPEG-4 AAC Low Complexity decoder, 32-bit fixed point. The Huffman, band and window
// tables are those of the Helix decoder, which movies use.
#include <stdlib.h>
#include <string.h>
#include "aac.h"
#include "bits.h"
#include "sbr.h"
#include "tables.h"
#include "../alac/mix.h"
#include "../common/imdct.h"
#include "../common/trig.h"
#include "../../codecs/helix/player_buffers.h"
#include "../../codecs/helix_aac/coder.h"

enum { ONLY_LONG, LONG_START, EIGHT_SHORT, LONG_STOP };
enum { SCE, CPE, CCE, LFE, DSE, PCE, FIL, END };
enum { NOISE = 13, INTENSITY_NEGATIVE = 14, INTENSITY = 15 };
enum { CHANNELS = 8, BANDS = 16, FAST = 8 };
enum { FRAMES = 4 };                    // Rows of so many frames stay before the last ones move back.
// Full scale of samples before the output stage. Leaves 30 dB of headroom.
enum { LEVEL = 26, MOST = 1 << 28 };

typedef struct { uint8_t order, down; uint8_t length; int8_t coef[20]; uint8_t bits; } tns_t;

typedef struct {
    uint8_t sequence, shape, max_sfb, windows, groups;
    uint8_t length[8];                  // Windows per group
    uint8_t book[8 * BANDS];            // Bands from group * BANDS, or up to 51 for a long window
    int16_t factor[8 * BANDS];
    uint8_t filters[8];
    tns_t tns[8][3];
} ics_t;

typedef struct {
    int32_t overlap[512];
    uint8_t sequence, shape;            // Of the block before
} channel_t;

typedef struct { uint16_t start, map; uint8_t count; } book_t;     // State after FAST bits

// The synthesis behind SBR
typedef struct {
    unsigned at[2];                     // The rows before the frame, per side
    cpx_t rows[2][(QMF_ROWS + FRAMES * SBR_SLOTS) * QMF_WIDTH];
} synthesis_t;

struct aac {
    aac_config_t config;
    unsigned rate_index, frame;         // 1024 or 960
    int32_t power[4];                   // 2^(k/4), Q30, times 1024 / frame
    imdct_t *longer, *shorter;
    const int32_t *window[2][2];        // Shape, short or long: rising and falling factors in pairs
    uint16_t bands_long[52], bands_short[16];
    uint8_t count_long, count_short, tns_long, tns_short;
    uint16_t fast[12][1 << FAST];       // Length << 12 | index into huffTabSpec. 11: scale factors
    book_t slow[12];
    ics_t ics[2];
    uint8_t ms_mode, ms[8 * BANDS];
    uint32_t packet, seed, seeds[8 * BANDS];
    unsigned channels, output;          // In the stream so far, and after the mix
    uint8_t speaker[CHANNELS];          // Bit in a WAVE mask
    int32_t gain[2][CHANNELS];          // Q30, of the mix
    struct { uint8_t kind, tag, first; } program[CHANNELS];
    unsigned programs;                  // Elements, if the stream describes them
    channel_t *channel[CHANNELS];
    int32_t *time[CHANNELS];            // Behind QMF_PAST samples of history
    bool wide, stereo, settled;         // SBR and parametric stereo are in use, for good
    unsigned elements;
    uint8_t first[CHANNELS], count[CHANNELS];       // Channels of each element
    sbr_t *sbr[CHANNELS];
    sbr_tools_t *tools;
    synthesis_t *synthesis;
    cpx_t (*bank)[SBR_SLOTS][64];       // The mix of more than two channels
    int32_t spectrum[2][1024], block[1024];
    int32_t *quick;                     // In place of block, without cache misses
    int32_t *made_windows;
};

static int rate_index(int rate)
{
    // The limits of the standard for other rates
    static const uint32_t least[11] = {92017, 75132, 55426, 46009, 37566, 27713, 23004, 18783, 13856, 11502, 9391};
    int i = 0;
    while (i < 11 && (uint32_t)rate < least[i]) i++;
    return i;
}

// --- Tables ------------------------------------------------------------------

static void make_book(uint16_t *fast, book_t *slow, const HuffInfo *h)
{
    unsigned code = 0, map = h->offset, count = 0;
    memset(fast, 0, 2 << FAST);
    for (unsigned n = 1; n <= FAST; n++)
    {
        code = (code + count) << 1;
        map += count;
        count = h->count[n - 1];
        for (unsigned i = 0; i < count; i++)
        {
            unsigned lo = (code + i) << (FAST - n), hi = (code + i + 1) << (FAST - n);
            for (; lo < hi && lo < 1u << FAST; lo++) fast[lo] = n << 12 | (map + i);
        }
    }
    slow->start = code;
    slow->map = map;
    slow->count = count;
}

// Index of the symbol at the top of w. Adds its length to *at.
static __attribute__((noinline)) unsigned long_symbol(const book_t *b, const HuffInfo *h, uint32_t w, uint32_t *at)
{
    unsigned start = b->start, map = b->map, count = b->count;
    for (unsigned n = FAST; n < 19; n++)
    {
        start = (start + count) << 1;
        map += count;
        count = h->count[n];
        unsigned t = (w >> (31 - n)) - start;
        if (t < count)
        {
            *at += n + 1;
            return map + t;
        }
    }
    *at += 19;
    return h->offset;
}

static inline unsigned symbol(const aac_t *a, unsigned book, const HuffInfo *h, uint32_t w, uint32_t *at)
{
    unsigned e = a->fast[book][w >> (32 - FAST)];
    if (__builtin_expect(!e, 0)) return long_symbol(&a->slow[book], h, w, at);
    *at += e >> 12;
    return e & 0xfff;
}

// A 960 or 120 point window for frames of that size, in the pair order of the others.
static void make_window(int32_t *w, unsigned n, bool kaiser)
{
    if (!kaiser)
    {
        uint32_t turn = 0xffffffffu / (4 * n);          // A quarter circle over n
        for (unsigned i = 0; i < n / 2; i++, w += 2) sincos31(turn * i + turn / 2, &w[0], &w[1]);
        return;
    }
    // The root of the running sum of a Kaiser window, alpha 4 or 6
    float alpha = (n > 512 ? 4 : 6) * 3.14159265f, sum = 0, *part = malloc((n + 1) * sizeof(float));
    if (!part) return;
    for (unsigned i = 0; i <= n; i++)
    {
        float x = 2.0f * i / n - 1, y = alpha * alpha * (1 - x * x) / 4, term = 1, value = 1;
        for (int k = 1; k < 40 && term > value * 1e-8f; k++) term *= y / (k * k), value += term;
        part[i] = sum += value;
    }
    for (unsigned i = 0; i < n / 2; i++)
        for (unsigned side = 0; side < 2; side++)
        {
            float x = part[side ? n - 1 - i : i] / sum * 0.99999994f;
            uint32_t v = (uint32_t)(x * 4294967296.0f), root = 0;
            for (uint32_t bit = 0x80000000u; bit; bit >>= 1)
                if ((uint64_t)(root | bit) * (root | bit) >> 32 < v) root |= bit;
            *w++ = root >> 1;
        }
    free(part);
}

static bool make_tables(aac_t *a)
{
    unsigned i = a->rate_index, n = a->frame;
    for (unsigned k = 0; k < 11; k++) make_book(a->fast[k], &a->slow[k], &huffTabSpecInfo[k]);
    make_book(a->fast[11], &a->slow[11], &huffTabScaleFactInfo);
    const short *from = sfBandTabLong + sfBandTabLongOffset[i];
    for (unsigned k = 0; ; k++)
    {
        a->bands_long[k] = from[k] < (int)n ? from[k] : n;
        a->count_long = k;
        if (from[k] >= (int)n) break;
    }
    from = sfBandTabShort + sfBandTabShortOffset[i];
    for (unsigned k = 0; ; k++)
    {
        a->bands_short[k] = from[k] < (int)n / 8 ? from[k] : n / 8;
        a->count_short = k;
        if (from[k] >= (int)n / 8) break;
    }
    a->tns_long = tnsMaxBandsLong[tnsMaxBandsLongOffset[AAC_PROFILE_LC] + i];
    a->tns_short = tnsMaxBandsShort[tnsMaxBandsShortOffset[AAC_PROFILE_LC] + i];
    if (!(a->longer = imdct_open(2 * n)) || !(a->shorter = imdct_open(n / 4))) return false;
    if (n == 1024)
    {
        a->window[0][0] = (const int32_t *)sinWindow;
        a->window[0][1] = (const int32_t *)sinWindow + 128;
        a->window[1][0] = (const int32_t *)kbdWindow;
        a->window[1][1] = (const int32_t *)kbdWindow + 128;
        return true;
    }
    int32_t *w = a->made_windows = calloc(2 * (n + n / 8), sizeof(int32_t));
    if (!w) return false;
    for (unsigned k = 0; k < 2; k++)
        for (unsigned l = 0; l < 2; l++)
        {
            a->window[k][l] = w;
            make_window(w, l ? n : n / 8, k);
            w += l ? n : n / 8;
        }
    return true;
}

// --- Side information ----------------------------------------------------------

static bool read_info(aac_t *a, bits_t *b, ics_t *s)
{
    bits_get(b, 1);
    s->sequence = bits_get(b, 2);
    s->shape = bits_get(b, 1);
    s->windows = s->groups = s->length[0] = 1;
    if (s->sequence != EIGHT_SHORT)
    {
        s->max_sfb = bits_get(b, 6);
        if (bits_get(b, 1)) return false;               // Prediction of the Main and LTP profiles
        return s->max_sfb <= a->count_long;
    }
    s->max_sfb = bits_get(b, 4);
    s->windows = 8;
    unsigned grouping = bits_get(b, 7);
    for (int i = 6; i >= 0; i--)
        if (grouping >> i & 1) s->length[s->groups - 1]++;
        else s->length[s->groups++] = 1;
    return s->max_sfb <= a->count_short;
}

static bool read_sections(bits_t *b, ics_t *s)
{
    unsigned width = s->windows > 1 ? 3 : 5, all = (1 << width) - 1;
    for (unsigned g = 0; g < s->groups; g++)
        for (unsigned k = 0; k < s->max_sfb; )
        {
            unsigned book = bits_get(b, 4), length = 0, more;
            if (book == 12 || b->at >= b->end) return false;
            do length += more = bits_get(b, width); while (more == all && length <= s->max_sfb);
            if (k + length > s->max_sfb) return false;
            while (length--) s->book[g * BANDS + k++] = book;
        }
    return true;
}

static bool read_factors(aac_t *a, bits_t *b, ics_t *s, int gain)
{
    int position = 0, noise = gain - 90;
    bool first = true;
    for (unsigned g = 0; g < s->groups; g++)
        for (unsigned k = g * BANDS, end = k + s->max_sfb; k < end; k++)
        {
            unsigned book = s->book[k];
            s->factor[k] = 0;
            if (!book) continue;
            if (book == NOISE && first)
            {
                first = false;
                s->factor[k] = noise += (int)bits_get(b, 9) - 256;
                continue;
            }
            if (b->at >= b->end) return false;
            int step = huffTabScaleFact[symbol(a, 11, &huffTabScaleFactInfo, bits_peek(b), &b->at)];
            int v = book == NOISE ? noise += step : book >= INTENSITY_NEGATIVE ? position += step : (gain += step);
            if (book < NOISE && (v < 0 || v > 255)) return false;
            s->factor[k] = v < -400 ? -400 : v > 400 ? 400 : v;
        }
    return true;
}

typedef struct { uint8_t count, start, offset[4], add[4]; } pulse_t;

static bool read_tns(aac_t *a, bits_t *b, ics_t *s)
{
    bool brief = s->windows > 1;
    for (unsigned w = 0; w < s->windows; w++)
    {
        unsigned n = s->filters[w] = bits_get(b, brief ? 1 : 2);
        unsigned wide = n ? bits_get(b, 1) + 3 : 0;
        for (unsigned f = 0; f < n; f++)
        {
            tns_t *t = &s->tns[w][f];
            t->length = bits_get(b, brief ? 4 : 6);
            t->order = bits_get(b, brief ? 3 : 5);
            if (t->order > (brief ? 7 : 12)) return false;
            if (!t->order) continue;
            t->down = bits_get(b, 1);
            t->bits = wide;
            unsigned take = wide - bits_get(b, 1);
            for (unsigned i = 0; i < t->order; i++) t->coef[i] = bits_signed(b, take);
        }
    }
    return true;
}

// --- Spectrum ------------------------------------------------------------------

static inline int32_t *put(int32_t *x, unsigned magnitude, uint32_t *w)
{
    // The sign bit follows only values that are not zero.
    if (magnitude)
    {
        int32_t sign = (int32_t)*w >> 31;
        *w <<= 1;
        *x = ((int32_t)magnitude ^ sign) - sign;
    }
    else *x = 0;
    return x + 1;
}

// n quantized values of one codebook. at: the read position.
static uint32_t read_values(const aac_t *a, bits_t *b, unsigned book, int32_t *x, unsigned n)
{
    const HuffInfo *h = &huffTabSpecInfo[book - 1];
    bits_t r = *b;
    book--;
    for (int32_t *stop = x + n; x < stop && r.at < r.end; )
    {
        uint32_t w = bits_peek(&r), at = r.at;
        int v = huffTabSpec[symbol(a, book, h, w, &at)];
        w <<= at - r.at;
        if (book < 2)
        {
            x[0] = (int32_t)((uint32_t)v << 20) >> 29;
            x[1] = (int32_t)((uint32_t)v << 23) >> 29;
            x[2] = (int32_t)((uint32_t)v << 26) >> 29;
            x[3] = (int32_t)((uint32_t)v << 29) >> 29;
            x += 4;
        }
        else if (book < 4)
        {
            at += v >> 12 & 7;
            x = put(x, v >> 9 & 7, &w);
            x = put(x, v >> 6 & 7, &w);
            x = put(x, v >> 3 & 7, &w);
            x = put(x, v & 7, &w);
        }
        else if (book < 6)
        {
            x[0] = (int32_t)((uint32_t)v << 22) >> 27;
            x[1] = (int32_t)((uint32_t)v << 27) >> 27;
            x += 2;
        }
        else if (book < 10)
        {
            at += v >> 10 & 3;
            x = put(x, v >> 5 & 31, &w);
            x = put(x, v & 31, &w);
        }
        else
        {
            unsigned y = v >> 6 & 63, z = v & 63;
            at += v >> 12 & 3;
            put(x, y, &w);
            put(x + 1, z, &w);
            for (unsigned i = 0; i < 2; i++, x++)
                if ((i ? z : y) == 16)
                {
                    r.at = at;
                    w = bits_peek(&r);
                    unsigned ones = __builtin_clz(~w | 0x00800000u);        // At most 8 are allowed
                    at += 2 * ones + 5;
                    unsigned m = (w << ones | 0x80000000u) >> (27 - ones);
                    *x = *x < 0 ? -(int32_t)m : (int32_t)m;
                }
        }
        r.at = at;
    }
    b->at = r.at;
    return r.at <= r.end;
}

static const int32_t quarter[4] = {0x40000000, 0x4c1bf829, 0x5a82799a, 0x6ba27e65};        // 2^(k/4), Q30

static __attribute__((noinline)) int32_t scaled(int32_t v, int shift)
{
    if (shift > 30) return 0;
    if (shift > 1) return (v + (1 << (shift - 1))) >> shift;
    return shift < -28 || v > MOST >> (1 - shift) ? MOST : v << (1 - shift) >> 1;
}

// Quantized values to q^(4/3) * 2^(factor/4 - 25 + up). up: 1, or 4 for short blocks.
static void dequantize(const aac_t *a, int32_t *x, unsigned n, int factor, int up)
{
    int32_t g = a->power[factor & 3];
    int shift = 21 - ((factor - 100) >> 2) - up;
    bool simple = shift > 1 && shift < 31;
    int32_t half = simple ? 1 << (shift - 1) : 0;
    for (int32_t *end = x + n; x < end; x++)
    {
        int32_t q = *x, m = q < 0 ? -q : q, v;
        if (!q) continue;
        if (__builtin_expect(m < 64 && simple, 1))
            v = ((int32_t)((int64_t)aac_pow43_fine[m] * g >> 32) + half) >> shift;
        else if (m < 64) v = scaled((int32_t)((int64_t)aac_pow43_fine[m] * g >> 32), shift);
        else
        {
            int down = shift - 6;
            if (m > 1024)
            {
                const int32_t *t = aac_pow43 + (m >> 3);
                v = t[0] + (t[1] - t[0]) / 8 * (m & 7);
                down -= 4;
            }
            else v = aac_pow43[m];
            v = scaled((int32_t)((int64_t)v * g >> 32), down);
        }
        *x = q < 0 ? -v : v;
    }
}

static inline uint32_t next_random(uint32_t v) { return v * 1664525 + 1013904223; }

static uint32_t root64(uint64_t v)
{
    uint64_t r = 0;
    for (uint64_t bit = 1ull << 62; bit; bit >>= 2)
        if (v >= r + bit) v -= r + bit, r = (r >> 1) + bit;
        else r >>= 1;
    return r;
}

// Noise with an energy of 2^(factor/2)
static uint32_t make_noise(const aac_t *a, int32_t *x, unsigned n, int factor, int up, uint32_t seed)
{
    uint64_t energy = 0;
    for (unsigned i = 0; i < n; i++)
    {
        seed = next_random(seed);
        x[i] = (int32_t)seed >> 8;
        energy += (int64_t)x[i] * x[i];
    }
    uint32_t root = root64(energy);
    // x * 2^e * power / root, with power / root in 31 bits
    int e = (factor >> 2) + up;
    if (root < 2) root = 2;
    unsigned zeros = __builtin_clz(root);
    int32_t g = (int32_t)(((uint64_t)a->power[factor & 3] << 32) / ((uint64_t)root << zeros) >> 1);
    for (unsigned i = 0; i < n; i++)
    {
        int32_t v = (int32_t)((int64_t)(x[i] << 7) * g >> 32);
        x[i] = v < 0 ? -scaled(-v, 36 - (int)zeros - e) : scaled(v, 36 - (int)zeros - e);
    }
    return seed;
}

static bool read_channel(aac_t *a, bits_t *b, ics_t *s, bool common, int32_t *x)
{
    int gain = bits_get(b, 8);
    if (!common && !read_info(a, b, s)) return false;
    if (!read_sections(b, s) || !read_factors(a, b, s, gain)) return false;
    pulse_t pulse = {0};
    if (bits_get(b, 1))
    {
        if (s->windows > 1) return false;
        pulse.count = bits_get(b, 2) + 1;
        pulse.start = bits_get(b, 6);
        if (pulse.start >= a->count_long) return false;
        for (unsigned i = 0; i < pulse.count; i++)
        {
            pulse.offset[i] = bits_get(b, 5);
            pulse.add[i] = bits_get(b, 4);
        }
    }
    memset(s->filters, 0, sizeof(s->filters));
    if (bits_get(b, 1) && !read_tns(a, b, s)) return false;
    if (bits_get(b, 1)) return false;                   // Gain control of the SSR profile
    memset(x, 0, sizeof(a->spectrum[0]));
    const uint16_t *bands = s->windows > 1 ? a->bands_short : a->bands_long;
    unsigned size = a->frame / 8;
    int32_t *group = x;
    for (unsigned g = 0; g < s->groups; group += s->length[g++] * size)
        for (unsigned k = 0; k < s->max_sfb; k++)
        {
            unsigned book = s->book[g * BANDS + k], lo = bands[k], n = bands[k + 1] - lo;
            if (!book || book > 11) continue;
            for (unsigned w = 0; w < s->length[g]; w++)
                if (!read_values(a, b, book, group + w * size + lo, n)) return false;
        }
    unsigned at = pulse.count ? bands[pulse.start] : 0;
    for (unsigned i = 0; i < pulse.count; i++)
    {
        at += pulse.offset[i];
        if (at >= a->frame) return false;
        x[at] += x[at] > 0 ? pulse.add[i] : -pulse.add[i];
    }
    group = x;
    int up = s->windows > 1 ? 4 : 1;
    for (unsigned g = 0; g < s->groups; group += s->length[g++] * size)
        for (unsigned k = 0; k < s->max_sfb; k++)
        {
            unsigned book = s->book[g * BANDS + k], lo = bands[k], n = bands[k + 1] - lo;
            if (!book || book > 11) continue;
            for (unsigned w = 0; w < s->length[g]; w++)
                dequantize(a, group + w * size + lo, n, s->factor[g * BANDS + k], up);
        }
    return true;
}

static void fill_noise(aac_t *a, ics_t *s, int32_t *x, bool right, bool pair)
{
    const uint16_t *bands = s->windows > 1 ? a->bands_short : a->bands_long;
    unsigned size = a->frame / 8;
    int up = s->windows > 1 ? 4 : 1;
    for (unsigned g = 0; g < s->groups; x += s->length[g++] * size)
        for (unsigned k = 0; k < s->max_sfb; k++)
        {
            unsigned i = g * BANDS + k;
            if (s->book[i] != NOISE) continue;
            // The same noise on both sides when the band is marked as joint
            bool same = right && pair && a->ms[i] && a->ics[0].book[i] == NOISE;
            uint32_t seed = same ? a->seeds[i] : a->seed;
            if (!right) a->seeds[i] = seed;
            for (unsigned w = 0; w < s->length[g]; w++)
                seed = make_noise(a, x + w * size + bands[k], bands[k + 1] - bands[k], s->factor[i], up, seed);
            if (!same) a->seed = seed;
        }
}

static void join_stereo(aac_t *a)
{
    const ics_t *s = &a->ics[1];
    const uint16_t *bands = s->windows > 1 ? a->bands_short : a->bands_long;
    unsigned size = a->frame / 8, base = 0;
    for (unsigned g = 0; g < s->groups; base += s->length[g++] * size)
        for (unsigned k = 0; k < s->max_sfb; k++)
        {
            unsigned i = g * BANDS + k, book = s->book[i], n = bands[k + 1] - bands[k];
            if (book < INTENSITY_NEGATIVE && (!a->ms[i] || book == NOISE || a->ics[0].book[i] >= NOISE)) continue;
            int shift = 0;
            int32_t gain = 0;
            if (book >= INTENSITY_NEGATIVE)
            {
                // 2^(-factor/4)
                gain = quarter[-s->factor[i] & 3];
                shift = (-s->factor[i] >> 2) + 2;
                if ((book == INTENSITY_NEGATIVE) != (a->ms_mode == 1 && a->ms[i])) gain = -gain;
            }
            for (unsigned w = 0; w < s->length[g]; w++)
            {
                int32_t *l = a->spectrum[0] + base + w * size + bands[k], *r = a->spectrum[1] + (l - a->spectrum[0]);
                if (gain && shift <= 0)
                    for (unsigned j = 0; j < n; j++) r[j] = shift > -31 ? (int32_t)((int64_t)l[j] * gain >> 32) >> -shift : 0;
                else if (gain)
                    for (unsigned j = 0; j < n; j++) r[j] = (uint32_t)((int64_t)l[j] * gain >> 32) << (shift < 12 ? shift : 12);
                else
                    for (unsigned j = 0; j < n; j++)
                    {
                        int32_t m = l[j], d = r[j];
                        l[j] = m + d;
                        r[j] = m - d;
                    }
            }
        }
}

// --- Temporal noise shaping ------------------------------------------------------

// Prediction factors from reflection coefficients. Returns their fraction bits.
static int predictor(const tns_t *t, int32_t *a)
{
    int32_t k[20];
    for (unsigned i = 0; i < t->order; i++)
    {
        // sin(c * pi / (2^bits -+ 1))
        int c = t->coef[i];
        unsigned parts = (1u << t->bits) + (c < 0 ? 1 : -1);
        int32_t cosine;
        sincos31((uint32_t)(((int64_t)c << 31) / (int)parts), &k[i], &cosine);
    }
    for (int bits = 28; ; bits -= 4)
    {
        int64_t top = 0;
        for (int m = 0; m < t->order; m++)
        {
            for (int i = 0, j = m - 1; i <= j; i++, j--)
            {
                int64_t x = a[i] + ((int64_t)a[j] * k[m] >> 31), y = a[j] + ((int64_t)a[i] * k[m] >> 31);
                a[i] = x;
                a[j] = y;
                top |= (x < 0 ? -x : x) | (y < 0 ? -y : y);
            }
            a[m] = k[m] >> (31 - bits);
        }
        if (top < 1 << 30 || bits == 16) return bits;
    }
}

static void shape_noise(aac_t *a, const ics_t *s, int32_t *x)
{
    bool brief = s->windows > 1;
    const uint16_t *bands = brief ? a->bands_short : a->bands_long;
    unsigned limit = brief ? a->tns_short : a->tns_long;
    if (limit > s->max_sfb) limit = s->max_sfb;
    for (unsigned w = 0; w < s->windows; w++, x += a->frame / 8)
        for (unsigned f = 0, top = brief ? a->count_short : a->count_long; f < s->filters[w]; f++)
        {
            const tns_t *t = &s->tns[w][f];
            unsigned bottom = top > t->length ? top - t->length : 0;
            unsigned lo = bands[bottom < limit ? bottom : limit], hi = bands[top < limit ? top : limit];
            top = bottom;
            if (!t->order || lo >= hi) continue;
            int32_t c[20];
            int bits = predictor(t, c), step = t->down ? -1 : 1;
            int32_t *y = x + (t->down ? hi - 1 : lo);
            for (unsigned n = 0; n < hi - lo; n++, y += step)
            {
                int64_t sum = (int64_t)1 << (bits - 1);
                unsigned order = n < t->order ? n : t->order;
                const int32_t *p = y;
                for (unsigned i = 0; i < order; i++) sum -= (int64_t)c[i] * *(p -= step);
                *y += (int32_t)(sum >> bits);
            }
        }
}

// --- Filter bank -------------------------------------------------------------------

// Joins a, the saved half of a block, with b, the start of the next one. 2n samples.
static void overlap(int32_t *out, const int32_t *a, const int32_t *b, const int32_t *w, unsigned n)
{
    int32_t *end = out + 2 * n;
    b += n;
    for (; n; n--, w += 2)
    {
        int32_t p = *a++, q = *--b, rise = w[0], fall = w[1];
        *out++ = (uint32_t)(((int64_t)p * fall - (int64_t)q * rise) >> 32) << 1;
        *--end = (uint32_t)(((int64_t)p * rise + (int64_t)q * fall) >> 32) << 1;
    }
}

static inline int32_t clip(int32_t v)
{
    enum { UP = 31 - LEVEL };
    if (__builtin_expect((uint32_t)(v + (1 << LEVEL)) >> (LEVEL + 1), 0)) return v < 0 ? INT32_MIN : INT32_MAX;
    return (uint32_t)v << UP;
}

static inline int32_t clip64(int64_t v)
{
    enum { UP = 32 - LEVEL };
    int32_t hi = v >> 32;
    if (__builtin_expect(hi >> (31 - UP) != hi >> 31, 0)) return hi >> 31 ^ INT32_MAX;
    return (uint32_t)hi << UP | (uint32_t)v >> (32 - UP);
}

// The same for long blocks, as finished samples of one channel
static void overlap_out(int32_t *out, unsigned stride, const int32_t *a, const int32_t *b, const int32_t *w, unsigned n)
{
    int32_t *end = out + 2 * n * stride;
    b += n;
    for (; n; n--, w += 2, out += stride)
    {
        int32_t p = *a++, q = *--b, rise = w[0], fall = w[1];
        *out = clip64((int64_t)p * fall - (int64_t)q * rise);
        *(end -= stride) = clip64((int64_t)p * rise + (int64_t)q * fall);
    }
}

// Without a stride the samples stay as they are.
static void filter_bank(aac_t *a, const ics_t *s, int32_t *x, channel_t *c, int32_t *time, int32_t *out, unsigned stride)
{
    unsigned n = a->frame, half = n / 2, part = n / 8, flat = half - part / 2;
    int32_t *y = a->quick ? a->quick : a->block, *old = c->overlap;
    const int32_t *slope = a->window[c->shape][0], *now = a->window[s->shape][0];
    if (s->sequence == EIGHT_SHORT)
        for (unsigned w = 0; w < 8; w++) imdct(a->shorter, x + w * part, y + w * part);
    else imdct(a->longer, x, y);
    bool was_long = c->sequence == ONLY_LONG || c->sequence == LONG_STOP;
    if (was_long && s->sequence <= LONG_START)
    {
        if (stride) overlap_out(out, stride, old, y, a->window[c->shape][1], half);
        else overlap(time, old, y, a->window[c->shape][1], half);
    }
    else
    {
        int32_t *done = out;
        out = time;
        memcpy(out, old, flat * 4);
        if (s->sequence == EIGHT_SHORT)
        {
            overlap(out + flat, old + flat, y, slope, part / 2);
            for (unsigned w = 0; w < 3; w++)
                overlap(out + flat + (w + 1) * part, y + w * part + part / 2, y + (w + 1) * part, now, part / 2);
            // The fifth short window lies across the border.
            int32_t *split = x;
            overlap(split, y + 3 * part + part / 2, y + 4 * part, now, part / 2);
            memcpy(out + flat + 4 * part, split, part / 2 * 4);
        }
        else
        {
            overlap(out + flat, old + flat, y, slope, part / 2);
            memcpy(out + flat + part, y + part / 2, flat * 4);
        }
        if (stride) for (unsigned i = 0; i < n; i++) done[i * stride] = clip(time[i]);
    }
    if (s->sequence == EIGHT_SHORT)
    {
        memcpy(old, x + part / 2, part / 2 * 4);
        for (unsigned w = 4; w < 7; w++)
            overlap(old + part / 2 + (w - 4) * part, y + w * part + part / 2, y + (w + 1) * part, now, part / 2);
        memcpy(old + flat, y + 7 * part + part / 2, part / 2 * 4);
    }
    else memcpy(old, y + half, half * 4);
    c->shape = s->shape;
    c->sequence = s->sequence;
}

// --- Elements ------------------------------------------------------------------------

static bool more_channels(aac_t *a, unsigned count)
{
    for (; a->channels < count; a->channels++)
    {
        unsigned i = a->channels;
        if (i >= CHANNELS || !(a->channel[i] = calloc(1, sizeof(channel_t))) ||
            !(a->time[i] = calloc(QMF_PAST + 1024, sizeof(int32_t)))) return false;
    }
    return true;
}

static bool read_element(aac_t *a, bits_t *b, unsigned kind, unsigned first, int32_t *out)
{
    unsigned n = kind == CPE ? 2 : 1;
    ics_t *s = a->ics;
    bool common = false;
    if (kind == CCE) return false;
    a->ms_mode = 0;
    memset(a->ms, 0, sizeof(a->ms));
    if (n == 2 && (common = bits_get(b, 1)))
    {
        if (!read_info(a, b, s)) return false;
        // Copy the block layout only, the rest follows for each channel.
        memcpy(&s[1], &s[0], __builtin_offsetof(ics_t, book));
        a->ms_mode = bits_get(b, 2);
        if (a->ms_mode == 3) return false;
        for (unsigned g = 0; g < s->groups && a->ms_mode; g++)
            for (unsigned k = 0; k < s->max_sfb; k++) a->ms[g * BANDS + k] = a->ms_mode == 2 ? 1 : bits_get(b, 1);
    }
    for (unsigned i = 0; i < n; i++) if (!read_channel(a, b, &s[i], common, a->spectrum[i])) return false;
    if (!more_channels(a, first + n)) return false;
    for (unsigned i = 0; i < n; i++) fill_noise(a, &s[i], a->spectrum[i], i, common);
    if (common) join_stereo(a);
    // Nothing follows the filter bank with one or two channels.
    unsigned stride = a->settled && !a->wide && a->output == a->channels ? a->channels : 0;
    for (unsigned i = 0; i < n; i++)
    {
        shape_noise(a, &s[i], a->spectrum[i]);
        filter_bank(a, &s[i], a->spectrum[i], a->channel[first + i], a->time[first + i] + QMF_PAST, out + first + i, stride);
    }
    return true;
}

// The usual speakers for a number of channels: centre, front, side, back, LFE
static const uint8_t usual[CHANNELS + 1][CHANNELS] = {{0}, {2}, {0, 1}, {2, 0, 1}, {2, 0, 1, 8}, {2, 0, 1, 4, 5}, {2, 0, 1, 4, 5, 3},
                                                      {2, 0, 1, 4, 5, 8, 3}, {2, 0, 1, 9, 10, 4, 5, 3}};

static bool read_program(aac_t *a, bits_t *b)
{
    bits_get(b, 6);
    unsigned count[4], used = 0, channels = 0, n = 0;
    for (unsigned i = 0; i < 3; i++) count[i] = bits_get(b, 4);
    count[3] = bits_get(b, 2);
    unsigned data = bits_get(b, 3), coupled = bits_get(b, 4);
    for (int i = 0; i < 2; i++) if (bits_get(b, 1)) bits_get(b, 4);
    if (bits_get(b, 1)) bits_get(b, 3);
    uint8_t speaker[CHANNELS];
    bool good = true;
    unsigned singles = 0, pairs = 0;
    for (unsigned zone = 0; zone < 4; zone++)
        for (unsigned i = 0; i < count[zone]; i++)
        {
            bool pair = zone < 3 && bits_get(b, 1);
            unsigned tag = bits_get(b, 4);
            if (n == CHANNELS || channels + pair >= CHANNELS) { good = false; continue; }
            if (!zone) pair ? pairs++ : singles++;
            a->program[n].kind = zone == 3 ? LFE : pair ? CPE : SCE;
            a->program[n].tag = tag;
            a->program[n++].first = channels;
            unsigned want = zone == 3 ? 3 : pair ? (zone == 0 ? 0 : zone == 1 ? 9 : 4) : zone == 0 ? 2 : 8;
            for (unsigned side = 0; side <= pair; side++, want++)
            {
                while (used >> want & 1 || want > 10) want = want > 10 ? 0 : want + 1;
                used |= 1u << want;
                speaker[channels++] = want;
            }
        }
    b->at += data * 4 + coupled * 5;
    b->at = (b->at + 7) & ~7u;
    b->at += 8 * bits_get(b, 8);
    a->programs = 0;
    if (!good || !channels) return false;
    // Two pairs in front: the first is the inner one. Two lone channels: left and right.
    if (pairs == 2 && channels >= 4)
        for (unsigned i = 0, seen = 0; i < n && seen < 2; i++)
            if (a->program[i].kind == CPE)
            {
                unsigned k = a->program[i].first, want = seen++ ? 0 : 6;
                speaker[k] = want;
                speaker[k + 1] = want + 1;
            }
    if (channels == 2) speaker[0] = 0, speaker[1] = 1;
    memcpy(a->speaker, speaker, channels);
    a->programs = n;
    return true;
}

static void set_mix(aac_t *a)
{
    unsigned n = a->channels, mask = 0;
    mix_t m;
    if (!a->programs) memcpy(a->speaker, usual[n], CHANNELS);
    for (unsigned c = 0; c < n; c++) mask |= 1u << a->speaker[c];
    mix_setup(&m, n, mask);
    for (unsigned side = 0; side < 2; side++)
        for (unsigned c = 0; c < n; c++)
            a->gain[side][c] = m.gain[side][__builtin_popcount(mask & ((1u << a->speaker[c]) - 1))];
}

static unsigned read_object(bits_t *b)
{
    unsigned v = bits_get(b, 5);
    return v == 31 ? 32 + bits_get(b, 6) : v;
}

static int read_rate(bits_t *b)
{
    static const int rates[13] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    unsigned v = bits_get(b, 4);
    return v < 13 ? rates[v] : v == 15 ? (int)bits_get(b, 24) : 0;
}

static bits_t open_bits(uint32_t *w, const uint8_t *p, uint32_t bytes, uint32_t room)
{
    if (bytes > room - 8) bytes = room - 8;
    memset(w, 0, room);
    memcpy(w, p, bytes);
    for (uint32_t i = 0; i < room / 4; i++) w[i] = __builtin_bswap32(w[i]);
    return (bits_t){w, 0, bytes * 8};
}

bool aac_config(const uint8_t *p, uint32_t bytes, aac_config_t *c)
{
    uint32_t w[24];
    bits_t b = open_bits(w, p, bytes, sizeof(w));
    memset(c, 0, sizeof(*c));
    c->object = read_object(&b);
    c->rate = read_rate(&b);
    c->channels = bits_get(&b, 4);
    if (c->object == 5 || c->object == 29)
    {
        c->sbr = true;
        c->ps = c->object == 29;
        read_rate(&b);
        c->object = read_object(&b);
    }
    if (b.at >= b.end || !c->rate) return false;
    if (c->object > 4 && c->object != 6 && c->object != 7) return true;
    c->frame960 = bits_get(&b, 1);
    if (bits_get(&b, 1)) bits_get(&b, 14);
    bits_get(&b, 1);
    if (!c->channels)
    {
        if (b.at >= b.end) return false;
        c->source = p;
        c->bytes = bytes;
        c->program = b.at;
        aac_t *a = calloc(1, sizeof(*a));       // To get behind it
        if (!a) return false;
        bits_get(&b, 4);
        read_program(a, &b);
        free(a);
    }
    // Announced behind the rest, for decoders that know nothing of it
    if (!c->sbr && b.at + 16 <= b.end && bits_get(&b, 11) == 0x2b7 && read_object(&b) == 5 && bits_get(&b, 1))
    {
        c->sbr = true;
        read_rate(&b);
        c->ps = b.at + 12 <= b.end && bits_get(&b, 11) == 0x548 && bits_get(&b, 1);
    }
    return true;
}

aac_t *aac_open(const aac_config_t *c, const char **error)
{
    *error = "Out of memory";
    if (c->object != 2)
    {
        *error = c->object == 1 ? "AAC Main is not supported" : c->object == 3 ? "AAC SSR is not supported" :
                 c->object == 4 ? "AAC LTP is not supported" : "This kind of AAC is not supported";
        return NULL;
    }
    if (c->rate < 7000 || c->rate > 96000 || c->channels > 14)
    {
        *error = "Damaged AAC header";
        return NULL;
    }
    aac_t *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->config = *c;
    a->frame = c->frame960 ? 960 : 1024;
    a->rate_index = rate_index(c->rate);
    a->seed = 0x1f2e3d4c;
    for (unsigned i = 0; i < 4; i++) a->power[i] = (int64_t)quarter[i] * 1024 / a->frame;
    if (c->program && c->source)
    {
        uint32_t w[24];
        bits_t b = open_bits(w, c->source, c->bytes, sizeof(w));
        b.at = c->program + 4;
        read_program(a, &b);
    }
    a->wide = c->sbr && c->rate <= 48000;
    if (make_tables(a)) return a;
    aac_close(a);
    return NULL;
}

void aac_close(aac_t *a)
{
    if (!a) return;
    fast_give(a->quick);
    for (unsigned i = 0; i < CHANNELS; i++) free(a->channel[i]), free(a->time[i]), sbr_close(a->sbr[i]);
    free(a->tools);
    free(a->synthesis);
    free(a->bank);
    free(a->longer);
    free(a->shorter);
    free(a->made_windows);
    free(a);
}

void aac_restart(aac_t *a, uint32_t packet)
{
    a->settled = true;
    a->packet = packet;
    for (unsigned i = 0; i < a->channels; i++)
    {
        memset(a->channel[i], 0, sizeof(channel_t));
        memset(a->time[i], 0, QMF_PAST * sizeof(int32_t));
        if (a->sbr[i]) sbr_restart(a->sbr[i]);
    }
    for (unsigned side = 0; side < 2 && a->synthesis; side++)
    {
        a->synthesis->at[side] = 0;
        memset(a->synthesis->rows[side], 0, QMF_ROWS * QMF_WIDTH * sizeof(cpx_t));
    }
}

unsigned aac_channels(const aac_t *a) { return a->stereo ? 2 : a->output ? a->output : 1; }
unsigned aac_frames(const aac_t *a) { return a->frame << a->wide; }
const char *aac_name(const aac_t *a) { return a->stereo && a->sbr[0] && sbr_paired(a->sbr[0]) ? "HE-AAC2" : a->wide ? "HE-AAC" : "AAC"; }

static void deliver(aac_t *a, unsigned channels, int32_t *out)
{
    if (a->settled && a->output == channels) return;        // The filter bank wrote it.
    unsigned n = a->frame;
    const int32_t *time[CHANNELS];
    for (unsigned i = 0; i < channels; i++) time[i] = a->time[i] + QMF_PAST;
    if (channels == 1) for (unsigned i = 0; i < n; i++) out[i] = clip(time[0][i]);
    else if (channels == 2)
        for (const int32_t *l = time[0], *r = time[1], *end = l + n; l < end; out += 2)
        {
            out[0] = clip(*l++);
            out[1] = clip(*r++);
        }
    else
        for (unsigned i = 0; i < n; i++, out += 2)
        {
            int64_t l = 1 << 29, r = 1 << 29;
            for (unsigned c = 0; c < channels; c++)
            {
                int32_t v = time[c][i];
                l += (int64_t)v * a->gain[0][c];
                r += (int64_t)v * a->gain[1][c];
            }
            out[0] = clip((int32_t)(l >> 30));
            out[1] = clip((int32_t)(r >> 30));
        }
}

// --- Spectral band replication ------------------------------------------------------------

static bool more_bands(aac_t *a, unsigned element)
{
    if (!a->tools && !(a->tools = sbr_tools_open())) return false;
    if (!a->synthesis && !(a->synthesis = calloc(1, sizeof(*a->synthesis)))) return false;
    if (a->sbr[element]) return true;
    return (a->sbr[element] = sbr_open(a->tools, 2 * a->config.rate, a->count[element], a->frame)) != NULL;
}

static void read_extension(aac_t *a, bits_t *b, unsigned bytes)
{
    bits_t part = *b;
    unsigned kind = bits_get(&part, 4);
    if ((kind != 13 && kind != 14) || !a->elements || (a->settled && !a->wide)) return;
    unsigned element = a->elements - 1;
    if (!more_bands(a, element)) return;
    if (part.end > b->at + 8 * bytes) part.end = b->at + 8 * bytes;
    a->wide = true;
    sbr_read(a->sbr[element], &part, kind == 14, !a->settled || a->stereo);
}

// Where the rows of this frame go
static cpx_t *new_rows(aac_t *a, unsigned side)
{
    return a->synthesis->rows[side] + (a->synthesis->at[side] + QMF_ROWS) * QMF_WIDTH;
}

static void synthesize(aac_t *a, unsigned side, unsigned slots, int32_t *out, unsigned stride)
{
    // The window has the scale for this level.
    _Static_assert(LEVEL == 26, "qmf_window");
    unsigned *at = &a->synthesis->at[side];
    cpx_t *rows = a->synthesis->rows[side];
    qmf_window(sbr_qmf(a->tools), rows + *at * QMF_WIDTH, slots, out, stride);
    *at += slots;
    if (*at + slots <= FRAMES * SBR_SLOTS) return;
    memcpy(rows, rows + *at * QMF_WIDTH, QMF_ROWS * QMF_WIDTH * sizeof(cpx_t));
    *at = 0;
}

static void add_bands(cpx_t *to, const cpx_t *band, int32_t gain)
{
    for (unsigned k = 0; k < 64; k++)
    {
        to[k].re += (int32_t)((int64_t)band[k].re * gain >> 30);
        to[k].im += (int32_t)((int64_t)band[k].im * gain >> 30);
    }
}

static bool deliver_wide(aac_t *a, unsigned channels, int32_t *out)
{
    if (!more_bands(a, 0)) return false;
    unsigned slots = a->frame / 32;
    const qmf_t *q = sbr_qmf(a->tools);
    cpx_t band[64];
    if (channels > 2)
    {
        if (!a->bank && !(a->bank = malloc(2 * sizeof(*a->bank)))) return false;
        memset(a->bank, 0, 2 * sizeof(*a->bank));
    }
    for (unsigned e = 0; e < a->elements; e++)
    {
        if (!more_bands(a, e)) return false;
        for (unsigned c = 0; c < a->count[e]; c++)
        {
            unsigned at = a->first[e] + c;
            if (channels > 2 && !a->gain[0][at] && !a->gain[1][at]) continue;
            sbr_prepare(a->sbr[e], c, a->time[at]);
            if (a->stereo && sbr_paired(a->sbr[e]))
            {
                cpx_t right[64], *rows = new_rows(a, 0), *second = new_rows(a, 1);
                for (unsigned i = 0; i < slots; i++)
                {
                    sbr_bands(a->sbr[e], c, i, band);
                    sbr_pair(a->sbr[e], i, band, right);
                    qmf_transform(q, band, rows + i * QMF_WIDTH);
                    qmf_transform(q, right, second + i * QMF_WIDTH);
                }
                sbr_advance(a->sbr[e], c);
                synthesize(a, 0, slots, out, 2);
                synthesize(a, 1, slots, out + 1, 2);
                return true;
            }
            cpx_t *rows = new_rows(a, at & 1);
            for (unsigned i = 0; i < slots; i++)
            {
                sbr_bands(a->sbr[e], c, i, band);
                if (channels <= 2) qmf_transform(q, band, rows + i * QMF_WIDTH);
                else for (unsigned side = 0; side < 2; side++)
                    if (a->gain[side][at]) add_bands(a->bank[side][i], band, a->gain[side][at]);
            }
            sbr_advance(a->sbr[e], c);
            if (channels <= 2) synthesize(a, at, slots, out + at, a->stereo ? 2 : channels);
            if (a->stereo)
            {
                // The right side goes on from here when its data come.
                a->synthesis->at[1] = 0;
                memcpy(a->synthesis->rows[1], a->synthesis->rows[0] + a->synthesis->at[0] * QMF_WIDTH,
                       QMF_ROWS * QMF_WIDTH * sizeof(cpx_t));
                for (unsigned i = 0; i < 2 * a->frame; i++) out[2 * i + 1] = out[2 * i];
            }
        }
    }
    for (unsigned side = 0; side < 2 && channels > 2; side++)
    {
        cpx_t *rows = new_rows(a, side);
        for (unsigned i = 0; i < slots; i++) qmf_transform(q, a->bank[side][i], rows + i * QMF_WIDTH);
        synthesize(a, side, slots, out + side, 2);
    }
    return true;
}

int aac_decode(aac_t *a, uint8_t *packet, uint32_t bytes, int32_t *out)
{
    memset(packet + bytes, 0, AAC_PAD);
    uint32_t *w = (uint32_t *)packet;
    for (uint32_t i = 0; i < (bytes + AAC_PAD) / 4; i++) w[i] = __builtin_bswap32(w[i]);
    bits_t b = {w, 0, bytes * 8};
#ifndef AAC_RUNNING_NOISE       // Tests compare with a decoder whose generator never stops.
    a->seed = 0x1f2e3d4c ^ a->packet++ * 0x9e3779b1;
#endif
    unsigned channels = 0;
    bool good = true;
    a->elements = 0;
    if (!a->quick && (a->quick = fast_take(FAST_BYTES)))
        imdct_move(a->longer, a->quick + a->frame, FAST_BYTES - a->frame * 4);
    while (good && b.at + 3 <= b.end)
    {
        unsigned kind = bits_get(&b, 3);
        if (kind == END) break;
        if (kind < DSE)
        {
            unsigned tag = bits_get(&b, 4), first = channels, i = 0;
            if (a->programs)
            {
                while (i < a->programs && (a->program[i].kind != kind || a->program[i].tag != tag)) i++;
                if (i < a->programs) first = a->program[i].first;
            }
            good = first + (kind == CPE) < CHANNELS && read_element(a, &b, kind, first, out) && b.at <= b.end &&
                   a->elements < CHANNELS;
            if (!good) break;
            a->first[a->elements] = first;
            a->count[a->elements++] = kind == CPE ? 2 : 1;
            channels += kind == CPE ? 2 : 1;
        }
        else if (kind == DSE)
        {
            bits_get(&b, 4);
            bool align = bits_get(&b, 1);
            unsigned n = bits_get(&b, 8);
            if (n == 255) n += bits_get(&b, 8);
            if (align) b.at = (b.at + 7) & ~7u;
            b.at += 8 * n;
        }
        else if (kind == PCE)
        {
            bits_get(&b, 4);
            read_program(a, &b);
        }
        else
        {
            unsigned n = bits_get(&b, 4);
            if (n == 15) n += bits_get(&b, 8) - 1;
            if (n) read_extension(a, &b, n);
            b.at += 8 * n;
        }
    }
    if (!channels) good = false;
    // One channel with SBR may bring parametric stereo at any time.
    if (good && !a->settled && channels == 1 && a->wide) a->stereo = true;
    if (good && !a->output)
    {
        a->output = channels > 1 ? 2 : 1;
        set_mix(a);
    }
    if (!good || channels != a->channels || (a->wide && !deliver_wide(a, channels, out)))
    {
        memset(out, 0, aac_frames(a) * aac_channels(a) * sizeof(int32_t));
        return -1;
    }
    if (!a->wide) deliver(a, channels, out);
    return aac_frames(a);
}
