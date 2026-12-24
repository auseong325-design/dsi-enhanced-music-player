/*
 * Wmapro compatible decoder
 * Copyright (c) 2007 Baptiste Coudurier, Benjamin Larsson, Ulion
 * Copyright (c) 2008 - 2011 Sascha Sommer, Benjamin Larsson
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/* DSi music player, 2026-12-23: after wmaprodec.c of FFmpeg n8.0.1. Fixed
 * point, levels are kept as lists and scaled together with the channel
 * transform, new bit reader and packet handling, more than two channels are
 * mixed down (as coefficients where the tiles of all channels match), damaged
 * frames are muted. */
#include <stdlib.h>
#include <string.h>
#include "mdct.h"
#include "num.h"
#include "packets.h"
#include "wmaprodata.h"

enum { CHANNELS = 8, TILES = 32, SIZES = 6, BANDS = 28, FRAME = 32768 };
enum { LARGE = 512 };           // Levels of more than 15 bits in a tile
enum { ONE = 1 << 30 };

typedef struct {
    uint16_t tile[TILES];
    uint8_t tiles, now;         // Tiles in the frame, the next one
    uint8_t last;               // Size of the one before as a power of two
    bool coded;
    bool known;                 // scale[turn] is from this frame
    uint8_t turn, size;         // Size index of the scale factors
    uint8_t step;               // Of the scale factors, in dB
    int16_t scale[2][BANDS + 1];
    const int16_t *scales;      // For the tile
    int top;                    // Largest of them
    int gain;                   // dB
    uint8_t group, place;       // Channel transform
    unsigned vectors;           // Levels that may be coded as vectors
    uint32_t *list;             // Place << 16 | level, for the levels other than 0
    uint32_t *large;            // The same for the bits from 15 on
    unsigned count, larges;
    int32_t *out;               // The frame, then half of the next one
} channel_t;

typedef struct {
    uint8_t count;
    bool on;
    uint32_t bands;             // Bit for each band with the transform
    int32_t matrix[CHANNELS * CHANNELS];    // Q30, [out][in]
} group_t;

typedef struct {
    packets_t p;
    uint32_t flags;
    uint8_t channels, depth, frame_bits;
    uint8_t split;              // log2 of the most tiles in a frame
    uint8_t bands[SIZES];
    uint16_t band[SIZES][BANDS + 1];            // Behind the last coefficient of each
    uint8_t other[SIZES][SIZES][BANDS + 1];     // [to][from]: band with the same frequency
    vlc_t *scale_codes, *run_codes, *level_codes[2], *vector4, *vector2, *vector1;
    mdct_t mdct;
    uint32_t less[160];         // 10^(-i/20) in Q31
    int32_t turn[64][2];        // Cosine and sine of i pi / 64 in Q31
    int32_t part[CHANNELS][BANDS + 1];  // Of the channels in a sum, Q30
    channel_t ch[CHANNELS];
    group_t group[CHANNELS];
    int32_t *coef;
    // What the last tile was made of, with the lists and the fields above
    uint32_t users;
    int gain;                   // dB
    uint8_t bits;
    // More than two channels go to two outputs. If the tiles of all channels
    // match, their coefficients are added up and only the sums transformed.
    int32_t mix[2][CHANNELS];
    uint32_t heard;             // Channels with a share
    int32_t *sum[2];            // The frame, then half of the next one
    bool mixed;                 // The half is in sum[], not in the channels
    bool carry;                 // sum[] has a part of the frame, the channels have the rest
    uint16_t normal, foreign;   // Tiles with levels, tiles with other data alone
    void *memory;
} pro_t;

static uint32_t byte_value(const void *arg, unsigned i) { return ((const uint8_t *)arg)[i]; }
static uint32_t short_value(const void *arg, unsigned i) { return ((const uint16_t *)arg)[i]; }

static void pro_close(wma_t *w)
{
    pro_t *s = w->state;
    if (!s) return;
    free(s->scale_codes);
    free(s->run_codes);
    free(s->level_codes[0]);
    free(s->level_codes[1]);
    free(s->vector4);
    free(s->vector2);
    free(s->vector1);
    mdct_close(&s->mdct);
    free(s->memory);
    free(s);
    w->state = NULL;
}

