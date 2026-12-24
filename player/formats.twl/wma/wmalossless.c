/*
 * Windows Media Audio Lossless decoder
 * Copyright (c) 2007 Baptiste Coudurier, Benjamin Larsson, Ulion
 * Copyright (c) 2008 - 2011 Sascha Sommer, Benjamin Larsson
 * Copyright (c) 2011 Andreas Öman
 * Copyright (c) 2011 - 2012 Mashiat Sarker Shakkhar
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

/* DSi music player, 2026-12-23: after wmalosslessdec.c of FFmpeg n8.0.1. New
 * layout of the adaptive filters (see lms.h), new bit reader and packet
 * handling, more than two channels are mixed down, damaged frames are muted. */
#include <stdlib.h>
#include <string.h>
#include "lms.h"
#include "packets.h"
#include "player_buffers.h"

enum { CHANNELS = 8, TILES = 32, AC_MAX = 16, MC_MAX = 32 };

typedef struct {
    packets_t p;
    bool primed;                // The filters are set up

    uint32_t flags;
    uint8_t channels, depth;
    uint32_t least;             // Samples in the smallest tile
    uint8_t split_bits, most;   // Tiles in a frame
    uint16_t tile[CHANNELS][TILES];
    uint8_t tiles[CHANNELS];

    bool raw, coded[CHANNELS];
    bool has_ac, has_side, has_mc;
    uint8_t ac_order, ac_scale;
    int16_t ac_coef[AC_MAX];
    uint8_t mc_order, mc_scale;
    int16_t *mc_coef;           // [channel][order * channels]
    int16_t mc_now[CHANNELS][CHANNELS];
    int32_t *mc_last;           // Values, then signs, each twice as long as the filter
    uint32_t mc_at;
    bool mc_pairs;              // The usual case in mc[], see undo_mc2()
    int32_t mc[17];
    uint8_t filters[CHANNELS];
    lms_t *lms;                 // [channel][LMS_MAX]
    bool slow[CHANNELS];        // Second half of the update speed
    uint8_t average;
    uint32_t step;
    uint32_t sum[CHANNELS];

    uint8_t *fast;              // Memory without cache misses for the filters
    int32_t *residue[CHANNELS]; // With AC_MAX older values before it
    int32_t *pcm[CHANNELS];
    int32_t mix[2][CHANNELS];
    void *memory;
} ll_t;

static void ll_close(wma_t *w)
{
    ll_t *s = w->state;
    if (!s) return;
    fast_give(s->fast);
    free(s->memory);
    free(s);
    w->state = NULL;
}

static bool ll_open(wma_t *w)
{
    const asf_stream_t *f = &w->asf.s;
    if (f->extra_size < 18) return wma_fail(w, "Damaged header");
    unsigned depth = le16(f->extra), flags = le16(f->extra + 14), channels = f->channels;
    if (depth != 16 && depth != 24) return wma_fail(w, "Unknown sample size");
    if (channels > CHANNELS) return wma_fail(w, "Too many channels");
    if (f->block < 16) return wma_fail(w, "Damaged header");
    int bits = f->rate <= 16000 ? 9 : f->rate <= 22050 ? 10 : f->rate <= 48000 ? 11 : f->rate <= 96000 ? 12 : 13;
    bits += (flags & 6) == 2 ? 1 : (flags & 6) == 4 ? -1 : (flags & 6) == 6 ? -2 : 0;
    unsigned split = flags >> 3 & 7;
    if (split > 5) return wma_fail(w, "Damaged header");
    const uint32_t n = w->frame_len = 1u << bits;
    w->bits = channels > 2 ? 24 : depth;
    w->whole = true;
    if (w->asf.d->probing) return true;
#ifdef __NDS__
    // Real files take 560 cycles for a sample of a channel, measured in an
    // emulator that counts about half as many again as the console should need.
    // The DS plays 48 kHz stereo.
#ifdef MUSIC_NTR
    const uint32_t most = 56000000;
#else
    const uint32_t most = 141000000;
#endif
    if ((uint64_t)f->rate * channels * 560 > most) return wma_fail(w, "This WMA file is too heavy");
#endif

    ll_t *s = w->state = calloc(1, sizeof(*s));
    if (!s) return wma_fail(w, "Out of memory");
    s->channels = channels;
    s->depth = depth;
    s->flags = flags;
    s->most = 1u << split;
    s->least = n >> split;
    s->split_bits = split;
    const uint32_t words = packets_words(w, 32768 * channels);
    const uint32_t mc = MC_MAX * channels, outs = channels > 2 ? channels + 2 : channels;
    const uint32_t lms = (channels * LMS_MAX * sizeof(lms_t) + 3) / 4;
    uint32_t *p = s->memory = calloc(words + (mc * channels + 1) / 2 + 4 * mc + lms + channels * LMS_MAX * LMS_WORDS
                                     + channels * (AC_MAX + n) + outs * n, 4);
    if (!p) return wma_fail(w, "Out of memory");
    packets_init(w, &s->p, p, 32768 * channels);
    s->mc_coef = (int16_t *)(p += words);
    s->mc_last = (int32_t *)(p += (mc * channels + 1) / 2);
    s->lms = (lms_t *)(p += 4 * mc);
    p += lms;
    for (unsigned k = 0; k < channels * LMS_MAX; k++, p += LMS_WORDS) s->lms[k].memory = (int32_t *)p;
    for (unsigned ch = 0; ch < channels; ch++, p += AC_MAX + n) s->residue[ch] = (int32_t *)p + AC_MAX;
    for (unsigned ch = 0; ch < channels; ch++, p += n) s->pcm[ch] = (int32_t *)p;
    w->out[0] = channels > 2 ? (int32_t *)p : s->pcm[0];
    w->out[1] = channels > 2 ? (int32_t *)p + n : s->pcm[1];
    if (channels > 2) wma_speakers(s->mix, channels, le32(f->extra + 2));
    return true;
}

