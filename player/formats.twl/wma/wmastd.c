/*
 * WMA compatible decoder
 * Copyright (c) 2002 The FFmpeg Project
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

/* DSi music player, 2026-12-23: Windows Media Audio 1 and 2 after wma.c and
 * wmadec.c of FFmpeg n8.0.1, rewritten for fixed point. Exponents stay
 * logarithmic per band, coefficients are scaled while they are read, each block
 * joins the last one in place, damaged frames are muted and keep their place. */
#include <stdlib.h>
#include <string.h>
#include "bits.h"
#include "mdct.h"
#include "num.h"
#include "wma.h"
#include "wmadata.h"

static const int32_t atten[156] = {     // 10^(-i/16) in Q31
    2147483647, 1859644224, 1610385552, 1394536435, 1207618800, 1045754797, 905586346, 784205467, 679093957,
    588071139, 509248626, 440991142, 381882595, 330696703, 286371547, 247987543, 214748365, 185964422,
    161038555, 139453644, 120761880, 104575480, 90558635, 78420547, 67909396, 58807114, 50924863,
    44099114, 38188260, 33069670, 28637155, 24798754, 21474836, 18596442, 16103856, 13945364,
    12076188, 10457548, 9055863, 7842055, 6790940, 5880711, 5092486, 4409911, 3818826,
    3306967, 2863715, 2479875, 2147484, 1859644, 1610386, 1394536, 1207619, 1045755,
    905586, 784205, 679094, 588071, 509249, 440991, 381883, 330697, 286372,
    247988, 214748, 185964, 161039, 139454, 120762, 104575, 90559, 78421,
    67909, 58807, 50925, 44099, 38188, 33070, 28637, 24799, 21475,
    18596, 16104, 13945, 12076, 10458, 9056, 7842, 6791, 5881,
    5092, 4410, 3819, 3307, 2864, 2480, 2147, 1860, 1610,
    1395, 1208, 1046, 906, 784, 679, 588, 509, 441,
    382, 331, 286, 248, 215, 186, 161, 139, 121,
    105, 91, 78, 68, 59, 51, 44, 38, 33,
    29, 25, 21, 19, 16, 14, 12, 10, 9,
    8, 7, 6, 5, 4, 4, 3, 3, 2,
    2, 2, 2, 1, 1, 1, 1, 1, 1,
    1, 1, 0,
};
static const uint32_t fourth[129] = {   // (1 + i/128)^(-1/4) in Q32
    4294967295u, 4286619410u, 4278352024u, 4270163753u, 4262053244u, 4254019178u, 4246060267u, 4238175256u, 4230362918u,
    4222622056u, 4214951503u, 4207350117u, 4199816783u, 4192350413u, 4184949942u, 4177614331u, 4170342564u, 4163133647u,
    4155986611u, 4148900504u, 4141874398u, 4134907385u, 4127998577u, 4121147103u, 4114352114u, 4107612776u, 4100928274u,
    4094297810u, 4087720604u, 4081195889u, 4074722918u, 4068300954u, 4061929281u, 4055607193u, 4049334000u, 4043109025u,
    4036931606u, 4030801093u, 4024716847u, 4018678245u, 4012684674u, 4006735533u, 4000830232u, 3994968194u, 3989148852u,
    3983371648u, 3977636036u, 3971941482u, 3966287459u, 3960673449u, 3955098948u, 3949563457u, 3944066486u, 3938607558u,
    3933186199u, 3927801948u, 3922454350u, 3917142957u, 3911867332u, 3906627043u, 3901421665u, 3896250783u, 3891113988u,
    3886010877u, 3880941054u, 3875904131u, 3870899725u, 3865927461u, 3860986969u, 3856077884u, 3851199851u, 3846352516u,
    3841535534u, 3836748565u, 3831991273u, 3827263329u, 3822564408u, 3817894193u, 3813252367u, 3808638624u, 3804052657u,
    3799494167u, 3794962860u, 3790458445u, 3785980637u, 3781529152u, 3777103716u, 3772704053u, 3768329896u, 3763980980u,
    3759657043u, 3755357828u, 3751083083u, 3746832557u, 3742606005u, 3738403184u, 3734223856u, 3730067785u, 3725934740u,
    3721824491u, 3717736814u, 3713671486u, 3709628288u, 3705607005u, 3701607423u, 3697629333u, 3693672528u, 3689736803u,
    3685821957u, 3681927792u, 3678054112u, 3674200724u, 3670367437u, 3666554063u, 3662760417u, 3658986316u, 3655231579u,
    3651496028u, 3647779488u, 3644081785u, 3640402747u, 3636742207u, 3633099997u, 3629475953u, 3625869911u, 3622281713u,
    3618711199u, 3615158214u, 3611622603u,
};
static const uint32_t quarter[4] = {4294967295u, 3611622603u, 3037000500u, 2553802834u};      // 2^(-i/4) in Q32