// Bands for each tile size, and which band of another size covers their middle.
static void set_bands(pro_t *s, uint32_t rate)
{
    for (int k = 0; k <= s->split; k++)
    {
        const uint32_t n = 1u << (s->frame_bits - k);
        unsigned count = 0, last = 0;
        for (int i = 0; i < BANDS && last < n; i++)
        {
            uint32_t at = (n * 2 * pro_critical_freqs[i] / rate + 2) & ~3u;
            if (at > last) s->band[k][count++] = last = at;
        }
        if (!count) count = 1;
        s->band[k][count - 1] = n;
        s->bands[k] = count;
    }
    for (int k = 0; k <= s->split; k++)
        for (int i = 0; i < s->bands[k]; i++)
        {
            uint32_t middle = ((i ? s->band[k][i - 1] : 0) + s->band[k][i] - 1) << k >> 1;
            for (int from = 0; from <= s->split; from++)
            {
                int v = 0;
                while (v < s->bands[from] - 1 && (uint32_t)s->band[from][v] << from < middle) v++;
                s->other[k][from][i] = v;
            }
        }
}

static bool pro_open(wma_t *w)
{
    const asf_stream_t *f = &w->asf.s;
    if (f->extra_size < 18 || f->block < 16) return wma_fail(w, "Damaged header");
    const unsigned depth = le16(f->extra), flags = le16(f->extra + 14), channels = f->channels, split = flags >> 3 & 7;
    if (!depth || depth > 32 || split >= SIZES) return wma_fail(w, "Damaged header");
    if (channels > CHANNELS) return wma_fail(w, "Too many channels");
    int bits = f->rate <= 16000 ? 9 : f->rate <= 22050 ? 10 : f->rate <= 48000 ? 11 : f->rate <= 96000 ? 12 : 13;
    bits += (flags & 6) == 2 ? 1 : (flags & 6) == 4 ? -1 : (flags & 6) == 6 ? -2 : 0;
    if (bits > MDCT_MAX || bits - (int)split < MDCT_MIN) return wma_fail(w, "Unknown WMA Pro variant");
    const uint32_t n = w->frame_len = w->latency = 1u << bits;
    w->bits = 24;
    if (w->asf.d->probing) return true;

    pro_t *s = w->state = calloc(1, sizeof(*s));
    if (!s) return wma_fail(w, "Out of memory");
    s->channels = channels;
    s->depth = depth;
    s->flags = flags;
    s->frame_bits = bits;
    s->split = split;
    set_bands(s, f->rate);
    for (int i = 0; i < 160; i++) s->less[i] = i ? num_fixed(num_db(-i), 31) : 1u << 31;
    for (int i = 0; i < 64; i++) mdct_turn((uint32_t)i << 25, &s->turn[i][0], &s->turn[i][1]);
    const uint32_t words = packets_words(w, FRAME), list = n + LARGE + 4;     // Each with an end mark and a word that is only read

    uint32_t *p = s->memory = calloc(words + channels * (list + n * 3 / 2) + n + (channels > 2 ? 3 * n : 0), 4);
    s->scale_codes = vlc_build(sf_lens, sizeof(sf_lens), byte_value, sf_values);
    s->run_codes = vlc_build(sf_rl_lens, sizeof(sf_rl_lens), short_value, sf_rl_values);
    s->level_codes[0] = vlc_build(pro_coef0_lens, sizeof(pro_coef0_lens), short_value, pro_coef0_symbols);
    s->level_codes[1] = vlc_build(pro_coef1_lens, sizeof(pro_coef1_lens), short_value, pro_coef1_symbols);
    s->vector4 = vlc_build(vec4_lens, sizeof(vec4_lens), short_value, vec4_symbols);
    s->vector2 = vlc_build(vec2_lens, sizeof(vec2_lens), short_value, vec2_symbols);
    s->vector1 = vlc_build(vec1_lens, sizeof(vec1_lens), byte_value, vec1_symbols);
    if (!p || !s->scale_codes || !s->run_codes || !s->level_codes[0] || !s->level_codes[1] || !s->vector4 || !s->vector2
        || !s->vector1 || !mdct_open(&s->mdct, bits - split, bits)) return wma_fail(w, "Out of memory");
    packets_init(w, &s->p, p, FRAME);
    p += words;
    for (unsigned c = 0; c < channels; c++)
    {
        s->ch[c].list = p;
        s->ch[c].large = p + n + 2;
        s->ch[c].out = (int32_t *)(p += list);
        p += n * 3 / 2;
    }
    s->coef = (int32_t *)p;
    p += n;
    s->sum[0] = (int32_t *)p;
    s->sum[1] = (int32_t *)p + n * 3 / 2;
    w->out[0] = channels > 2 ? s->sum[0] : s->ch[0].out;
    w->out[1] = channels > 2 ? s->sum[1] : s->ch[1].out;
    if (channels > 2) wma_speakers(s->mix, channels, le32(f->extra + 2));
    for (unsigned c = 0; c < channels; c++)
        if (channels <= 2 || s->mix[0][c] | s->mix[1][c]) s->heard |= 1u << c;
    return true;
}

