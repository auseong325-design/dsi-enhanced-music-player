/* Extended Module Player
 * Copyright (C) 1996-2024 Claudio Matsuoka and Hipolito Carraro Jr
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "../common.h"
#include "loader.h"

#ifndef LIBXMP_CORE_PLAYER
/*
 * From the Audio File Formats (version 2.5)
 * Submitted-by: Guido van Rossum <guido@cwi.nl>
 * Last-modified: 27-Aug-1992
 *
 * The Acorn Archimedes uses a variation on U-LAW with the bit order
 * reversed and the sign bit in bit 0.  Being a 'minority' architecture,
 * Arc owners are quite adept at converting sound/image formats from
 * other machines, and it is unlikely that you'll ever encounter sound in
 * one of the Arc's own formats (there are several).
 */
static const int8 vdic_table[128] = {
	/*   0 */	  0,   0,   0,   0,   0,   0,   0,   0,
	/*   8 */	  0,   0,   0,   0,   0,   0,   0,   0,
	/*  16 */	  0,   0,   0,   0,   0,   0,   0,   0,
	/*  24 */	  1,   1,   1,   1,   1,   1,   1,   1,
	/*  32 */	  1,   1,   1,   1,   2,   2,   2,   2,
	/*  40 */	  2,   2,   2,   2,   3,   3,   3,   3,
	/*  48 */	  3,   3,   4,   4,   4,   4,   5,   5,
	/*  56 */	  5,   5,   6,   6,   6,   6,   7,   7,
	/*  64 */	  7,   8,   8,   9,   9,  10,  10,  11,
	/*  72 */	 11,  12,  12,  13,  13,  14,  14,  15,
	/*  80 */	 15,  16,  17,  18,  19,  20,  21,  22,
	/*  88 */	 23,  24,  25,  26,  27,  28,  29,  30,
	/*  96 */	 31,  33,  34,  36,  38,  40,  42,  44,
	/* 104 */	 46,  48,  50,  52,  54,  56,  58,  60,
	/* 112 */	 62,  65,  68,  72,  77,  80,  84,  91,
	/* 120 */	 95,  98, 103, 109, 114, 120, 126, 127
};

/* Convert 7 bit samples to 8 bit */
static void convert_7bit_to_8bit(uint8 *p, int l)
{
	for (; l--; p++) {
		*p <<= 1;
	}
}

/* Convert Archimedes VIDC samples to linear */
static void convert_vidc_to_linear(uint8 *p, int l)
{
	int i;
	int8 amp;
	uint8 x;

	for (i = 0; i < l; i++) {
		x = p[i];
		amp = vdic_table[x >> 1];
		p[i] = (uint8)((x & 0x01) ? -amp : amp);
	}
}

static void adpcm4_decoder(uint8 *inp, uint8 *outp, char *tab, int len)
{
	char delta = 0;
	uint8 b0, b1;
	int i;

	len = (len + 1) / 2;

	for (i = 0; i < len; i++) {
		b0 = *inp;
		b1 = *inp++ >> 4;
		delta += tab[b0 & 0x0f];
		*outp++ = delta;
		delta += tab[b1 & 0x0f];
		*outp++ = delta;
	}
}
#endif

/* Convert differential to absolute sample data */
static void convert_delta(uint8 *p, int frames, int is_16bit, int channels)
{
	uint16 *w = (uint16 *)p;
	uint16 absval;
	int chn, i;

	if (is_16bit) {
		for (chn = 0; chn < channels; chn++) {
			absval = 0;
			for (i = 0; i < frames; i++) {
				absval = *w + absval;
				*w++ = absval;
			}
		}
	} else {
		for (chn = 0; chn < channels; chn++) {
			absval = 0;
			for (i = 0; i < frames; i++) {
				absval = *p + absval;
				*p++ = (uint8) absval;
			}
		}
	}
}

/* The right half holds the difference to the left one */
static void add_left(uint8 *p, int frames, int is_16bit)
{
	uint16 *w = (uint16 *)p;
	int i;

	for (i = 0; i < frames; i++) {
		if (is_16bit)
			w[frames + i] += w[i];
		else
			p[frames + i] += p[i];
	}
}

/* Convert signed to unsigned sample data */
static void convert_signal(uint8 *p, int l, int r)
{
	uint16 *w = (uint16 *)p;

	if (r) {
		for (; l--; w++)
			*w += 0x8000;
	} else {
		for (; l--; p++)
			*p += (unsigned char)0x80;
	}
}

/* Convert little-endian 16 bit samples to big-endian */
static void convert_endian(uint8 *p, int l)
{
	uint8 b;
	int i;

	for (i = 0; i < l; i++) {
		b = p[0];
		p[0] = p[1];
		p[1] = b;
		p += 2;
	}
}