static void ll_jump(wma_t *w, bool start)
{
    ll_t *s = w->state;
    packets_jump(&s->p);
}

static bool ll_restart(const wma_t *w, const uint8_t *data) { return data[0] & 8; }

static void ll_block(wma_t *w, const uint8_t *data, bool lost)
{
    ll_t *s = w->state;
    if (packets_block(w, &s->p, data, lost)) s->primed = false;
}

// How the channels are cut into tiles.
static bool read_tiles(ll_t *s, bits_t *b, uint32_t n)
{
    uint32_t done[CHANNELS] = {0}, low = 0;
    int users = s->channels;
    memset(s->tiles, 0, sizeof(s->tiles));
    bool same = bits_one(b) || s->most == 1;
    do
    {
        uint32_t has = 0;
        for (int c = 0; c < s->channels; c++)
            if (done[c] == low && (same || users == 1 || low == n - s->least || bits_one(b))) has |= 1u << c;
        if (!has || bits_over(b)) return false;
        uint32_t len = s->least;
        if (low != n - s->least) len *= bits_get0(b, s->split_bits) + 1;
        low += len;
        for (int c = 0; c < s->channels; c++)
        {
            if (has >> c & 1)
            {
                if (s->tiles[c] == TILES || (done[c] += len) > n) return false;
                s->tile[c][s->tiles[c]++] = len;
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

static inline unsigned width(uint32_t top) { return top ? 32 - __builtin_clz(top) : 0; }

// New filters, which start from nothing.
static bool read_setup(ll_t *s, bits_t *b)
{
    const int channels = s->channels;
    if (bits_one(b)) return false;      // Arithmetic coding, never seen
    s->has_ac = bits_one(b);
    s->has_side = bits_one(b);
    s->has_mc = bits_one(b);
    if (s->has_ac)
    {
        s->ac_order = bits_get(b, 4) + 1;
        s->ac_scale = bits_get(b, 4);
        for (int i = 0; i < s->ac_order; i++) s->ac_coef[i] = bits_get0(b, s->ac_scale) + 1;
        for (int ch = 0; ch < channels; ch++) memset(s->residue[ch] - AC_MAX, 0, AC_MAX * 4);
    }
    if (s->has_mc)
    {
        s->mc_order = (bits_get(b, 4) + 1) * 2;
        s->mc_scale = bits_get(b, 4);
        const unsigned size = s->mc_order * channels;
        memset(s->mc_coef, 0, size * channels * 2);
        memset(s->mc_now, 0, sizeof(s->mc_now));
        memset(s->mc_last, 0, size * 4 * 4);
        s->mc_at = size;
        if (bits_one(b))
        {
            unsigned bits = bits_get0(b, width(s->mc_scale)) + 2;
            if (bits_left(b) < size * channels * bits) return false;
            for (unsigned i = 0; i < size * channels; i++) s->mc_coef[i] = bits_get(b, bits);
            for (int ch = 0; ch < channels; ch++)
                for (int c = 0; c < ch; c++) s->mc_now[ch][c] = bits_get(b, bits);
        }
        s->mc_pairs = channels == 2 && s->mc_order == 2 && s->mc_scale;
        if (s->mc_pairs)
        {
            memset(s->mc, 0, sizeof(s->mc));
            s->mc[0] = s->mc_now[1][0] * 65536 | s->mc_scale;
            for (int k = 0; k < 4; k++)
            {
                s->mc[1 + k] = s->mc_coef[2 * k] + s->mc_coef[2 * k + 1] * 65536;
                if (s->depth == 16) continue;
                s->mc[5 + k] = s->mc_coef[k];
                s->mc[13 + k] = s->mc_coef[4 + k];
            }
            if (s->depth > 16) memset(s->mc + 1, 0, 4 * 4);
        }
    }
    bool sent = bits_one(b);
    for (int ch = 0; ch < channels; ch++)
    {
        lms_t *f = s->lms + ch * LMS_MAX;
        const int filters = s->filters[ch] = bits_get(b, 3) + 1;
        for (int i = 0; i < filters; i++)
        {
            unsigned order = (bits_get(b, 7) + 1) * 8;
            if (order > LMS_ORDER) return false;
            lms_reset(f + i, order, s->depth);
        }
        for (int i = 0; i < filters; i++) f[i].scale = bits_get(b, 4);
        for (int i = 0; sent && i < filters; i++)
        {
            unsigned count = bits_get(b, width(f[i].order - 1)) + 1, bits = bits_get0(b, width(f[i].scale)) + 2;
            if (count > f[i].order || bits_left(b) < count * bits) return false;
            for (unsigned k = 0; k < count; k++)
                lms_coef(f + i, k, (int16_t)((int32_t)(bits_get(b, bits) << (32 - bits)) >> (30 - f[i].scale)));
        }
        s->sum[ch] = 0;
        s->slow[ch] = false;
    }
    s->average = bits_get(b, 3);
    s->step = bits_get(b, 8) + 1;
    return !bits_over(b);
}

// Moves the filters to the fast memory, the large ones first, as many as fit.
static void place(ll_t *s)
{
    uint8_t *low = s->fast, *high = low + FAST_BYTES;
    for (uint32_t align = 512; align >= 256; align /= 2)
        for (int k = 0; k < s->channels * LMS_MAX; k++)
        {
            lms_t *f = s->lms + k;
            if (k % LMS_MAX >= s->filters[k / LMS_MAX]) continue;
            const lms_size_t size = lms_size(f);
            uint8_t *at = (uint8_t *)(((uintptr_t)low + size.align - 1) & ~(uintptr_t)(size.align - 1));
            if (size.align != align || at + size.arrays + size.coefs > high) continue;
            lms_move(f, at, high -= size.coefs);
            low = at + size.arrays;
        }
}

// Rice codes whose parameter follows the mean of the last values.
static bool read_residue(ll_t *s, bits_t *from, int ch, uint32_t n, bool first)
{
    int32_t *out = s->residue[ch], *end = out + n;
    if (bits_one(from)) bits_skip(from, 31 - __builtin_clz(n)); // Place of a transient
    const unsigned shift = s->average;
    uint32_t sum = s->sum[ch];
    if (first)
    {
        sum = bits_get(from, s->depth) << (shift + 1);
        *out++ = bits_signed(from, s->depth + s->has_side);
    }
    const uint32_t half = 1u << shift;
    bits_t local = *from, *const b = &local;
    while (out < end)
    {
        uint32_t show = bits_show(b), ones = ~show ? __builtin_clz(~show) : 32, v;
        uint32_t mean = (sum + half) >> 1 >> shift, bits = mean > 1 ? width(mean - 1) : 0;
        if (__builtin_expect(ones + bits < 32, 1))
        {
            v = bits ? (ones << bits) + (show << ones << 1 >> (32 - bits)) : ones;
            b->pos += ones + 1 + bits;
        }
        else
        {
            uint32_t run = ones;
            b->pos += ones;
            while (ones == 32)
            {
                if (bits_over(b)) return false;
                show = bits_show(b);
                ones = ~show ? __builtin_clz(~show) : 32;
                b->pos += ones;
                run += ones;
            }
            b->pos++;
            if (run >= 32)
            {
                unsigned more = bits_get(b, 5) + 1;
                run += bits_get(b, more);
            }
            v = (run << bits) + bits_get0(b, bits);
        }
        if (bits_over(b)) return false;
        sum = v + sum - (sum >> shift);
        *out++ = (int32_t)(v >> 1) ^ -(int32_t)(v & 1);
    }
    s->sum[ch] = sum;
    from->pos = b->pos;
    return true;
}

static inline int sign(int32_t v) { return (v > 0) - (v < 0); }
static inline int32_t high(int32_t pair) { return (pair + 32768) >> 16; }

#ifdef __arm__
void wma_mc2(int32_t *l, int32_t *r, uint32_t n, int32_t state[9]);
void wma_mc2_side(int32_t *l, int32_t *r, uint32_t n, int32_t state[9]);
void wma_mc2_wide(int32_t *l, int32_t *r, uint32_t n, int32_t state[17]);
void wma_ac1(int32_t *r, uint32_t n, int32_t coef, uint32_t shift);
#else
static void wma_ac1(int32_t *r, uint32_t n, int32_t coef, uint32_t shift)
{
    for (; n; n--, r++) r[0] += (int32_t)((uint32_t)r[-1] * coef) >> shift;
}
#endif

// undo_mc() for the last two samples of two channels with 16 bits. In state:
// what the left sample adds to the right one << 16 | scale, two pairs of
// coefficients for each channel (high * 65536 + low), the last two pairs of
// samples (left | right << 16) and their signs (right * 65536 + left).
static void undo_mc2(ll_t *s, int32_t *l, int32_t *r, uint32_t n)
{
    int32_t *m = s->mc, *x = m + 5, *signs = m + 7;
#ifdef __arm__
    if (s->coded[0] && s->coded[1]) return wma_mc2(l, r, n, m);
#endif
    const uint32_t half = 1u << s->mc_scale >> 1;
    for (; n; n--, l++, r++)
    {
        int32_t v[2] = {*l, *r}, now = m[0] >> 16;
        for (int ch = 0; ch < 2; ch++)
        {
            int32_t *c = m + 1 + 2 * ch;
            uint32_t sum = half + (ch ? (uint32_t)v[0] * now : 0);
            for (int k = 0; k < 2; k++) sum += (int16_t)c[k] * (int16_t)x[k] + (uint32_t)(high(c[k]) * (x[k] >> 16));
            int e = sign(v[ch]);
            for (int k = 0; k < 2; k++) c[k] += e * signs[k];
            if (ch) m[0] += e * sign(v[0]) * 65536;
            if (s->coded[ch]) v[ch] += (int32_t)sum >> s->mc_scale;
        }
        *l = v[0];
        *r = v[1];
        x[1] = x[0];
        signs[1] = signs[0];
        signs[0] = sign(v[0]) + sign(v[1]) * 65536;
        for (int ch = 0; ch < 2; ch++) v[ch] = v[ch] > 32767 ? 32767 : v[ch] < -32768 ? -32768 : v[ch];
        x[0] = (v[0] & 0xffff) | v[1] * 65536;
    }
}

// Prediction from all channels.
static void undo_mc(ll_t *s, uint32_t n)
{
    const int channels = s->channels, size = s->mc_order * channels;
    const int32_t top = (1 << (s->depth - 1)) - 1;
    const uint32_t half = 1u << s->mc_scale >> 1;
    for (uint32_t i = 0; i < n; i++)
    {
        const int32_t *last = s->mc_last + s->mc_at, *signs = last + 2 * size;
        int32_t error[CHANNELS];
        for (int ch = 0; ch < channels; ch++)
        {
            // What the prediction has to make up for is the residue itself.
            error[ch] = s->residue[ch][i];
            if (!s->coded[ch]) continue;
            const int16_t *c = s->mc_coef + ch * size;
            uint32_t sum = half;
            for (int k = 0; k < size; k++) sum += (uint32_t)last[k] * c[k];
            for (int k = 0; k < ch; k++) sum += (uint32_t)s->residue[k][i] * s->mc_now[ch][k];
            s->residue[ch][i] += (int32_t)sum >> s->mc_scale;
        }
        for (int ch = 0; ch < channels; ch++)
        {
            int16_t *c = s->mc_coef + ch * size;
            int e = sign(error[ch]);
            if (!e) continue;
            for (int k = 0; k < size; k++) c[k] += e * signs[k];
            for (int k = 0; k < ch; k++) s->mc_now[ch][k] += e * sign(s->residue[k][i]);
        }
        if (!s->mc_at)
        {
            memcpy(s->mc_last + size, s->mc_last, size * 4);
            memcpy(s->mc_last + 3 * size, s->mc_last + 2 * size, size * 4);
            s->mc_at = size;
        }
        s->mc_at -= channels;
        int32_t *p = s->mc_last + s->mc_at;
        for (int ch = 0; ch < channels; ch++)
        {
            int32_t v = s->residue[ch][i];
            p[ch + 2 * size] = sign(v);
            p[ch] = v > top ? top : v < ~top ? ~top : v;
        }
    }
}

// The same for 24 bits, one word for each value. In state: as above, two
// samples of each channel (left, right, then the older ones), coefficients of
// the left channel, signs, coefficients of the right channel.
static void undo_mc2_wide(ll_t *s, int32_t *l, int32_t *r, uint32_t n)
{
    int32_t *m = s->mc, *x = m + 1, *signs = m + 9;
#ifdef __arm__
    if (s->coded[0] && s->coded[1]) return wma_mc2_wide(l, r, n, m);
#endif
    const uint32_t half = 1u << s->mc_scale >> 1;
    for (; n; n--, l++, r++)
    {
        int32_t v[2] = {*l, *r}, now = m[0] >> 16;
        for (int ch = 0; ch < 2; ch++)
        {
            int32_t *c = ch ? m + 13 : m + 5;
            uint32_t sum = half + (ch ? (uint32_t)v[0] * now : 0);
            int e = sign(v[ch]);
            for (int k = 0; k < 4; k++)
            {
                sum += (uint32_t)c[k] * x[k];
                c[k] += e * signs[k];
            }
            if (ch) m[0] += e * sign(v[0]) * 65536;
            if (s->coded[ch]) v[ch] += (int32_t)sum >> s->mc_scale;
        }
        *l = v[0];
        *r = v[1];
        for (int k = 0; k < 2; k++)
        {
            x[k + 2] = x[k];
            signs[k + 2] = signs[k];
            x[k] = v[k] > 0x7fffff ? 0x7fffff : v[k] < -0x800000 ? -0x800000 : v[k];
            signs[k] = sign(v[k]);
        }
    }
}

static void undo_ac(ll_t *s, int32_t *r, uint32_t n)
{
    const int order = s->ac_order, shift = s->ac_scale;
    if (order == 1) wma_ac1(r, n, s->ac_coef[0], shift);
    else
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t sum = 0;
            for (int k = 0; k < order; k++) sum += (uint32_t)r[(int32_t)i - 1 - k] * s->ac_coef[k];
            r[i] += (int32_t)sum >> shift;
        }
    memmove(r - AC_MAX, r + n - AC_MAX, AC_MAX * 4);
}

// One tile of all channels. scan: only its length in the stream counts.
static bool decode_tile(ll_t *s, bits_t *b, uint32_t n, unsigned *pad, bool scan)
{
    const int channels = s->channels;
    bool first = bits_one(b);
    if (first && !read_setup(s, b)) return s->primed = false;
    if (first) s->primed = true;
    if (s->primed && !scan)
    {
        const bool new = !s->fast && (s->fast = fast_take(FAST_BYTES));
        if (new || (first && s->fast)) place(s);
    }
    s->raw = bits_one(b);
    if (!s->raw && !s->primed) return false;
    for (int ch = 0; ch < channels; ch++) s->coded[ch] = s->raw || bits_one(b);
    if (!s->raw && s->flags & 0x100 && bits_one(b)) return false;   // Linear prediction, never seen
    *pad = bits_one(b) ? bits_get(b, 5) : 0;
    if (*pad >= s->depth || bits_over(b)) return false;
    if (s->raw)
    {
        const unsigned bits = s->depth - *pad;
        if (bits_left(b) < bits * n * channels) return false;
        for (int ch = 0; ch < channels; ch++)
            for (uint32_t i = 0; i < n; i++) s->residue[ch][i] = bits_signed(b, bits);
        return true;
    }
    for (int ch = 0; ch < channels; ch++)
    {
        int32_t *r = s->residue[ch];
        if (!s->coded[ch])
        {
            memset(r, 0, n * 4);
            continue;
        }
        if (!read_residue(s, b, ch, n, first)) return false;
        if (scan) continue;
        lms_t *f = s->lms + ch * LMS_MAX;
        if (!first && !s->slow[ch])
        {
            s->slow[ch] = true;
            for (int i = 0; i < s->filters[ch]; i++) lms_slow(f + i, s->flags & 0x100);
        }
        for (int i = s->filters[ch]; i--;) lms_run(f + i, r, n);
    }
    if (scan) return true;
    int32_t *l = s->residue[0], *r = s->residue[1];
    bool side = s->has_side && channels == 2 && (s->coded[0] || s->coded[1]);
#ifdef __arm__
    if (s->has_mc && s->mc_pairs && s->depth == 16 && side && s->coded[0] && s->coded[1]) wma_mc2_side(l, r, n, s->mc), side = false;
    else
#endif
    if (s->has_mc && s->mc_pairs) (s->depth == 16 ? undo_mc2 : undo_mc2_wide)(s, l, r, n);
    else if (s->has_mc) undo_mc(s, n);
    if (side)
    {
        for (uint32_t i = 0; i < n; i++)
        {
            l[i] -= r[i] >> 1;
            r[i] += l[i];
        }
    }
    if (s->has_ac)
        for (int ch = 0; ch < channels; ch++) undo_ac(s, s->residue[ch], n);
    return true;
}

// False if the frame is damaged. *more: another one follows in the packet.
static bool decode_frame(wma_t *w, ll_t *s, uint32_t *samples, bool *more)
{
    bits_t *b = &s->p.b;
    const uint32_t n = w->frame_len, begin = b->pos;
    uint32_t length = 0;
    if (s->flags & 0x40)
    {
        length = bits_get(b, s->p.length_bits);
        if (!length || length > b->end - begin)
        {
            *samples = 0;       // Only padding is left
            return *more = false, true;
        }
    }
    if (!read_tiles(s, b, n)) return false;
    if (s->flags & 0x80) bits_skip(b, 8);   // Dynamic range
    *samples = n;
    if (bits_one(b))
    {
        const unsigned bits = 32 - __builtin_clz(n);
        if (bits_one(b)) bits_skip(b, bits);
        if (bits_one(b))
        {
            uint32_t skip = bits_get(b, bits);
            if (skip > n) return false;
            *samples = n - skip;
        }
    }
    uint32_t done[CHANNELS] = {0};
    uint8_t at[CHANNELS] = {0};
    for (;;)
    {
        // The next tile is that of the channel with the least samples.
        uint32_t from = n, len = 0, users = 0;
        for (int ch = 0; ch < s->channels; ch++)
            if (done[ch] < from) from = done[ch], len = s->tile[ch][at[ch]];
        if (from == n) break;
        for (int ch = 0; ch < s->channels; ch++)
            if (done[ch] == from && s->tile[ch][at[ch]] == len) users |= 1u << ch;
        unsigned pad;
        if (!decode_tile(s, b, len, &pad, w->scan)) return false;
        const uint32_t step = s->raw ? 1 : s->step;
        for (int ch = 0; ch < s->channels; ch++)
        {
            if (!(users >> ch & 1)) continue;
            done[ch] += len;
            at[ch]++;
            if (w->scan) continue;
            const int32_t *r = s->residue[ch];
            int32_t *out = s->pcm[ch] + from;
            const unsigned up = 32 - s->depth;
            // With one or two channels the way out takes the low bits alone.
            if (step == 1 && !pad && s->channels <= 2) memcpy(out, r, len * 4);
            else
                for (uint32_t i = 0; i < len; i++) out[i] = (int32_t)(r[i] * step << pad << up) >> up;
        }
    }
    if (length)
    {
        if (b->pos - begin >= length) return false;
        b->pos = begin + length - 1;
    }
    *more = bits_one(b);
    return !bits_over(b);
}

static void mix(const ll_t *s, int32_t *const out[2], uint32_t n)
{
    const int up = 24 - s->depth;
    for (int c = 0; c < 2; c++)
        for (uint32_t i = 0; i < n; i++)
        {
            int64_t sum = 1 << 29;
            for (int ch = 0; ch < s->channels; ch++) sum += (int64_t)(s->pcm[ch][i] << up) * s->mix[c][ch];
            out[c][i] = sum >> 30;
        }
}

static int ll_frame(wma_t *w, bool render)
{
    ll_t *s = w->state;
    uint32_t samples = 0;
    bool more;
    if (!packets_frame(&s->p)) return 0;
    if (!decode_frame(w, s, &samples, &more))
    {
        // Silence up to a block where it can start again. The last frame of a
        // cut file is no damage.
        if (s->primed && !s->p.cut) wma_bad(w);
        packets_drop(&s->p);
        return 0;
    }
    if (!more) packets_stop(&s->p);
    if (render && samples && !w->scan && s->channels > 2) mix(s, (int32_t *const *)w->out, samples);
    return samples;
}

const wma_codec_t wma_lossless = {ll_open, ll_close, ll_jump, ll_block, ll_frame, NULL, ll_restart, NULL};