// As if the last tile was a whole frame of silence.
static void forget(pro_t *s)
{
    for (int c = 0; c < s->channels; c++)
    {
        s->ch[c].last = s->frame_bits;
        s->ch[c].count = 0;
        s->ch[c].larges = 0;
    }
    s->bits = s->frame_bits;
}

static void pro_jump(wma_t *w, bool start)
{
    pro_t *s = w->state;
    packets_jump(&s->p);
    forget(s);
    for (int c = 0; c < s->channels; c++) memset(s->ch[c].out + w->frame_len, 0, w->frame_len / 2 * 4);
    for (int c = 0; c < 2 && s->channels > 2; c++) memset(s->sum[c] + w->frame_len, 0, w->frame_len / 2 * 4);
}

// Does a frame begin in the packet?
static bool pro_restart(const wma_t *w, const uint8_t *data)
{
    uint32_t left;
    return packets_old(w, data, &left) < left;
}

static void pro_block(wma_t *w, const uint8_t *data, bool lost)
{
    pro_t *s = w->state;
    packets_block(w, &s->p, data, lost);
}

// How the channels are cut into tiles.
static bool read_tiles(pro_t *s, bits_t *b)
{
    const uint32_t n = 1u << s->frame_bits, least = n >> s->split;
    // A size takes this many bits. With 4 or 16 tiles the first one tells if
    // there are more.
    const unsigned bits = s->split ? 32 - __builtin_clz(s->split) : 1;
    const bool flag = s->split == 2 || s->split == 4;
    uint32_t done[CHANNELS] = {0}, low = 0;
    int users = s->channels;
    for (int c = 0; c < s->channels; c++) s->ch[c].tiles = 0;
    const bool same = !s->split || bits_one(b);
    do
    {
        uint32_t has = 0;
        for (int c = 0; c < s->channels; c++)
            if (done[c] == low && (same || users == 1 || low == n - least || bits_one(b))) has |= 1u << c;
        unsigned size = s->split;
        if (low != n - least)
        {
            if (!flag) size = bits_get(b, bits);
            else size = bits_one(b) ? 1 + bits_get0(b, bits - 1) : 0;
        }
        if (!has || size > s->split || bits_over(b)) return false;
        const uint32_t len = n >> size;
        low += len;
        for (int c = 0; c < s->channels; c++)
        {
            channel_t *h = s->ch + c;
            if (has >> c & 1)
            {
                if (h->tiles == TILES || (done[c] += len) > n) return false;
                h->tile[h->tiles++] = len;
            }
            else if (done[c] <= low)
            {
                if (done[c] < low) users = 0, low = done[c];
                users++;
            }
        }
    } while (low < n);
    return true;
}

// Rotations by multiples of pi / 64, two channels at a time.
static void read_matrix(const pro_t *s, bits_t *b, group_t *g)
{
    const int count = g->count;
    uint8_t angle[CHANNELS * (CHANNELS - 1) / 2], *a = angle;
    memset(g->matrix, 0, sizeof(g->matrix));
    for (int i = 0; i < count * (count - 1) / 2; i++) angle[i] = bits_get(b, 6);
    for (int i = 0; i < count; i++) g->matrix[i * count + i] = bits_one(b) ? ONE : -ONE;
    for (int i = 1; i < count; i++)
        for (int x = 0; x < i; x++)
        {
            int32_t *p = g->matrix + x * count, *q = g->matrix + i * count;
            const int32_t c = s->turn[*a][0], d = s->turn[*a++][1];
            for (int y = 0; y <= i; y++)
            {
                int64_t u = p[y], v = q[y];
                p[y] = (u * d - v * c + ONE) >> 31;
                q[y] = (u * c + v * d + ONE) >> 31;
            }
        }
}