enum { MIN_BITS = 7, SIZES = 5, BANDS = 25, HIGH_BANDS = 16, LSP = 10, NOISE = 8192, HELD = 16384 };
// coefficients are samples of 16 bits with 14 bits of fraction, blocks have 12
enum { COEF_FRACTION = 14, LEVEL_SHIFT = 17, NOISE_SHIFT = 22 };    // Fraction bits

typedef struct {
    uint16_t end;           // First coefficient behind the band
    int32_t gain;
} band_t;

typedef struct {
    uint8_t version, channels, frame_bits, sizes, size_bits, offset_bits;
    bool scale_codes, reservoir, variable, noisy;
    uint8_t first;                          // First coded coefficient
    uint8_t bands[SIZES], high_bands[SIZES];
    uint16_t band[SIZES][BANDS], high_band[SIZES][HIGH_BANDS];
    uint16_t end[SIZES], high_start[SIZES];
    vlc_t *coef_codes[2], *scale_code_table, *gain_codes;
    mdct_t mdct;
    int32_t *noise;                         // Q22
    uint32_t noise_scale;                   // 1 / its level
    int32_t *cosine;                        // Q28, for the LSP curve
    int32_t *memory;

    // Stream
    uint32_t *words, *held;
    uint32_t held_from, held_bits, held_room;   // Bits from held_from to held_bits, room in bytes
    enum { NOTHING, WAITING, UNKNOWN, BROKEN } keep;    // What held[] has of the next frame
    bits_t b;
    uint32_t todo;                          // Frames left in the block
    bool spanning, mute, start;
    bool reset;                             // The next frame tells all three block sizes
    uint32_t noise_at;

    // Frame
    int32_t *coef[2], *out[2];
    int32_t *curve[2];                      // Exponents per coefficient, Q31 of the largest
    uint8_t exponent[2][BANDS], largest[2], exponent_size[2];
    bool ready[2];
    bool hollow;                            // A channel without exponents
    uint8_t last_bits, bits, next_bits;     // Block sizes
    uint8_t fade_bits;                      // Overlap that the last block expects
} std_t;

static uint32_t coef_value(const void *arg, unsigned i)
{
    const uint16_t *const *t = arg;
    unsigned symbol = t[0][i], level = 1;
    if (symbol < 2) return symbol << 12;
    symbol -= 2;
    for (const uint16_t *runs = t[1]; symbol >= *runs; runs++, level++) symbol -= *runs;
    return symbol << 12 | level;
}
static uint32_t byte_value(const void *arg, unsigned i) { return ((const uint8_t *)arg)[i]; }

// Band widths for each block size.
static void set_bands(std_t *s, uint32_t rate, unsigned high_percent)
{
    unsigned frame = 1u << s->frame_bits;
    for (int k = 0; k < s->sizes; k++)
    {
        unsigned n = frame >> k, count = 0, last = 0;
        int a = s->frame_bits - MIN_BITS - k;
        const uint8_t *table = NULL;
        if (s->version == 2 && a < 3)
            table = rate >= 44100 ? exponent_band_44100[a] : rate >= 32000 ? exponent_band_32000[a] :
                    rate >= 22050 ? exponent_band_22050[a] : NULL;
        if (table)
            for (count = 0; count < table[0]; count++) s->band[k][count] = table[count + 1];
        else
            for (int i = 0; i < BANDS && last < n; i++)
            {
                unsigned at = n * 2 * critical_freqs[i];
                at = s->version == 1 ? (at + rate / 2) / rate : (at + rate * 2) / (4 * rate) * 4;
                if (at > n || i == BANDS - 1) at = n;
                if (at > last || s->version == 1) s->band[k][count++] = at - last;
                last = at;
            }
        s->bands[k] = count;
        s->end[k] = (frame - frame * 9 / 100) >> k;
        s->high_start[k] = (n * high_percent * 2 + 100) / 200;
        unsigned at = 0, high = 0;
        for (unsigned i = 0; i < count; i++)
        {
            unsigned from = at, to = at += s->band[k][i];
            if (from < s->high_start[k]) from = s->high_start[k];
            if (to > s->end[k]) to = s->end[k];
            if (to > from && high < HIGH_BANDS) s->high_band[k][high++] = to - from;
        }
        s->high_bands[k] = high;
    }
}

static void std_close(wma_t *w)
{
    std_t *s = w->state;
    if (!s) return;
    free(s->coef_codes[0]);
    free(s->coef_codes[1]);
    free(s->scale_code_table);
    free(s->gain_codes);
    free(s->noise);
    free(s->memory);
    mdct_close(&s->mdct);
    free(s);
    w->state = NULL;
}

