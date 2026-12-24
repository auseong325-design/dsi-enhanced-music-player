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

/* DSi music player, 2026-12-23: see lms.h.
 *
 * Any order and sample size: a word for each coefficient. The history has two
 * arrays, samples and signs, with the newest one at the lowest address.
 *
 * 16 bit and order 16, 32 or 64: two samples in one pass over the coefficients.
 * These come in pairs as high * 65536 + low, so that one addition moves two of
 * them. The history has five arrays with two words for each pair of samples p,
 * p - 1. In the first four the first word is the pair, x[p] | x[p-1] << 16. The
 * second one is what the two steps before it add to a pair of coefficients,
 * from A = s[p-2], s[p-3] and B = s[p-1], s[p-2] (signs, as high * 65536 + low):
 *     A + B, A - B, A, B
 * The move of the first step has an effect on the prediction of the second one:
 * the sum of age gain * s[n-i] * x[n+1-i]. With t[n] = the sum of s[m] * x[m+1]
 * up to n that is 8 t[n] - 6 t[n-order/16] - t[n-order/8] - t[n-order]. The
 * fifth array holds t[p-2], t[p-1]. */
#include <string.h>
#include "lms.h"

static inline int sign(int32_t v) { return (v > 0) - (v < 0); }
static inline int32_t high(int32_t pair) { return (pair + 32768) >> 16; }
// Pairs in one array, two words each. The window is order / 2 of them.
static inline uint32_t pairs(uint32_t order) { return order == 16 ? 32 : 64; }
// Samples in one array otherwise.
static inline uint32_t singles(uint32_t order) { return order <= 32 ? 64 : 2 * order; }

// The arrays of pairs start at a multiple of their size.
static inline int32_t *home(const lms_t *f)
{
    return (int32_t *)(((uintptr_t)(f->memory + LMS_ORDER) + 511) & ~(uintptr_t)511);
}

lms_size_t lms_size(const lms_t *f)
{
    const uint32_t one = 4 * (f->pairs ? 2 * pairs(f->order) : singles(f->order));
    return (lms_size_t){(f->pairs ? 5 : 2) * one, f->order * (f->pairs ? 2 : 4), one < 512 ? one : 512};
}

void lms_move(lms_t *f, void *arrays, void *coefs)
{
    const lms_size_t size = lms_size(f);
    f->head = (int32_t *)arrays + (f->head - f->base);
    f->base = memcpy(arrays, f->base, size.arrays);
    f->coef = memcpy(coefs, f->coef, size.coefs);
}

void lms_reset(lms_t *f, uint32_t order, unsigned bits)
{
    f->pairs = bits == 16 && (order == 16 || order == 32 || order == 64);
    f->coef = f->memory;
    f->order = order;
    f->base = home(f);
    f->head = f->base + (f->pairs ? 2 * pairs(order) : singles(order)) - order;
    memset(f->memory, 0, order * 4);
    memset(f->base, 0, (f->pairs ? 10 * pairs(order) : 2 * singles(order)) * 4);
    f->unit = 2;
    f->top = (1 << (bits - 1)) - 1;
    f->sign = f->older = f->sum = f->turn[0] = f->turn[1] = f->steps = 0;
}

void lms_coef(lms_t *f, uint32_t i, int16_t v)
{
    if (!f->pairs) f->coef[i] = v;
    else f->coef[i / 2] += i & 1 ? v * 65536 : v;
}

// Shift for the age of a sample.
static inline int gain(uint32_t i, uint32_t order) { return i < order / 16 ? 3 : i < order / 8; }

// What the last two steps add to the coefficients 2i and 2i + 1.
static inline int32_t move(const lms_t *f, uint32_t i)
{
    const uint32_t size = 2 * pairs(f->order);
    const int a = sign(f->turn[0]), b = sign(f->turn[1]);
    if (!a && !b) return 0;
    int32_t v = f->head[(a && b ? a != b : a ? 2 : 3) * size + 2 * i + 1];
    v = high(v) * (65536 << gain(2 * i + 1, f->order)) + (int16_t)v * (1 << gain(2 * i, f->order));
    return (a ? a : b) < 0 ? -v : v;
}

// Pairs to single samples.
static void unpack(lms_t *f)
{
    const uint32_t n = f->order;
    int32_t x[64], c[64], *signs;
    for (uint32_t i = 0; i < n; i += 2)
    {
        c[i] = (int16_t)f->coef[i / 2];
        c[i + 1] = high(f->coef[i / 2]);
        x[i] = (int16_t)f->head[i];
        x[i + 1] = f->head[i] >> 16;
    }
    f->pairs = false;
    f->coef = f->memory;        // They take more room now
    f->base = home(f);
    f->head = f->base + singles(n) - n;
    signs = f->head + singles(n);
    memcpy(f->coef, c, n * 4);
    memcpy(f->head, x, n * 4);
    for (uint32_t i = 0; i < n; i++) signs[i] = sign(x[i]) * f->unit;
}

void lms_slow(lms_t *f, bool all)
{
    // The first version halves the start of its ring buffer, wherever the
    // newest sample is. That is all of it after a multiple of the order.
    const uint32_t n = f->order, some = all || !f->steps ? n : f->steps;
    if (f->pairs)
    {
        for (uint32_t i = 0; i < n / 2; i++) f->coef[i] += move(f, i);
        f->turn[0] = f->turn[1] = 0;
        if (some < n) unpack(f);
    }
    f->unit = 1;
    f->sign /= 2;
    f->older /= 2;
    if (!f->pairs)
    {
        for (uint32_t i = 0; i < some; i++) f->head[singles(n) + i] /= 2;
        return;
    }
    const uint32_t size = 2 * pairs(n);
    int32_t *sums = f->head + 4 * size, after = (int16_t)f->head[0], t = 0;
    f->sum = 0;
    for (uint32_t i = 0; i < n; i += 2)
    {
        for (uint32_t k = 0; k < 4; k++) f->head[k * size + i + 1] /= 2;
        // t[p-1], then t[p-2] = t[p-1] - s[p-1] x[p]
        int32_t x = f->head[i] >> 16;
        sums[i + 1] = t;
        sums[i] = t -= sign(x) * after;
        if (i + 2 == n) break;
        after = (int16_t)f->head[i + 2];
        t -= sign(after) * x;
    }
}