// Which channels of the tile belong together, and how.
static bool read_groups(pro_t *s, bits_t *b, uint32_t users, unsigned bands)
{
    if (s->channels == 1)
    {
        s->group[0].on = false;
        s->ch[0].group = 0;
        return true;
    }
    if (bits_one(b)) return false;      // Never seen
    int left = __builtin_popcount(users);
    const int most = left;
    for (int k = 0; left && k < most; k++)
    {
        group_t *g = s->group + k;
        uint32_t has = 0;
        g->count = 0;
        g->on = false;
        for (int c = 0; c < s->channels; c++)
            if (users >> c & 1 && (left <= 2 || bits_one(b)))
            {
                has |= 1u << c;
                s->ch[c].group = k;
                s->ch[c].place = g->count++;
            }
        users &= ~has;
        left -= g->count;
        if (g->count == 2)
        {
            if (!bits_one(b))
            {
                const int32_t v = s->channels == 2 ? ONE : 181 * (ONE / 256);
                g->on = true;
                g->matrix[0] = g->matrix[2] = g->matrix[3] = v;
                g->matrix[1] = -v;
            }
            else if (bits_one(b)) return false;
        }
        else if (g->count > 2 && bits_one(b))
        {
            g->on = true;
            if (bits_one(b)) read_matrix(s, b, g);
            else
            {
                if (g->count > 6) return false;
                const int32_t *m = default_matrices;
                for (int i = 1; i < g->count; i++) m += i * i;
                memcpy(g->matrix, m, g->count * g->count * 4);
            }
        }
        if (g->on)
        {
            g->bands = ~0u;
            if (!bits_one(b)) g->bands = bits_get(b, bands) << (32 - bands);
        }
    }
    return !left;
}

static bool read_scales(pro_t *s, bits_t *b, channel_t *h, int k)
{
    const int bands = s->bands[k];
    int16_t *v = h->scale[!h->turn];
    if (h->known)
        for (int i = 0; i < bands; i++) v[i] = h->scale[h->turn][s->other[k][h->size][i]];
    if (!h->now || bits_one(b))
    {
        if (!h->known)
        {
            h->step = bits_get(b, 2) + 1;
            int last = 45 / h->step;
            for (int i = 0; i < bands; i++) v[i] = last += (int)vlc_get(s->scale_codes, b) - 60;
        }
        else
            for (int i = 0; i < bands; i++)
            {
                uint32_t e = vlc_get(s->run_codes, b);
                int run = e >> 8, level = e & 0xff;
                bool plus;
                if (level) plus = bits_one(b);
                else if (run) break;
                else
                {
                    e = bits_get(b, 14);
                    level = e >> 6;
                    run = e >> 1 & 31;
                    plus = e & 1;
                }
                i += run;
                if (i >= bands) return false;
                v[i] += plus ? level : -level;
            }
        h->turn = !h->turn;
        h->size = k;
        h->known = true;
    }
    h->scales = v;
    h->top = v[0];
    for (int i = 1; i < bands; i++)
        if (v[i] > h->top) h->top = v[i];
    return !bits_over(b);
}

static uint32_t large_value(bits_t *b)
{
    unsigned bits = 8;
    if (bits_one(b) && (bits = 16, bits_one(b)) && (bits = 24, bits_one(b))) bits = 31;
    return bits_get(b, bits);
}

static inline uint32_t entry(uint32_t at, uint32_t v, bool plus) { return at << 16 | (uint16_t)(plus ? v : -v); }

// Adds a level to the lists. NULL if it does not fit.
static uint32_t *put_level(channel_t *h, uint32_t *p, uint32_t at, uint32_t v, bool plus)
{
    if (v >> 15)
    {
        for (uint32_t high = v >> 15, part; high; high -= part)
        {
            if (h->larges == LARGE) return NULL;
            part = high < 0x7fff ? high : 0x7fff;
            h->large[h->larges++] = entry(at, part, plus);
        }
        v &= 0x7fff;
    }
    if (v) *p++ = entry(at, v, plus);
    return p;
}

// Four levels in pairs or one by one. Returns the end of the list.
static uint32_t *read_pairs(const pro_t *s, bits_t *b, channel_t *h, uint32_t *p, uint32_t at, unsigned *zeros, bool *runs,
                            unsigned most)
{
    uint32_t v[4];
    for (int i = 0; i < 4; i += 2)
    {
        uint32_t e = vlc_get(s->vector2, b);
        v[i] = e >> 4;
        v[i + 1] = e & 15;
        if (e != 0xffff) continue;
        for (int j = i; j < i + 2; j++)
            if ((v[j] = vlc_get(s->vector1, b)) == 100) v[j] += large_value(b);
    }
    for (int i = 0; i < 4 && p; i++, at++)
    {
        if (v[i])
        {
            *zeros = 0;
            p = put_level(h, p, at, v[i], bits_one(b));
        }
        else *runs |= ++*zeros > most;
    }
    return bits_over(b) ? NULL : p;
}