static bool std_open(wma_t *w)
{
    const asf_stream_t *f = &w->asf.s;
    const uint32_t rate = f->rate, bit_rate = f->bytes * 8;
    if (rate < 6000 || rate > 50000 || f->channels < 1 || f->channels > 2 || !bit_rate || bit_rate > 2000000 || f->block < 16)
        return wma_fail(w, "Unknown WMA variant");
    std_t *s = w->state = calloc(1, sizeof(*s));
    if (!s) return wma_fail(w, "Out of memory");
    s->version = f->tag == WMA_V1 ? 1 : 2;
    s->channels = f->channels;
    unsigned flags = s->version == 1 ? f->extra_size >= 4 ? le16(f->extra + 2) : 0 : f->extra_size >= 6 ? le16(f->extra + 4) : 0;
    s->scale_codes = flags & 1;
    s->reservoir = flags & 2;
    // Some files with these flags have blocks of one size.
    s->variable = (flags & 4) && !(s->version == 2 && f->extra_size >= 8 && flags == 13);
    s->frame_bits = rate <= 16000 ? 9 : rate <= 22050 || (rate <= 32000 && s->version == 1) ? 10 : 11;
    s->sizes = 1;
    if (s->variable)
    {
        int n = (flags >> 3 & 3) + (bit_rate / s->channels >= 32000 ? 3 : 1), most = s->frame_bits - MIN_BITS;
        s->sizes = (n < most ? n : most) + 1;
        s->size_bits = 32 - __builtin_clz(s->sizes - 1);
    }
    w->frame_len = 1u << s->frame_bits;
    w->latency = 2 * w->frame_len;
    w->reservoir = s->reservoir;
    // Without a reservoir only the first block tells its size, the others are
    // told by the one before.
    w->chained = !s->reservoir && s->sizes > 1;
    w->bits = 24;
    // Bits of the offset field: log2 of the bytes per frame.
    uint32_t load = 8 * s->channels * rate;
    uint32_t bytes = (((uint64_t)bit_rate << (s->frame_bits + 1)) + load) / (2 * load);
    s->offset_bits = (bytes ? 31 - __builtin_clz(bytes) : 0) + 5;
    if (s->offset_bits > 25) return wma_fail(w, "Unknown WMA variant");
    if (w->asf.d->probing) return true;

    // Bits per sample decide on the noise and on the code books.
    uint64_t milli = (uint64_t)bit_rate * 1000;
    uint32_t samples = s->channels * rate, stereo = s->channels == 2 ? 16 : 10;
#define BPS(limit) (milli >= (uint64_t)(limit) * samples)               // Thousandths
#define BPS1(limit) (milli * stereo >= (uint64_t)(limit) * 10 * samples)    // Same, 1.6 times for stereo
    uint32_t group = rate;
    if (s->version == 2)
        group = rate >= 44100 ? 44100 : rate >= 22050 ? 22050 : rate >= 16000 ? 16000 : rate >= 11025 ? 11025 : rate >= 8000 ? 8000 : rate;
    unsigned high = 100;
    s->noisy = true;
    if (group == 44100)
    {
        if (BPS1(610)) s->noisy = false;
        else high = 40;
    }
    else if (group == 22050)
    {
        if (BPS1(1160)) s->noisy = false;
        else high = BPS1(720) ? 70 : 60;
    }
    else if (group == 16000) high = milli > 500ull * samples ? 50 : 30;
    else if (group == 11025) high = 70;
    else if (group == 8000)
    {
        if (milli <= 625ull * samples) high = 50;
        else if (milli > 750ull * samples) s->noisy = false;
        else high = 65;
    }
    else high = BPS(800) ? 75 : BPS(600) ? 60 : 50;
    int book = rate < 32000 || BPS1(1160) ? 2 : BPS1(720) ? 1 : 0;
    s->first = s->version == 1 ? 3 : 0;
    set_bands(s, rate, high);

    static const struct { const uint16_t *symbols, *levels; const uint8_t *lens; uint16_t n; } books[6] = {
#define BOOK(k) {coef##k##_symbols, levels##k, coef##k##_lens, sizeof(coef##k##_lens)}
        BOOK(0), BOOK(1), BOOK(2), BOOK(3), BOOK(4), BOOK(5)
    };
    for (int k = 0; k < 2; k++)
    {
        const uint16_t *arg[2] = {books[book * 2 + k].symbols, books[book * 2 + k].levels};
        s->coef_codes[k] = vlc_build(books[book * 2 + k].lens, books[book * 2 + k].n, coef_value, arg);
        if (!s->coef_codes[k]) return wma_fail(w, "Out of memory");
    }
    if (s->scale_codes) s->scale_code_table = vlc_build(scale_lens, sizeof(scale_lens), byte_value, scale_values);
    if (s->noisy) s->gain_codes = vlc_build(hgain_lens, sizeof(hgain_lens), byte_value, hgain_values);
    if ((s->scale_codes && !s->scale_code_table) || (s->noisy && !s->gain_codes) ||
        !mdct_open(&s->mdct, s->frame_bits - s->sizes + 1, s->frame_bits)) return wma_fail(w, "Out of memory");

    uint32_t n = w->frame_len, words = (f->block + 3) / 4 + BITS_PAD;
    s->held_room = HELD + 2 * f->block;
    bool curves = s->noisy || !s->scale_codes;
    uint32_t total = words + s->held_room / 4 + 2 * BITS_PAD + s->channels * (n + n + n / 2 + (curves ? n : 0)) +
                     (s->scale_codes ? 0 : n);
    int32_t *p = s->memory = calloc(total, 4);
    if (!p) return wma_fail(w, "Out of memory");
    s->words = (uint32_t *)p;
    s->held = s->words + words;
    p += words + s->held_room / 4 + 2 * BITS_PAD;
    for (int ch = 0; ch < s->channels; ch++)
    {
        s->coef[ch] = p;
        s->out[ch] = p + n;
        p += n * 2 + n / 2;
        if (curves) s->curve[ch] = p, p += n;
        w->out[ch] = s->out[ch];
    }
    if (!s->scale_codes)
    {
        s->cosine = p;
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t c, sine;
            mdct_turn(i << (31 - s->frame_bits), &c, &sine);
            p[i] = c >> 2;
        }
    }
    if (s->noisy)
    {
        s->noise = malloc(NOISE * 4);
        if (!s->noise) return wma_fail(w, "Out of memory");
        // sqrt(3) 0.02 or 0.04 in Q22, of a random number in Q31. Negative
        // like all coefficients here (read_coefs).
        int32_t level = s->scale_codes ? -145296 : -290593;
        s->noise_scale = s->scale_codes ? 50 : 25;
        uint32_t seed = 1;
        for (int i = 0; i < NOISE; i++)
        {
            seed = seed * 314159 + 1;
            s->noise[i] = ((int64_t)(int32_t)seed * level + (1 << 30)) >> 31;
        }
    }
    return true;
}