/* Repeats the first and last value outside of a sample. */
static void add_guard(uint8 *data, int len, int is_16bit)
{
	int i;

	for (i = 1; i <= SAMPLE_GUARD; i++) {
		if (is_16bit) {
			int16 *p = (int16 *)data;
			p[-i] = p[0];
			p[len - 1 + i] = p[len - 1];
		} else {
			data[-i] = data[0];
			data[len - 1 + i] = data[len - 1];
		}
	}
}

/* 16 to 8 bits, with room and all */
static void shrink(struct xmp_sample *xxs, int count)
{
	int16 *from = (int16 *)xxs->data - SAMPLE_GUARD;
	int8 *to = (int8 *)from;
	void *data;
	int i;

	for (i = 0; i < count; i++) {
		int v = (from[i] + 128) >> 8;
		to[i] = MIN(v, 127);
	}
	data = realloc(to, count);
	xxs->data = (unsigned char *)(data ? data : to) + SAMPLE_GUARD;
	xxs->flg &= ~XMP_SAMPLE_16BIT;
}

/* Interleaved stereo to one plane per channel */
static int split_stereo(struct xmp_sample *xxs, int plane)
{
	int is_16bit = !!(xxs->flg & XMP_SAMPLE_16BIT);
	int i;
	uint8 *right = (uint8 *)malloc(plane);

	if (right == NULL)
		return -1;
	if (is_16bit) {
		int16 *p = (int16 *)xxs->data;
		for (i = 0; i < xxs->len; i++) {
			((int16 *)right)[i] = p[i * 2 + 1];
			p[i] = p[i * 2];
		}
	} else {
		uint8 *p = xxs->data;
		for (i = 0; i < xxs->len; i++) {
			right[i] = p[i * 2 + 1];
			p[i] = p[i * 2];
		}
	}
	memcpy(xxs->data + ((xxs->len + 2 * SAMPLE_GUARD) << is_16bit), right, plane);
	free(right);
	return 0;
}