// Levels of a channel: vectors of four at first, then runs and levels.
static bool read_levels(pro_t *s, bits_t *b, channel_t *h, unsigned n, bool told)
{
    const vlc_t *codes = s->level_codes[bits_one(b)], *vectors = s->vector4;
    bits_t r = *b;
    uint32_t *p = h->list;
    unsigned at = 0, zeros = 0;
    bool runs = false;
    const unsigned most = n >> 8;
    h->count = h->larges = 0;
    for (; (told || !runs) && at + 3 < h->vectors; at += 4)
    {
        uint32_t show = bits_show(&r), e = vlc_find(vectors, show), len = e & 31;
        r.pos += len;
        if (r.pos > r.end) return false;
        show <<= len;
        e >>= 8;
        if (e == 0xffff)
        {
            bits_t t = r;
            unsigned z = zeros;
            bool stop = false;
            if (!(p = read_pairs(s, &t, h, p, at, &z, &stop, most))) return false;
            r.pos = t.pos;
            zeros = z;
            runs |= stop;
            continue;
        }
        if (!e)
        {
            zeros += 4;
            runs |= zeros > most;
            continue;
        }
        for (uint32_t i = at; i < at + 4; i++, e <<= 4)
        {
            const uint32_t v = e >> 12 & 15;
            if (!v)
            {
                runs |= ++zeros > most;
                continue;
            }
            zeros = 0;
            *p++ = entry(i, v, show >> 31);
            show <<= 1;
            r.pos++;
        }
    }
    const unsigned place = 32 - __builtin_clz(n - 1);
    for (; at < n; at++)
    {
        const uint32_t show = bits_show(&r), e = vlc_find(codes, show), len = e & 31;
        uint32_t v = e >> 8 & 0xff;
        r.pos += len + 1;
        if (v)
        {
            at += e >> 16;
            if (at >= n) return false;
            *p++ = entry(at, v, show << len >> 31);
            continue;
        }
        bits_t t = r;
        t.pos--;
        if (e >> 16)
        {
            r = t;
            break;
        }
        v = large_value(&t);
        if (bits_one(&t))
        {
            if (!bits_one(&t)) at += bits_get(&t, 2) + 1;
            else if (bits_one(&t)) return false;
            else at += bits_get(&t, place) + 4;
        }
        const bool plus = bits_one(&t);
        if (at >= n || bits_over(&t) || !(p = put_level(h, p, at, v, plus))) return false;
        r = t;
    }
    if (bits_over(&r)) return false;
    h->count = p - h->list;
    *p = h->large[h->larges] = ~0u;
    *b = r;
    return true;
}

// coef[place] += level gain for a list that ends with ~0, band by band
typedef struct {
    uint32_t end;               // Its end << 16 | 1 if the gain is whole and not in 1/65536. 0 behind the last one
    int32_t gain;
} span_t;
void wma_add_levels(int32_t *coef, const uint32_t *list, const span_t *band);
#ifndef __arm__
void wma_add_levels(int32_t *coef, const uint32_t *list, const span_t *band)
{
    for (; band->end; band++)
        for (; *list < band->end; list++)
        {
            const int16_t level = *list;
            coef[*list >> 16] += band->end & 1 ? (uint32_t)level * band->gain : (uint32_t)((int64_t)band->gain * level >> 16);
        }
}
#endif

// Adds the levels of channel i to a sum of the channels in users with the
// gains in part[]. False if there is nothing.
static bool add_channel(pro_t *s, uint32_t users, int i, num_t top)
{
    const channel_t *h = s->ch + i;
    const group_t *g = s->group + h->group;
    const int k = s->frame_bits - s->bits, bands = s->bands[k];
    if (!h->count && !h->larges) return false;
    int32_t gains[BANDS + 1] = {0};
    if (!g->on)
    {
        if (!(users >> i & 1)) return false;
        memcpy(gains, s->part[i], bands * 4);
    }
    else
    {
        const int32_t alone = s->channels == 2 ? 181 * (ONE / 128) : ONE;
        for (int c = 0; c < s->channels; c++)
        {
            const channel_t *o = s->ch + c;
            if (!(users >> c & 1) || o->group != h->group) continue;
            const int32_t on = g->matrix[o->place * g->count + h->place], off = c == i ? alone : 0, *part = s->part[c];
            if (on || off)
                for (int b = 0; b < bands; b++) gains[b] += (int64_t)(g->bands << b >> 31 ? on : off) * part[b] >> 30;
        }
    }
    bool any = false;
    for (int large = 0; large < (h->larges ? 2 : 1); large++)
    {
        span_t span[BANDS + 2];
        for (int b = 0; b < bands; b++)
        {
            // gain 2^(up - 30), where 1 is the last bit of a coefficient. The
            // sign changes since mdct_half() negates as well.
            int32_t gain = -(int32_t)(gains[b] * (int64_t)(top.m >> 1) >> 31);
            const int room = gain ? __builtin_clz(gain < 0 ? -gain : gain) - 1 : 0, up = top.x + 15 * large - 30;
            const bool whole = room < up + 16;
            int shift = whole ? up : up + 16;
            if (shift > room) shift = room;     // Absurdly loud
            if (shift > 0) gain = gain * (1 << shift);
            else if (shift < -30) gain = 0;
            else if (shift < 0) gain = (gain + (1 << (-shift - 1))) >> -shift;
            span[b] = (span_t){(uint32_t)s->band[k][b] << 16 | whole, gain};
            any |= gain != 0;
        }
        span[bands].end = 0;
        wma_add_levels(s->coef, large ? h->large : h->list, span);
    }
    return any;
}