static void std_jump(wma_t *w, bool start)
{
    std_t *s = w->state;
    s->keep = start ? NOTHING : UNKNOWN;
    s->todo = 0;
    s->start = true;
    s->mute = s->spanning = false;
    s->ready[0] = s->ready[1] = false;
    s->last_bits = s->bits = s->next_bits = s->fade_bits = s->frame_bits;
    for (int ch = 0; ch < s->channels; ch++) memset(s->out[ch], 0, (w->frame_len + w->frame_len / 2) * 4);
}

// The rest of the block belongs to the next frame.
static void hold(std_t *s)
{
    // Version 1 aligns to bytes: keep the place in the byte.
    uint32_t n = bits_left(&s->b);
    s->held_from = s->b.pos & 7;
    s->held_bits = s->held_from + n;
    bits_copy(s->held, s->held_from, &s->b, n);
    s->keep = n ? WAITING : NOTHING;
}

// The end of an earlier frame counts, even if no bits of it were left. Real
// encoders let the last frame of each block end in the next one.
static int std_count(const wma_t *w, const uint8_t *data) { return w->reservoir ? data[0] & 15 : 1; }

static void std_block(wma_t *w, const uint8_t *data, bool lost)
{
    std_t *s = w->state;
    s->mute = s->spanning = false;
    w->lead = 0;
    if (!data)      // The second half of the last frame
    {
        s->mute = true;
        s->todo = 1;
        return;
    }
    uint32_t bytes = w->asf.s.block;
    memcpy(s->words, data, bytes);
    bits_swap(s->words, bytes);
    s->b = (bits_t){s->words, 0, bytes * 8};
    if (!s->reservoir)
    {
        s->reset = s->start;
        s->start = false;
        s->todo = 1;
        return;
    }
    if (lost && s->keep != UNKNOWN) s->keep = BROKEN;
    bits_skip(&s->b, 4);
    unsigned frames = bits_get(&s->b, 4);
    if (!frames)
    {
        // All of it belongs to a frame that goes on in the next block.
        uint32_t n = bits_left(&s->b);
        if (s->keep == WAITING && s->held_bits + n <= s->held_room * 8)
        {
            bits_copy(s->held, s->held_bits, &s->b, n);
            s->held_bits += n;
        }
        else if (s->keep == WAITING) s->keep = BROKEN;
        return;
    }
    uint32_t n = bits_get(&s->b, s->offset_bits);
    bool bad = n > bits_left(&s->b);
    if (s->keep == WAITING && !bad && s->held_bits + n <= s->held_room * 8)
    {
        bits_copy(s->held, s->held_bits, &s->b, n);
        s->held_bits += n;
        // reset stays as it is: the frame begins like the one before it ended,
        // unless it is the first of the last block.
        s->spanning = true;
        s->todo = frames;
        return;
    }
    if (s->keep == NOTHING || s->keep == UNKNOWN) frames--;
    if (s->keep == UNKNOWN) w->lead = 1;
    s->todo = frames;
    if (bad)
    {
        s->mute = true;
        s->keep = BROKEN;
        wma_bad(w);
        return;
    }
    bits_skip(&s->b, n);
    s->reset = true;
    if (s->keep == WAITING || s->keep == BROKEN)    // One frame is gone
    {
        s->spanning = true;
        s->held_bits = 0;
    }
    if (!s->todo) hold(s);
}

