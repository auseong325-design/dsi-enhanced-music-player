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

/* DSi music player, 2026-12-23: the adaptive filters of wmalosslessdec.c and
 * lossless_audiodsp.c of FFmpeg n8.0.1 with the same results and another layout.
 *
 * A filter predicts a sample from the ones before it, then moves each
 * coefficient by the sign of the older sample it belongs to, scaled by age:
 * 8 for the newest order / 16 samples, 2 up to order / 8, then 1. Whether it
 * moves up or down is the sign of the residue. FFmpeg keeps coefficients in 16
 * bits. Here they do not wrap, but in real files they stay below 4000. */
#ifndef WMA_LMS_H__
#define WMA_LMS_H__

#include <stdbool.h>
#include <stdint.h>

enum { LMS_MAX = 8, LMS_ORDER = 256, LMS_WORDS = 5 * LMS_ORDER + 128 };

typedef struct {
    int32_t *coef;
    int32_t *head;          // The newest entry of the history
    uint32_t order, scale;
    int32_t unit;           // Of the signs in the history: 2, or 1 after lms_slow()
    int32_t older, sign;    // Signs of the last two samples, times unit
    int32_t sum;
    int32_t turn[2];        // Residues whose moves are still to be done
    bool pairs;             // Layout, see lms.c
    int32_t *base;          // Start of the history
    int32_t top;            // Largest sample in the history
    uint32_t steps;         // Modulo the order
    int32_t *memory;        // LMS_WORDS
} lms_t;

// An empty filter for samples of so many bits. order: a multiple of 8.
void lms_reset(lms_t *f, uint32_t order, unsigned bits);
// Sets a coefficient of an empty filter.
void lms_coef(lms_t *f, uint32_t i, int16_t v);
// Halves the speed. all: as version 3 of the codec does it.
void lms_slow(lms_t *f, bool all);
// What a filter takes in other memory: its arrays, which start at a multiple of
// align, and its coefficients.
typedef struct { uint32_t arrays, coefs, align; } lms_size_t;
lms_size_t lms_size(const lms_t *f);
void lms_move(lms_t *f, void *arrays, void *coefs);
// Turns residues into samples. n is even.
void lms_run(lms_t *f, int32_t *r, uint32_t n);

#endif