// The last tile of a sum of channels with these shares (Q30, together at most 1).
static void transform(pro_t *s, const int32_t *share, int32_t *out)
{
    const int k = s->frame_bits - s->bits;
    // Coefficients are samples of 16 bits with 14 bits of fraction, see mdct.h.
    const num_t top = num_scale(num_db(s->gain), 31 - s->bits - s->depth);
    uint32_t users = 0;
    unsigned levels = 0;
    for (int c = 0; c < s->channels; c++) levels |= s->ch[c].count | s->ch[c].larges;
    for (int c = 0; levels && c < s->channels; c++)
    {
        const channel_t *h = s->ch + c;
        if (!(s->users >> c & 1) || !share[c]) continue;
        users |= 1u << c;
        for (int b = 0; b < s->bands[k]; b++)
        {
            const unsigned less = s->gain - h->gain + (h->top - h->scales[b]) * h->step;
            s->part[c][b] = less < 160 ? (int64_t)share[c] * s->less[less] >> 31 : 0;
        }
    }
    bool sound = false;
    memset(s->coef, 0, 4u << s->bits);
    for (int i = 0; i < s->channels; i++) sound |= add_channel(s, users, i, top);
    if (sound) mdct_half(&s->mdct, s->bits, s->coef, out);
    else memset(out, 0, 4u << s->bits);
}

static void join(const pro_t *s, int last, int32_t *at)
{
    int bits = last < s->bits ? last : s->bits;
    mdct_window(&s->mdct, bits, at - (1u << bits) / 2);
}

// Makes the tile that was just read. from: its place in the frame.
static void show_tile(pro_t *s, uint32_t from)
{
    from += (1u << s->frame_bits) / 2;
    if (!(s->users & s->heard)) return;
    if (s->mixed)
        for (int k = 0; k < 2; k++)
        {
            transform(s, s->mix[k], s->sum[k] + from);
            join(s, s->ch[__builtin_ctz(s->heard)].last, s->sum[k] + from);
        }
    else
        for (int c = 0; c < s->channels; c++)
        {
            if (!(s->users & s->heard & 1u << c)) continue;
            int32_t share[CHANNELS] = {0};
            share[c] = ONE;
            transform(s, share, s->ch[c].out + from);
            join(s, s->ch[c].last, s->ch[c].out + from);
        }
}

// Adds the shares of the channels up. add: to what is there.
static void mix(const pro_t *s, uint32_t from, uint32_t n, bool add)
{
    for (int k = 0; k < 2; k++)
    {
        const int32_t *in[CHANNELS];
        int32_t share[CHANNELS], *out = s->sum[k] + from;
        int count = 0;
        for (int c = 0; c < s->channels; c++)
            if (s->mix[k][c]) in[count] = s->ch[c].out + from, share[count++] = s->mix[k][c];
        for (uint32_t i = 0; i < n; i++)
        {
            int64_t v = 1 << 29;
            for (int c = 0; c < count; c++) v += (int64_t)in[c][i] * share[c];
            out[i] = (int32_t)(v >> 30) + (add ? out[i] : 0);
        }
    }
}