// Exponents of one channel for blocks of size k, as steps of 1/16 decade.
static bool read_scales(std_t *s, bits_t *b, int ch, int k)
{
    uint8_t *e = s->exponent[ch];
    int last = 36, top = -60;
    unsigned i = 0, n = s->bands[k];
    if (s->version == 1)
    {
        last = top = bits_get(b, 5) + 10;
        e[i++] = last + 60;
    }
    for (; i < n; i++)
    {
        last += (int)vlc_get(s->scale_code_table, b) - 60;
        if (last < -60 || last > 95) return false;
        if (last > top) top = last;
        e[i] = last + 60;
    }
    if (bits_over(b)) return false;
    s->largest[ch] = top + 60;
    if (s->noisy)
    {
        int32_t *curve = s->curve[ch];
        for (i = 0; i < n; i++)
        {
            int32_t v = atten[top + 60 - e[i]];
            for (unsigned c = s->band[k][i]; c; c--) *curve++ = v;
        }
    }
    return true;
}

// A product of five distances to line spectral frequencies.
static num_t distances(const int32_t *lsp, int32_t w)
{
    num_t p = {1u << 31, 0};        // 1/2
    for (int j = 0; j < LSP; j += 2)
    {
        int32_t d = w - lsp[j];
        uint32_t a = d < 0 ? -d : d;
        if (!a) return (num_t){0, -1000};
        int up = __builtin_clz(a);
        uint64_t m = (uint64_t)p.m * (a << up);
        p.x += 4 - up;
        if (!(m >> 63)) m <<= 1, p.x--;
        p.m = m >> 32;
    }
    return p;
}

static void read_lsp(std_t *s, bits_t *b, int ch, int k)
{
    int32_t lsp[LSP], *curve = s->curve[ch];
    for (int i = 0; i < LSP; i++) lsp[i] = lsp_codebook[i][bits_get(b, i == 0 || i >= 8 ? 3 : 4)];
    unsigned n = 1u << (s->frame_bits - k);
    // First the curve as 26 bits and an exponent, then relative to its top.
    num_t top = {0, -1000};
    for (unsigned i = 0; i < n; i++)
    {
        int32_t w = s->cosine[i];
        num_t p = distances(lsp + 1, w), q = distances(lsp, w);
        p = num_mul(num_mul(p, p), num_scale(num_of((2 << 28) - w), -28));
        q = num_mul(num_mul(q, q), num_scale(num_of((2 << 28) + w), -28));
        if (p.x < q.x)
        {
            num_t t = p;
            p = q;
            q = t;
        }
        uint64_t sum = (uint64_t)p.m + (p.x - q.x > 31 ? 0 : q.m >> (p.x - q.x));
        int x = p.x;
        if (sum >> 32) sum >>= 1, x++;
        // (m 2^x)^(-1/4) with m from 1 to 2 and x = -4y + z
        uint32_t m = (uint32_t)sum << 1, f = m >> 25, rest = m << 7 >> 16;
        uint32_t v = fourth[f] - (uint32_t)((uint64_t)(fourth[f] - fourth[f + 1]) * rest >> 16);
        x--;
        v = (uint64_t)v * quarter[x & 3] >> 32;
        x = -(x >> 2);
        if (!(v >> 31)) v <<= 1, x--;
        if (x > top.x || (x == top.x && v > top.m)) top = (num_t){v, x};
        x += 32;
        curve[i] = x < 0 ? 0 : (v & ~63u) | (x > 63 ? 63 : x);
    }
    uint32_t scale = num_div((num_t){1u << 31, 0}, top).m;     // 1/2 / top, from 2^31 on
    int shift = -num_div((num_t){1u << 31, 0}, top).x;
    for (unsigned i = 0; i < n; i++)
    {
        uint32_t c = curve[i], v = (uint64_t)(c & ~63u) * scale >> 32;
        int down = shift - ((int)(c & 63) - 32);
        v = down > 31 ? 0 : down >= 0 ? v >> down : v << -down;
        curve[i] = v > 0x7fffffff ? 0x7fffffff : v;
    }
}

// v gain / 2^32 << shift. Rounded: a bias of all coefficients would add up to a
// click in the middle of each block.
static inline int32_t scaled(int32_t v, int32_t gain, int shift)
{
    return (int32_t)((uint32_t)(((int64_t)v * gain + (1u << 31)) >> 32) << shift);
}