static inline uint32_t part(int32_t *c, const int32_t *x, const int32_t *signs, uint32_t n, int turn, int up)
{
    uint32_t sum = 0;
    for (; n; n--, c++, x++, signs++)
    {
        uint32_t v = *c;
        sum += v * *x;
        if (turn > 0) *c = v + (*signs << up);
        if (turn < 0) *c = v - (*signs << up);
    }
    return sum;
}

static void run_plain(lms_t *f, int32_t *r, uint32_t count)
{
    const uint32_t n = f->order, a = n / 16, b = n / 8, size = singles(n);
    const int32_t top = f->top;
    int32_t *c = f->coef, *h = f->head;
    for (; count; count--, r++)
    {
        const int turn = sign(*r);
        uint32_t sum = 1u << f->scale >> 1;
        const int32_t *s = h + size;
        sum += part(c, h, s, a, turn, 3) + part(c + a, h + a, s + a, b - a, turn, 1);
        sum += turn > 0 ? part(c + b, h + b, s + b, n - b, 1, 0) : turn ? part(c + b, h + b, s + b, n - b, -1, 0)
                                                                : part(c + b, h + b, s + b, n - b, 0, 0);
        int32_t x = *r += (int32_t)sum >> f->scale;
        if (h == f->base)
        {
            h += size - n;
            memcpy(h, f->base, n * 4);
            memcpy(h + size, f->base + size, n * 4);
        }
        h--;
        h[0] = x > top ? top : x < ~top ? ~top : x;
        h[size] = sign(x) * f->unit;
    }
    f->head = h;
}

#ifdef __arm__
void wma_lms16(lms_t *f, int32_t *r, uint32_t count);
void wma_lms32(lms_t *f, int32_t *r, uint32_t count);
void wma_lms64(lms_t *f, int32_t *r, uint32_t count);
void wma_lms_wide8(lms_t *f, int32_t *r, uint32_t count);
void wma_lms_wide16(lms_t *f, int32_t *r, uint32_t count);
void wma_lms_wide32(lms_t *f, int32_t *r, uint32_t count);
void wma_lms_wide64(lms_t *f, int32_t *r, uint32_t count);

static void run_pairs(lms_t *f, int32_t *r, uint32_t count)
{
    (f->order == 16 ? wma_lms16 : f->order == 32 ? wma_lms32 : wma_lms64)(f, r, count);
}
#else
static inline int32_t clip16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static void run_pairs(lms_t *f, int32_t *r, uint32_t count)
{
    const uint32_t n = f->order, size = 2 * pairs(n);
    int32_t *c = f->coef;
    for (; count; count -= 2, r += 2)
    {
        const int32_t *h = f->head, *sums = h + 4 * size;
        int32_t before = 0;
        uint32_t first = 1u << f->scale >> 1, second = first;
        for (uint32_t i = 0; i < n / 2; i++)
        {
            int32_t v = c[i] += move(f, i), x = h[2 * i];
            first += (int16_t)v * (int16_t)x + (uint32_t)(high(v) * (x >> 16));
            second += (int16_t)v * (before >> 16) + (uint32_t)(high(v) * (int16_t)x);
            before = x;
        }
        f->turn[0] = r[0];
        f->turn[1] = r[1];
        r[0] += (int32_t)first >> f->scale;
        const int32_t x = clip16(r[0]), s = sign(x) * f->unit;
        const uint32_t t = f->sum + f->sign * x;
        // t[n-m] is in the pair of the newest sample n - m + 2 or n - m + 1.
        uint32_t near = n == 16 ? sums[1] : sums[n / 16 - 2];
        second += (int16_t)c[0] * x + sign(f->turn[0]) * (8 * t - 6 * near - sums[n / 8 - 2] - sums[n - 2]);
        r[1] += (int32_t)second >> f->scale;
        const int32_t y = clip16(r[1]);
        const int32_t a = f->sign + f->older * 65536, b = s + f->sign * 65536;

        int32_t *p = f->head;
        if (p == f->base)
        {
            p += size - n;
            for (int k = 0; k < 5; k++) memcpy(p + k * size, f->base + k * size, n * 4);
        }
        f->head = p -= 2;
        const int32_t moves[4] = {a + b, a - b, a, b};
        for (int k = 0; k < 4; k++, p += size)
        {
            p[0] = (y & 0xffff) | x * 65536;
            p[1] = moves[k];
        }
        p[0] = t;
        p[1] = f->sum = t + s * y;
        f->older = s;
        f->sign = sign(y) * f->unit;
    }
}
#endif

void lms_run(lms_t *f, int32_t *r, uint32_t n)
{
    f->steps = (f->steps + n) % f->order;
    if (f->pairs) run_pairs(f, r, n);
#ifdef __arm__
    else if (f->order == 8 && f->scale) wma_lms_wide8(f, r, n);
    else if (f->order == 16 && f->scale) wma_lms_wide16(f, r, n);
    else if (f->order == 32 && f->scale) wma_lms_wide32(f, r, n);
    else if (f->order == 64 && f->scale) wma_lms_wide64(f, r, n);
#endif
    else run_plain(f, r, n);
}