// Readies the outputs for a frame. same: the tiles of all channels match.
static void begin_frame(pro_t *s, bool same)
{
    const uint32_t n = 1u << s->frame_bits, half = n / 2;
    s->carry = false;
    if (s->channels > 2)
    {
        if (s->mixed && !same)
        {
            // The channels are needed one by one where the next tile overlaps
            // with the last one.
            const uint32_t size = 1u << s->bits, end = n + half, whole = end - size / 2;
            for (int c = 0; c < s->channels; c++)
            {
                if (!(s->heard >> c & 1)) continue;
                int32_t share[CHANNELS] = {0}, *out = s->ch[c].out;
                share[c] = ONE;
                transform(s, share, out + end - size);
                memset(out + n, 0, (whole - n) * 4);
            }
            for (int k = 0; k < 2; k++) memset(s->sum[k] + whole, 0, size / 2 * 4);
            s->carry = true;
        }
        else if (!s->mixed && same) mix(s, n, half, false);
        s->mixed = same;
        for (int k = 0; k < 2 && (same || s->carry); k++) memcpy(s->sum[k], s->sum[k] + n, half * 4), memset(s->sum[k] + half, 0, half * 4);
    }
    if (!s->mixed)
        for (int c = 0; c < s->channels; c++) memcpy(s->ch[c].out, s->ch[c].out + n, half * 4);
}

// A tile at sample from for the channels in users.
static bool decode_tile(pro_t *s, bits_t *b, uint32_t from, uint32_t n, uint32_t users, bool render)
{
    const int bits = 31 - __builtin_clz(n), k = s->frame_bits - bits, count = __builtin_popcount(users);
    uint32_t skip = 0;
    if (bits_one(b))        // Something to skip
    {
        skip = bits_get(b, 2);
        if (!skip) skip = bits_get0(b, bits_get(b, 4)) + 1;
        if (skip > bits_left(b)) return false;
        bits_skip(b, skip);
    }
    if (bits_one(b)) return false;      // Never seen
    if (!read_groups(s, b, users, s->bands[k])) return false;
    bool any = false;
    int gain = 0;
    for (int c = 0; c < s->channels; c++)
    {
        channel_t *h = s->ch + c;
        if (users >> c & 1) any |= h->coded = bits_one(b);
        h->count = h->larges = 0;
    }
    s->normal += any;
    s->foreign += !any && skip > 64;
    if (any)
    {
        const bool told = bits_one(b);
        for (int c = 0; c < s->channels; c++)
        {
            if (!(users >> c & 1)) continue;
            s->ch[c].vectors = told ? bits_get(b, bits - 1) * 4 : n;
            if (s->ch[c].vectors > n) return false;
        }
        int step = bits_signed(b, 6), sign = step == 31 ? 1 : -1;
        gain = (90 * s->depth >> 4) + step;
        if (step == -32 || step == 31)
        {
            while (bits_left(b) > 5 && (step = bits_get(b, 5)) == 31) gain += sign * 31;
            gain += sign * step;
        }
        const unsigned width = count > 1 ? bits_get(b, 3) : 0;
        int most = -100000;
        for (int c = 0; c < s->channels; c++)
        {
            if (!(users >> c & 1)) continue;
            int v = gain;
            if (count > 1 && bits_one(b)) v += bits_get0(b, width) + 1;
            s->ch[c].gain = v;
            if (v > most) most = v;
        }
        gain = most;
        for (int c = 0; c < s->channels; c++)
            if (users >> c & 1 && !read_scales(s, b, s->ch + c, k)) return false;
        for (int c = 0; c < s->channels; c++)
            if (users >> c & 1 && s->ch[c].coded && bits_left(b) && !read_levels(s, b, s->ch + c, n, told)) return false;
    }
    if (bits_over(b)) return false;
    s->users = users;
    s->gain = gain;
    s->bits = bits;
    if (render) show_tile(s, from);
    for (int c = 0; c < s->channels; c++)
        if (users >> c & 1) s->ch[c].last = bits, s->ch[c].now++;
    return true;
}

// Do all channels that are heard have the same tiles, and the same before?
static bool matching(const pro_t *s)
{
    const channel_t *a = s->ch + __builtin_ctz(s->heard);
    for (int c = 0; c < s->channels; c++)
    {
        const channel_t *h = s->ch + c;
        if (s->heard >> c & 1 && (h->last != a->last || h->tiles != a->tiles || memcmp(h->tile, a->tile, a->tiles * 2))) return false;
    }
    return s->channels > 2;
}