// Runs and levels of the coefficients from 0 to n, scaled with their bands.
// The sign bit of a positive number is 1. They are stored the other way round,
// since mdct_half() negates as well.
static bool read_coefs(const std_t *s, bits_t *b, const vlc_t *t, int32_t *out, unsigned n, const band_t *band, int shift,
                       unsigned escape)
{
    bits_t r = *b;
    unsigned at = 0;
    while (at < n)
    {
        uint32_t show = bits_show(&r), e = vlc_find(t, show), len = e & 31;
        int32_t v = e >> 8 & 0xfff;
        r.pos += len + 1;
        if (r.pos > r.end + 1) return false;
        at += e >> 20;
        if (v) show = show << len;
        else if (e >> 20)
        {
            r.pos--;
            break;
        }
        else
        {
            r.pos--;
            v = bits_get(&r, escape);
            at = at + bits_get(&r, s->frame_bits);
            show = bits_one(&r) << 31;
        }
        if (at >= n) return false;
        while (at >= band->end) band++;
        if (show >> 31) v = -v;
        out[at++] = scaled((int32_t)((uint32_t)v << LEVEL_SHIFT), band->gain, shift);
    }
    if (r.pos > r.end) return false;
    b->pos = r.pos;
    return true;
}

// The factor from the coded values to coefficients: gain / 2^15 << shift
static int32_t step_size(num_t step, int *shift)
{
    int up = step.x + 32 - LEVEL_SHIFT - 31;
    *shift = up < 0 ? 0 : up > 14 ? 14 : up;
    uint32_t v = num_fixed(step, 32 - LEVEL_SHIFT - *shift);
    return v > 0x7fffffff ? 0x7fffffff : v;
}

// Values of a stretch of n coefficients: noise curve gain. The gain can be
// large, so the noise keeps all its fraction bits.
static void fill_noise(const std_t *s, uint32_t *at, int32_t *out, unsigned n, const int32_t *curve, int up, int down, num_t step)
{
    int shift;
    int32_t gain = step_size(num_scale(step, LEVEL_SHIFT - NOISE_SHIFT), &shift);
    uint32_t k = *at;
    for (unsigned i = 0; i < n; i++, k++)
    {
        int32_t v = s->noise[k % NOISE] * (int)s->noise_scale;
        v = ((int64_t)v * curve[i << up >> down] + (1 << 30)) >> 31;
        out[i] = scaled(v, gain, shift);
    }
    *at = k;
}

// The same for (level + noise) curve gain. fine: more fraction bits than the
// levels have, up to those of the noise.
static void add_noise(const std_t *s, uint32_t *at, int32_t *out, const int32_t *level, unsigned n, const int32_t *curve, int up,
                      int down, num_t step, int fine)
{
    int shift;
    int32_t gain = step_size(num_scale(step, -fine), &shift);
    const int less = NOISE_SHIFT - LEVEL_SHIFT - fine, half = 1 << less >> 1;
    uint32_t k = *at;
    for (unsigned i = 0; i < n; i++, k++)
    {
        int32_t v = (level ? level[i] * (1 << fine) : 0) + ((s->noise[k % NOISE] + half) >> less);
        v = ((int64_t)v * curve[i << up >> down] + (1 << 30)) >> 31;
        out[i] = scaled(v, gain, shift);
    }
    *at = k;
}

// Silence from this block to the end of the frame.
static void quiet(std_t *s, unsigned at)
{
    unsigned n = 1u << s->frame_bits, fade = s->fade_bits;
    // The blocks of a damaged frame can lie anywhere.
    while (at + (1u << fade) / 2 > n) fade--;
    for (int ch = 0; ch < s->channels; ch++)
    {
        memset(s->out[ch] + n / 2 + at, 0, (n - at) * 4);
        mdct_window(&s->mdct, fade, s->out[ch] + n / 2 + at - (1u << fade) / 2);
    }
    s->fade_bits = s->frame_bits;
}