int libxmp_load_sample(struct module_data *m, HIO_HANDLE *f, int flags, struct xmp_sample *xxs, const void *buffer)
{
	unsigned char *dest;
	int channels = 1;
	int framelen;
	int bytelen, plane, guard;
	int is_16bit = !!(xxs->flg & XMP_SAMPLE_16BIT);

#ifndef LIBXMP_CORE_PLAYER
	/* Adlib FM patches */
	if (flags & SAMPLE_FLAG_ADLIB) {
		return 0;
	}
#endif

	/* Empty or invalid samples
	 */
	if (xxs->len <= 0) {
		return 0;
	}

	/* Skip sample loading
	 * FIXME: fails for ADPCM samples
	 *
	 * + Sanity check: skip huge samples (likely corrupt module)
	 */
	if (xxs->len > MAX_SAMPLE_SIZE || (m && m->smpctl & XMP_SMPCTL_SKIP)) {
		if (~flags & SAMPLE_FLAG_NOLOAD) {
			/* coverity[check_return] */
			hio_seek(f, xxs->len, SEEK_CUR);
		}
		return 0;
	}

	/* Patches with samples
	 * Allocate extra sample for interpolation.
	 */
	bytelen = xxs->len;
	framelen = 1;

	if (xxs->flg & XMP_SAMPLE_16BIT) {
		bytelen *= 2;
		framelen *= 2;
	}
	if (xxs->flg & XMP_SAMPLE_STEREO) {
		bytelen *= 2;
		framelen *= 2;
		channels = 2;
	}

	/* If this sample starts at or after EOF, skip it entirely.
	 */
	if (~flags & SAMPLE_FLAG_NOLOAD) {
		long file_pos, file_len;
		long remaining = 0;
		long over = 0;
		if (!f) {
			return 0;
		}
		file_pos = hio_tell(f);
		file_len = hio_size(f);
		if (file_pos >= file_len) {
			D_(D_WARN "ignoring sample at EOF");
			return 0;
		}
		/* If this sample goes past EOF, truncate it. */
		remaining = file_len - file_pos;
#ifndef LIBXMP_CORE_PLAYER
		if (flags & SAMPLE_FLAG_ADPCM) {
			long bound = 16 + ((bytelen + 1) >> 1);
			if (remaining < 16) {
				D_(D_WARN "ignoring truncated ADPCM sample");
				return 0;
			}
			if (bound > remaining) {
				over = bound - remaining;
				bytelen = (remaining - 16) << 1;
			}
		} else
#endif
		if (bytelen > remaining) {
			over = bytelen - remaining;
			bytelen = remaining;
		}

		if (over) {
			D_(D_WARN "sample would extend %ld bytes past EOF; truncating to %ld",
				over, remaining);

			/* Trim extra bytes non-aligned to sample frame. */
			bytelen -= bytelen & (framelen - 1);

			xxs->len = bytelen;
			if (xxs->flg & XMP_SAMPLE_16BIT)
				xxs->len >>= 1;
			if (xxs->flg & XMP_SAMPLE_STEREO)
				xxs->len >>= 1;
		}
	}

	/* Loop parameters sanity check
	 */
	if (xxs->lps < 0) {
		xxs->lps = 0;
	}
	if (xxs->lpe > xxs->len) {
		xxs->lpe = xxs->len;
	}
	if (xxs->lps >= xxs->len || xxs->lps >= xxs->lpe) {
		xxs->lps = xxs->lpe = 0;
		xxs->flg &= ~(XMP_SAMPLE_LOOP | XMP_SAMPLE_LOOP_BIDIR);
	}

	/* Disable bidirectional loop flag if sample is not looped
	 */
	if (xxs->flg & XMP_SAMPLE_LOOP_BIDIR) {
		if (~xxs->flg & XMP_SAMPLE_LOOP)
			xxs->flg &= ~XMP_SAMPLE_LOOP_BIDIR;
	}
	if (xxs->flg & XMP_SAMPLE_SLOOP_BIDIR) {
		if (~xxs->flg & XMP_SAMPLE_SLOOP)
			xxs->flg &= ~XMP_SAMPLE_SLOOP_BIDIR;
	}

	/* The halves of a stereo sample are separate planes, each with room for
	 * the interpolation at both ends. */
	plane = bytelen / channels;
	guard = SAMPLE_GUARD << is_16bit;
	if (m) {
		m->sample_limit -= is_16bit && (m->smpctl & XMP_SMPCTL_8BIT) ? bytelen / 2 : bytelen;
		if (m->sample_limit < 0) {
			return -1;
		}
	}
	xxs->data = (unsigned char *) malloc((plane + 2 * guard) * channels);
	if (xxs->data == NULL) {
		return -1;
	}
	xxs->data += guard;
	dest = xxs->data;

	if (flags & SAMPLE_FLAG_NOLOAD) {
		memcpy(dest, buffer, bytelen);
	} else
#ifndef LIBXMP_CORE_PLAYER
	if (flags & SAMPLE_FLAG_ADPCM) {
		int x2 = (bytelen + 1) >> 1;
		char table[16];

		if (hio_read(table, 1, 16, f) != 16) {
			goto err;
		}
		if (hio_read(dest + bytelen - x2, 1, x2, f) != x2) {
			goto err;
		}
		adpcm4_decoder((uint8 *)dest + bytelen - x2,
			       (uint8 *)dest, table, bytelen);
	} else
#endif
	{
		int x = hio_read(dest, 1, bytelen, f);
		if (x != bytelen) {
			D_(D_WARN "short read (%d) in sample load", x - bytelen);
			memset(dest + x, 0, bytelen - x);
		}
	}

#ifndef LIBXMP_CORE_PLAYER
	if (flags & SAMPLE_FLAG_7BIT) {
		convert_7bit_to_8bit(dest, xxs->len * channels);
	}
#endif

	/* Fix endianism if needed */
	if (is_16bit && (flags & SAMPLE_FLAG_BIGEND)) {
		convert_endian(dest, xxs->len * channels);
	}

	/* Convert delta samples */
	if (flags & SAMPLE_FLAG_DIFF) {
		convert_delta(dest, xxs->len, is_16bit, channels);
	} else if (flags & SAMPLE_FLAG_8BDIFF) {
		convert_delta(dest, xxs->len << is_16bit, 0, channels);
	}

	if (channels == 2 && flags & SAMPLE_FLAG_SIDE) {
		add_left(dest, xxs->len, is_16bit);
	}

	/* Convert samples to signed */
	if (flags & SAMPLE_FLAG_UNS) {
		convert_signal(dest, xxs->len * channels, is_16bit);
	}

#ifndef LIBXMP_CORE_PLAYER
	if (flags & SAMPLE_FLAG_VIDC) {
		convert_vidc_to_linear(dest, xxs->len * channels);
	}
#endif

	/* Check for full loop samples */
	if (flags & SAMPLE_FLAG_FULLREP) {
	    if (xxs->lps == 0 && xxs->len > xxs->lpe)
		xxs->flg |= XMP_SAMPLE_LOOP_FULL;
	}

	if (channels == 2) {
		/* Move the right half behind the room of the left one. */
		if (flags & SAMPLE_FLAG_INTERLEAVED) {
			if (split_stereo(xxs, plane) < 0) {
				goto err;
			}
		} else {
			memmove(dest + plane + 2 * guard, dest + plane, plane);
		}
		add_guard(dest + plane + 2 * guard, xxs->len, is_16bit);
	}
	add_guard(dest, xxs->len, is_16bit);
	if (is_16bit && m && (m->smpctl & XMP_SMPCTL_8BIT)) {
		shrink(xxs, (plane / 2 + 2 * SAMPLE_GUARD) * channels);
	}
	return 0;

    err:
	libxmp_free_sample(xxs);
	return -1;
}

void libxmp_free_sample(struct xmp_sample *s)
{
	if (s->data) {
		free(s->data - (s->flg & XMP_SAMPLE_16BIT ? 2 * SAMPLE_GUARD : SAMPLE_GUARD));
		s->data = NULL;		/* prevent double free in PCM load error */
	}
}