// The next frame. samples: its length without what is cut off at the end of
// the track, 0 if there is none. False if it is damaged.
static bool decode_frame(wma_t *w, pro_t *s, uint32_t *samples, bool *more, bool render)
{
    bits_t *b = &s->p.b;
    const uint32_t n = w->frame_len, begin = b->pos, all = b->end;
    uint32_t length = 0, done[CHANNELS] = {0};
    if (s->flags & 0x40)
    {
        length = bits_get(b, s->p.length_bits);
        if (!length || (length > all - begin && s->p.cut))
        {
            *samples = 0;       // Only padding is left
            return *more = false, true;
        }
        if (length > all - begin) length = 0;
        else b->end = begin + length - 1;
    }
    bool good = (length || !(s->flags & 0x40)) && read_tiles(s, b);
    if (good)
    {
        if (s->channels > 1 && bits_one(b) && bits_one(b)) bits_skip(b, 4 * s->channels * s->channels);
        if (s->flags & 0x80) bits_skip(b, 8);   // Dynamic range
        if (bits_one(b))
        {
            const unsigned bits = s->frame_bits + 1;
            if (bits_one(b)) bits_skip(b, bits);
            uint32_t skip = bits_one(b) ? bits_get(b, bits) : 0;
            if (skip <= n) *samples = n - skip;
        }
        good = !bits_over(b);
    }
    for (int c = 0; c < s->channels; c++)
    {
        channel_t *h = s->ch + c;
        h->now = h->turn = 0;
        h->known = false;
    }
    if (render) begin_frame(s, good && matching(s));
    while (good && !(length && !render))
    {
        // The next tile is that of the channel with the least samples.
        uint32_t from = n, len = 0, users = 0;
        for (int c = 0; c < s->channels; c++)
            if (done[c] < from) from = done[c], len = s->ch[c].tile[s->ch[c].now];
        if (from == n) break;
        for (int c = 0; c < s->channels; c++)
            if (done[c] == from && s->ch[c].tile[s->ch[c].now] == len) users |= 1u << c;
        good = decode_tile(s, b, from, len, users, render);
        for (int c = 0; good && c < s->channels; c++)
            if (users >> c & 1) done[c] += len;
    }
    if (!good)
    {
        // Fade out behind the last good tile.
        for (int c = 0; render && c < (s->mixed ? 2 : s->channels); c++)
        {
            const int first = s->mixed ? __builtin_ctz(s->heard) : c;
            int last = s->ch[first].last;
            while (done[first] + (1u << last) / 2 > n) last--;      // Shorter than the tile that is missing
            int32_t *out = (s->mixed ? s->sum[c] : s->ch[c].out) + n / 2 + done[first];
            memset(out, 0, (n - done[first]) * 4);
            mdct_window(&s->mdct, last, out - (1u << last) / 2);
        }
        forget(s);
    }
    else if (length && !render)
        for (int c = 0; c < s->channels; c++) s->ch[c].last = 31 - __builtin_clz(s->ch[c].tile[s->ch[c].tiles - 1]);
    if (length)
    {
        b->pos = b->end;
        b->end = all;
        *more = bits_one(b);
        return good;
    }
    if (!good)
    {
        // Nobody knows how many frames are lost.
        packets_drop(&s->p);
        return *more = false;
    }
    while (bits_left(b) && !bits_one(b)) {}
    *more = bits_left(b) && bits_one(b);
    return true;
}

static int pro_frame(wma_t *w, bool render)
{
    pro_t *s = w->state;
    uint32_t samples = w->frame_len;
    bool more = false;
    if (w->scan) render = false;
    if (!packets_frame(&s->p)) return 0;
    if (!decode_frame(w, s, &samples, &more, render))
    {
        // The last frame of a cut file is no damage.
        if (s->p.cut && !(s->flags & 0x40)) return 0;
        wma_bad(w);
    }
    if (!more) packets_stop(&s->p);
    if (!samples) return 0;
    if (render && s->channels > 2 && !s->mixed) mix(s, 0, w->frame_len, s->carry);
    return w->scan ? samples : w->frame_len;
}

// The low bit rates of WMA 10 Pro can hide all their data from older decoders.
static bool pro_check(wma_t *w)
{
    pro_t *s = w->state;
    const uint8_t *p;
    if (!(w->asf.s.extra[16] & 1)) return true;
    asf_jump(&w->asf, 0);
    pro_jump(w, true);
    while (!s->normal && s->foreign < 8 && (p = asf_block(&w->asf)))
    {
        pro_block(w, p, false);
        while (pro_frame(w, true)) {}
    }
    return s->normal || s->foreign < 8 || wma_fail(w, "WMA 10 Pro low bit rate not supported");
}

const wma_codec_t wma_pro = {pro_open, pro_close, pro_jump, pro_block, pro_frame, NULL, pro_restart, pro_check};