// One block of coefficients at sample *at of the frame.
static bool decode_block(std_t *s, bits_t *b, unsigned *at, bool render)
{
    const unsigned frame = 1u << s->frame_bits;
    if (s->variable)
    {
        unsigned v[3], count = s->reset ? 3 : 1;
        for (unsigned i = 0; i < count; i++)
        {
            v[i] = bits_get(b, s->size_bits);
            if (v[i] >= s->sizes) return false;
        }
        s->last_bits = s->reset ? s->frame_bits - v[0] : s->bits;
        unsigned bits = s->reset ? s->frame_bits - v[1] : s->next_bits;
        s->next_bits = s->frame_bits - v[count - 1];
        if (*at + (1u << bits) > frame) return false;
        s->bits = bits;
        s->reset = false;
    }
    const int k = s->frame_bits - s->bits;
    const unsigned n = 1u << s->bits, start = *at;
    bool side = s->channels == 2 && bits_one(b), coded[2] = {false, false};
    for (int ch = 0; ch < s->channels; ch++) coded[ch] = bits_one(b);
    if (coded[0] || coded[1])
    {
        unsigned gain = 1, v;
        do
        {
            if (bits_left(b) < 7) return false;
            gain += v = bits_get(b, 7);
        } while (v == 127);
        unsigned escape = gain < 15 ? 13 : gain < 32 ? 12 : gain < 40 ? 11 : gain < 45 ? 10 : 9;
        unsigned count[2] = {s->end[k] - s->first, s->end[k] - s->first};
        uint32_t filled[2] = {0, 0};        // High bands with noise alone
        int16_t level[2][HIGH_BANDS];
        if (s->noisy)
        {
            for (int ch = 0; ch < s->channels; ch++)
                for (int i = 0; coded[ch] && i < s->high_bands[k]; i++)
                    if (bits_one(b))
                    {
                        filled[ch] |= 1u << i;
                        count[ch] -= s->high_band[k][i];
                    }
            for (int ch = 0; ch < s->channels; ch++)
            {
                int last = -1000;
                for (int i = 0; coded[ch] && i < s->high_bands[k]; i++)
                    if (filled[ch] >> i & 1)
                    {
                        last = last == -1000 ? (int)bits_get(b, 7) - 19 : last + (int)vlc_get(s->gain_codes, b) - 18;
                        level[ch][i] = last;
                    }
            }
        }
        if (!k || bits_one(b))
            for (int ch = 0; ch < s->channels; ch++)
            {
                if (!coded[ch]) continue;
                s->ready[ch] = false;
                if (!s->scale_codes) read_lsp(s, b, ch, k);
                else if (!read_scales(s, b, ch, k)) return false;
                s->exponent_size[ch] = k;
                s->ready[ch] = true;
            }
        // Version 1 scales with the root of the length.
        num_t step = num_scale(num_db(gain > 220 ? 220 : gain), COEF_FRACTION - (int)(s->bits - 1));
        if (s->version == 1)
        {
            step = num_scale(step, (s->bits - 1) / 2);
            if (!(s->bits & 1)) step = num_mul(step, (num_t){3037000500u, 1});
        }
        for (int ch = 0; ch < s->channels; ch++)
        {
            if (ch && s->version == 1) b->pos = (b->pos + 7) & ~7u;
            if (coded[ch])
            {
                // Exponents of another block size: index << up >> down
                int e = s->exponent_size[ch], up = k > e ? k - e : 0, down = e > k ? e - k : 0;
                band_t band[BANDS + 1];
                int32_t *coef = s->coef[ch];
                const vlc_t *codes = s->coef_codes[ch && side];
                if (!s->ready[ch])
                {
                    // They were in a part of the stream that we have not seen.
                    band[0].end = 0xffff;
                    band[0].gain = 0;
                    memset(coef, 0, n * 4);
                    if (!read_coefs(s, b, codes, coef, count[ch], band, 0, escape)) return false;
                    s->hollow = true;
                }
                else if (!s->noisy && s->scale_codes)
                {
                    int shift;
                    int32_t top = step_size(step, &shift);
                    unsigned end = 0;
                    for (int i = 0; i < s->bands[e]; i++)
                    {
                        end += s->band[e][i];
                        band[i].end = up ? (end + (1u << up) - 1) >> up : end << down;
                        band[i].gain = (int64_t)top * atten[s->largest[ch] - s->exponent[ch][i]] >> 31;
                    }
                    band[s->bands[e]].end = 0xffff;
                    band[s->bands[e]].gain = 0;
                    memset(coef, 0, n * 4);
                    if (!read_coefs(s, b, codes, coef + s->first, count[ch], band, shift, escape)) return false;
                }
                else
                {
                    // Plain levels in Q17 at the end of the output, then the rest.
                    int32_t *levels = s->out[ch] + frame / 2 + start;
                    const int32_t *curve = s->curve[ch];
                    band[0].end = 0xffff;
                    band[0].gain = 1 << 30;
                    memset(levels, 0, n * 4);
                    if (!read_coefs(s, b, codes, levels, count[ch], band, 2, escape)) return false;
                    if (!render) continue;
                    if (!s->noisy)
                    {
                        int shift;
                        int32_t scale = step_size(step, &shift);
                        memset(coef, 0, n * 4);
                        for (unsigned i = 0; i < count[ch]; i++)
                        {
                            if (!levels[i]) continue;
                            int32_t t = ((int64_t)levels[i] * curve[i << up >> down] + (1 << 30)) >> 31;
                            coef[s->first + i] = scaled(t, scale, shift);
                        }
                        continue;
                    }
                    uint32_t noise = s->noise_at + start * s->channels + (ch && coded[0] ? n : 0), most = 0;
                    for (unsigned i = 0; i < count[ch]; i++) most |= levels[i] ^ levels[i] >> 31;
                    int fine = __builtin_clz(most | 1 << LEVEL_SHIFT) - 2;
                    if (fine > NOISE_SHIFT - LEVEL_SHIFT) fine = NOISE_SHIFT - LEVEL_SHIFT;
                    else if (fine < 0) fine = 0;
                    // Power of the exponents in the bands with noise alone.
                    num_t power[HIGH_BANDS], last = {0, -1000};
                    const int32_t *c = curve + (s->high_start[k] << up >> down);
                    for (int i = 0; i < s->high_bands[k]; i++)
                    {
                        unsigned len = s->high_band[k][i];
                        if (filled[ch] >> i & 1)
                        {
                            uint64_t sum = 0;
                            for (unsigned j = 0; j < len; j++)
                            {
                                uint32_t x = c[j << up >> down];
                                sum += (uint64_t)x * x >> 11;
                            }
                            last = power[i] = num_div(num_of(sum), num_of(len));
                        }
                        c += len << up >> down;
                    }
                    add_noise(s, &noise, coef, NULL, s->first, curve, up, down, step, fine);
                    c = curve + (s->first << up >> down);
                    unsigned len = s->high_start[k] - s->first, i = s->first;
                    add_noise(s, &noise, coef + i, levels, len, c, up, down, step, fine);
                    levels += len;
                    c += len << up >> down;
                    i += len;
                    num_t norm = num_mul(step, num_db(-(int)(gain > 160 ? 160 : gain)));
                    for (int j = 0; j < s->high_bands[k]; i += len, c += len << up >> down, j++)
                    {
                        len = s->high_band[k][j];
                        if (filled[ch] >> j & 1)
                            fill_noise(s, &noise, coef + i, len, c, up, down,
                                       num_mul(num_mul(norm, num_db(level[ch][j])), num_sqrt(num_div(power[j], last))));
                        else
                        {
                            add_noise(s, &noise, coef + i, levels, len, c, up, down, step, fine);
                            levels += len;
                        }
                    }
                    int32_t flat = c[-(1 << up) >> down];
                    add_noise(s, &noise, coef + i, NULL, n - i, &flat, 0, 31, step, fine);
                }
            }
        }
        if (s->version == 1 && s->channels == 2) b->pos = (b->pos + 7) & ~7u;
        if (bits_over(b)) return false;
    }
    *at = start + n;
    s->fade_bits = s->next_bits < s->bits ? s->next_bits : s->bits;
    if (!render) return true;

    if (side && coded[1])
    {
        int32_t *l = s->coef[0], *r = s->coef[1];
        if (!coded[0]) memset(l, 0, n * 4);
        coded[0] = true;
        for (unsigned i = 0; i < n; i++)
        {
            int32_t a = l[i], c = r[i];
            l[i] = a + c;
            r[i] = a - c;
        }
    }
    int joint = s->last_bits < s->bits ? s->last_bits : s->bits;
    for (int ch = 0; ch < s->channels; ch++)
    {
        int32_t *out = s->out[ch] + frame / 2 + start;
        if (coded[ch]) mdct_half(&s->mdct, s->bits, s->coef[ch], out);
        else if (side && ch) memcpy(out, s->out[0] + frame / 2 + start, n * 4);
        else memset(out, 0, n * 4);
    }
    for (int ch = 0; ch < s->channels; ch++)
        mdct_window(&s->mdct, joint, s->out[ch] + frame / 2 + start - (1u << joint) / 2);
    return true;
}

static int std_frame(wma_t *w, bool render)
{
    std_t *s = w->state;
    if (!s->todo) return 0;
    s->todo--;
    const unsigned n = w->frame_len;
    if (render)
        for (int ch = 0; ch < s->channels; ch++) memcpy(s->out[ch], s->out[ch] + n, n / 2 * 4);
    bits_t held = {s->held, s->held_from, s->held_bits}, *b = s->spanning ? &held : &s->b;
    bool good = !s->mute && !(s->spanning && !s->held_bits);
    // The place in the noise follows from the place in the stream, so that it
    // does not depend on where decoding began.
    s->noise_at = (uint32_t)(w->next + w->latency) * s->channels;
    unsigned at = 0;
    s->hollow = false;
    while (good && at < n) good = decode_block(s, b, &at, render);
    if (good && s->hollow) wma_bad(w);
    if (!good)
    {
        quiet(s, at);
        if (!s->mute) wma_bad(w);
        if (!s->spanning)
        {
            s->mute = true;
            s->keep = BROKEN;
        }
        s->last_bits = s->bits = s->next_bits = s->frame_bits;
    }
    if (s->spanning) s->reset = true;
    s->spanning = false;
    if (!s->todo && !s->mute && s->reservoir) hold(s);
    return n;
}

const wma_codec_t wma_std = {std_open, std_close, std_jump, std_block, std_frame, std_count, NULL, NULL};
