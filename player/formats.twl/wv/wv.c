// WavPack 4 and 5: lossless and hybrid, up to 32 bit integer and float, mono
// to 7.1. The format and its tables come from the WavPack library, see
// README.md. With a .wvc next to a hybrid song it plays without loss.
#include <stdlib.h>
#include <string.h>
#include "formats.h"
#include "tags.h"
#include "wv.h"
#include "../alac/mix.h"

enum {
    F_BYTES = 3, F_MONO = 4, F_HYBRID = 8, F_JOINT = 0x10, F_CROSS = 0x20, F_SHAPE = 0x40, F_FLOAT = 0x80,
    F_INT32 = 0x100, F_BITRATE = 0x200, F_BALANCE = 0x400, F_INITIAL = 0x800, F_FINAL = 0x1000,
    F_NEW_SHAPE = 0x20000000, F_FALSE_STEREO = 0x40000000,
};
#define F_ONE (F_MONO | F_FALSE_STEREO)         // One channel of data
#define F_DSD 0x80000000u
enum { FLOAT_ONES = 1, FLOAT_SAME = 2, FLOAT_SENT = 4, FLOAT_ZEROS = 8, FLOAT_NEG_ZEROS = 0x10 };
enum { TERMS = 16, PAD = 64, MARGIN = 32, HEADER = 32, BLOCK_MAX = 1 << 24, ONES = 16 };

// The song, or its correction file.
typedef struct { decoder_t *d; FILE *f; long start, end; } source_t;

typedef struct {
    uint32_t bytes, first, frames, flags, crc;  // bytes: with the header
    uint32_t total;                             // UINT32_MAX: unknown
} block_t;

// A bit stream of a block, with its buffer.
typedef struct {
    source_t *from;
    uint8_t *buf;
    uint32_t size;
    long at;                    // The rest of the stream in the file
    uint32_t left;
    bool open;
} input_t;

// What sets the step size of hybrid values.
typedef struct {
    uint32_t slow[2];           // Average logarithm of the values
    uint32_t bitrate[2];
    int32_t step[2];            // Added to bitrate for every frame
    uint32_t limit[2];          // Largest range that is left undecided
} rate_t;

typedef struct {
    wv_words_t w;
    wv_bits_t extra_bits, corr_bits;
    input_t main, extra, corr;
    wv_term_t term[TERMS];
    uint32_t flags, zeros;
    rate_t rate;
    int32_t shape_error[2], shape[2], shape_step[2];
    uint32_t crc, crc_want, crc_extra, crc_extra_want;
    uint8_t terms, sent, low_zeros, low_ones, low_same, max_width;
    uint8_t float_flags, float_shift, float_exp, float_norm, float_zeros, float_ones;
    bool mute, exact;           // exact: with the correction stream
    int32_t room[16];           // For the past of a pass, in front of x
    int32_t x[WV_CHUNK * 2];
    int32_t fix[];              // The same size, only with a correction file
} stream_t;

typedef struct {
    source_t song, side;        // side: the .wvc
    stream_t *stream[MIX_MAX];
    mix_t mix;
    int32_t *pcm;               // The chunk to give out: a stream's x, or mixed
    int32_t mixed[WV_CHUNK * 2];
    uint32_t origin, total;     // Index of the first frame, and all frames
    uint32_t pos;               // Next frame to decode
    uint32_t block_end;         // Where the current blocks end, or the gap before them
    uint32_t gap_end;           // Silence up to here: blocks are missing
    uint32_t held, taken;
    long next, side_next;       // Next block in the file
    uint8_t streams, channels, out;
} wv_t;

// --- Logarithms of the format ------------------------------------------------

static const uint8_t log2_table[256] = {
    0, 1, 3, 4, 6, 7, 9, 10, 11, 13, 14, 16, 17, 18, 20, 21, 22, 24, 25, 26, 28, 29, 30, 32,
    33, 34, 36, 37, 38, 40, 41, 42, 44, 45, 46, 47, 49, 50, 51, 52, 54, 55, 56, 57, 59, 60, 61, 62,
    63, 65, 66, 67, 68, 69, 71, 72, 73, 74, 75, 77, 78, 79, 80, 81, 82, 84, 85, 86, 87, 88, 89, 90,
    92, 93, 94, 95, 96, 97, 98, 99, 100, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 116, 117,
    118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141,
    142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164,
    165, 166, 167, 168, 169, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 178, 179, 180, 181, 182, 183, 184, 185, 185,
    186, 187, 188, 189, 190, 191, 192, 192, 193, 194, 195, 196, 197, 198, 198, 199, 200, 201, 202, 203, 203, 204, 205, 206,
    207, 208, 208, 209, 210, 211, 212, 212, 213, 214, 215, 216, 216, 217, 218, 219, 220, 220, 221, 222, 223, 224, 224, 225,
    226, 227, 228, 228, 229, 230, 231, 231, 232, 233, 234, 234, 235, 236, 237, 238, 238, 239, 240, 241, 241, 242, 243, 244,
    244, 245, 246, 247, 247, 248, 249, 249, 250, 251, 252, 252, 253, 254, 255, 255,
};
static const uint8_t exp2_table[256] = {
    0, 1, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 8, 9, 10, 11, 11, 12, 13, 14, 14, 15, 16, 16,
    17, 18, 19, 19, 20, 21, 22, 22, 23, 24, 25, 25, 26, 27, 28, 29, 29, 30, 31, 32, 32, 33, 34, 35,
    36, 36, 37, 38, 39, 40, 40, 41, 42, 43, 44, 44, 45, 46, 47, 48, 48, 49, 50, 51, 52, 53, 53, 54,
    55, 56, 57, 58, 58, 59, 60, 61, 62, 63, 64, 65, 65, 66, 67, 68, 69, 70, 71, 72, 72, 73, 74, 75,
    76, 77, 78, 79, 80, 81, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 94, 95, 96, 97,
    98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121,
    122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146,
    147, 149, 150, 151, 152, 153, 154, 155, 156, 157, 159, 160, 161, 162, 163, 164, 165, 166, 168, 169, 170, 171, 172, 173,
    175, 176, 177, 178, 179, 180, 182, 183, 184, 185, 186, 188, 189, 190, 191, 192, 194, 195, 196, 197, 198, 200, 201, 202,
    203, 205, 206, 207, 208, 210, 211, 212, 214, 215, 216, 217, 219, 220, 221, 222, 224, 225, 226, 228, 229, 230, 232, 233,
    234, 236, 237, 238, 240, 241, 242, 244, 245, 246, 248, 249, 250, 252, 253, 255,
};

static int log2_wv(uint32_t v)
{
    v += v >> 9;
    int bits = v ? 32 - __builtin_clz(v) : 0;
    return (bits << 8) + log2_table[(bits < 9 ? v << (9 - bits) : v >> (bits - 9)) & 255];
}

static int32_t exp2_wv(int l)
{
    if (l < 0) return -(uint32_t)exp2_wv(-l);
    uint32_t v = exp2_table[l & 255] | 256;
    l >>= 8;
    return l <= 9 ? v >> (9 - l) : v << ((l - 9) & 31);
}

static inline int32_t exp2_at(const uint8_t *p) { return exp2_wv((int16_t)le16(p)); }

static int weight_at(const uint8_t *p)
{
    int w = (int8_t)*p * 8;
    return w > 0 ? w + ((w + 64) >> 7) : w;
}

// --- Files -------------------------------------------------------------------

static uint32_t read_at(source_t *s, long at, void *to, uint32_t n)
{
    if (at < s->start || at >= s->end) return 0;
    if (n > (uint32_t)(s->end - at)) n = s->end - at;
    if (s->f) return fseek(s->f, at, SEEK_SET) ? 0 : fread(to, 1, n, s->f);
    return dio_seek(s->d, at, SEEK_SET) ? 0 : dio_read(s->d, to, n);
}

static bool parse(const uint8_t *p, block_t *b)
{
    if (memcmp(p, "wvpk", 4) || p[9] != 4 || p[8] < 2 || p[8] > 0x10 || (p[4] & 1)) return false;
    b->bytes = le32(p + 4) + 8;
    b->total = p[11] || le32(p + 12) == UINT32_MAX ? UINT32_MAX : le32(p + 12);
    b->first = le32(p + 16);
    b->frames = le32(p + 20);
    b->flags = le32(p + 24);
    b->crc = le32(p + 28);
    return b->bytes >= HEADER && b->bytes <= BLOCK_MAX && b->frames <= 1u << 18 && !p[10];
}

// The first block at or behind a place, up to a limit. -1 if there is none.
static long find(source_t *s, long at, long limit, block_t *b)
{
    uint8_t p[512];
    if (limit > s->end) limit = s->end;
    while (at + HEADER <= limit)
    {
        uint32_t n = read_at(s, at, p, HEADER);
        if (n < HEADER) return -1;
        if (parse(p, b)) return at;
        // Not in step: look at every even or odd place.
        n = read_at(s, at, p, sizeof(p));
        uint32_t i = 1;
        for (; i + HEADER <= n; i++) if (p[i] == 'w' && parse(p + i, b)) return at + i < limit ? at + i : -1;
        at += i;
        if (!decoder_continue()) return -1;
    }
    return -1;
}

// --- Bits --------------------------------------------------------------------

// More input behind what is left in the buffer. Ones follow the end.
static void refill(input_t *in, wv_bits_t *b)
{
    uint8_t *end = in->buf + in->size;
    if (!in->open || !in->left) return;
    uint32_t keep = 0;
    if (b->p && b->p < b->stop + MARGIN / 2)
    {
        keep = (b->stop + MARGIN / 2 - b->p) * 2;
        memmove(in->buf, b->p, keep);
    }
    uint32_t n = end - (in->buf + keep);
    if (n > in->left) n = in->left;
    uint32_t got = read_at(in->from, in->at, in->buf + keep, n) & ~1u;
    in->at += n;
    in->left = got < n ? 0 : in->left - n;
    b->p = (const uint16_t *)in->buf;
    uint8_t *stop = in->buf + keep + got;
    if (in->left) stop -= MARGIN;
    else memset(stop, 0xff, PAD);
    b->stop = (const uint16_t *)stop;
}

static void begin_bits(input_t *in, wv_bits_t *b, source_t *from, long at, uint32_t bytes)
{
    *b = (wv_bits_t){0};
    in->from = from;
    in->at = at;
    in->left = bytes & ~1u;
    in->open = in->left != 0;
    refill(in, b);
}

static inline bool dry(const wv_bits_t *b) { return b->p > b->stop + (PAD - 16) / 2; }

static inline uint32_t bit(wv_bits_t *b)
{
    if (!b->bc)
    {
        if (dry(b)) return 1;
        b->sr = *b->p++;
        b->bc = 16;
    }
    uint32_t v = b->sr & 1;
    b->sr >>= 1;
    b->bc--;
    return v;
}

static uint32_t take(wv_bits_t *b, unsigned n)
{
    uint32_t v = 0;
    for (unsigned at = 0; at < n;)
    {
        if (!b->bc)
        {
            if (dry(b)) return 0;
            b->sr = *b->p++;
            b->bc = 16;
        }
        unsigned k = n - at < b->bc ? n - at : b->bc;
        v |= (b->sr & ((1ull << k) - 1)) << at;
        b->sr = k < 32 ? b->sr >> k : 0;
        b->bc -= k;
        at += k;
    }
    return v;
}

// 0..top, with the short codes first.
static uint32_t code(wv_bits_t *b, uint32_t top)
{
    if (!top) return 0;
    unsigned n = 31 - __builtin_clz(top);
    uint32_t v = take(b, n), extra = (uint32_t)((2ull << n) - top - 1);
    return v >= extra ? v * 2 - extra + bit(b) : v;
}

// A number after its count of ones. False past the end.
static bool count_code(wv_bits_t *b, uint32_t *v)
{
    unsigned n = 0;
    while (n < 33 && bit(b)) n++;
    if (n == 33) return false;
    *v = n < 2 ? n : 1u << (n - 1) | take(b, n - 1);
    return true;
}

// --- Values ------------------------------------------------------------------

static inline __attribute__((always_inline)) void limits(rate_t *r, uint32_t flags)
{
    int two = !(flags & F_ONE), rate[2] = {0, 0}, level[2] = {0, 0};
    for (int c = 0; c <= two; c++)
    {
        r->bitrate[c] += r->step[c];
        rate[c] = (int32_t)r->bitrate[c] >> 16;
        level[c] = (r->slow[c] + 128) >> 8;
    }
    if (!(flags & F_BITRATE))
    {
        for (int c = 0; c <= two; c++) r->limit[c] = exp2_wv(rate[c]);
        return;
    }
    if (two && (flags & F_BALANCE))
    {
        int balance = (level[1] - level[0] + rate[1] + 1) >> 1;
        if (balance > rate[0]) rate[1] = rate[0] * 2, rate[0] = 0;
        else if (-balance > rate[0]) rate[0] *= 2, rate[1] = 0;
        else rate[1] = rate[0] + balance, rate[0] -= balance;
    }
    for (int c = 0; c <= two; c++)
        r->limit[c] = level[c] - rate[c] > -256 ? exp2_wv(level[c] - rate[c] + 256) : 0;
}

static inline uint32_t zone(uint32_t m) { return (m >> 4) + 1; }

// The range of a value, and the new medians.
static inline __attribute__((always_inline)) void ranges(uint32_t *m, uint32_t ones, uint32_t *low, uint32_t *high)
{
    if (!ones)
    {
        *low = 0;
        *high = zone(m[0]) - 1;
        m[0] -= ((m[0] + 126) >> 7) * 2;
    }
    else
    {
        *low = zone(m[0]);
        m[0] += ((m[0] + 128) >> 7) * 5;
        if (ones == 1)
        {
            *high = *low + zone(m[1]) - 1;
            m[1] -= ((m[1] + 62) >> 6) * 2;
        }
        else
        {
            *low += zone(m[1]) + (ones - 2) * zone(m[2]);
            m[1] += ((m[1] + 64) >> 6) * 5;
            *high = *low + zone(m[2]) - 1;
            if (ones == 2) m[2] -= ((m[2] + 30) >> 5) * 2;
            else m[2] += ((m[2] + 32) >> 5) * 5;
        }
    }
}

// One value of any kind. fix: what the correction stream adds. False at the end.
static bool word(stream_t *s, unsigned c, int32_t *out, int32_t *fix)
{
    wv_words_t *w = &s->w;
    wv_bits_t *b = &w->bits;
    uint32_t ones = 0, *m = w->median[c];
    if (fix) *fix = 0;
    *out = 0;
    if (w->median[0][0] < 2 && w->median[1][0] < 2 && !w->held)
    {
        if (s->zeros)
        {
            if (--s->zeros)
            {
                s->rate.slow[c] -= (s->rate.slow[c] + 128) >> 8;
                return true;
            }
        }
        else
        {
            if (!count_code(b, &s->zeros)) return false;
            if (s->zeros)
            {
                s->rate.slow[c] -= (s->rate.slow[c] + 128) >> 8;
                memset(w->median, 0, sizeof(w->median));
                return true;
            }
        }
    }
    if (w->held == 2) w->held = 0;
    else
    {
        while (ones < ONES + 1 && bit(b)) ones++;
        if (ones == ONES + 1) return false;
        if (ones == ONES)
        {
            if (!count_code(b, &ones)) return false;
            ones += ONES;
        }
        uint32_t carry = w->held;
        w->held = ones & 1 ? 1 : 2;
        ones = (ones >> 1) + carry;
    }
    if ((s->flags & F_HYBRID) && !c) limits(&s->rate, s->flags);
    uint32_t low, high;
    ranges(m, ones, &low, &high);
    low &= 0x7fffffff;
    high &= 0x7fffffff;
    if (low > high) high = low;
    uint32_t mid = (high + low + 1) >> 1;
    if (!s->rate.limit[c]) mid = code(b, high - low) + low;
    else while (high - low > s->rate.limit[c])
    {
        if (bit(b)) low = mid;
        else high = mid - 1;
        mid = (high + low + 1) >> 1;
    }
    uint32_t sign = bit(b);
    if (fix && s->rate.limit[c])
    {
        uint32_t v = code(&s->corr_bits, high - low) + low;
        *fix = sign ? mid - v : v - mid;
    }
    if (s->flags & F_BITRATE)
    {
        s->rate.slow[c] -= (s->rate.slow[c] + 128) >> 8;
        s->rate.slow[c] += log2_wv(mid);
    }
    *out = sign ? ~mid : mid;
    return !dry(b);
}

// Values of hybrid files at a set bit rate, the channels in turn from c on.
// Stops where word is needed and returns the number done.
static __attribute__((noinline)) int hybrid(stream_t *s, int32_t *out, int count, unsigned c, unsigned two)
{
    rate_t r = s->rate;
    wv_words_t w = s->w;
    uint32_t sr = w.bits.sr, bc = w.bits.bc, held = w.held, flags = s->flags;
    const uint16_t *p = w.bits.p, *stop = w.bits.stop;
    int32_t *to = out, *end = out + count;
    for (; to < end && p < stop; c ^= two)
    {
        uint32_t *m = w.median[c], ones = 0;
        if (held == 2) held = 0;
        else
        {
            if (!held && w.median[0][0] < 2 && w.median[1][0] < 2) break;
            if (bc <= 16) sr |= (uint32_t)*p++ << bc, bc += 16;
            uint32_t rest = ~sr & 0xffff;
            if (!rest) break;
            ones = 31 - __builtin_clz(rest & -rest);
            sr >>= ones + 1;
            bc -= ones + 1;
            uint32_t carry = held;
            held = ones & 1 ? 1 : 2;
            ones = (ones >> 1) + carry;
        }
        if (!c) limits(&r, flags);
        uint32_t low, high, limit = r.limit[c];
        ranges(m, ones, &low, &high);
        low &= 0x7fffffff;
        high &= 0x7fffffff;
        if (low > high) high = low;
        if (bc <= 16) sr |= (uint32_t)*p++ << bc, bc += 16;
        uint32_t mid;
        if (!limit)
        {
            wv_bits_t b = {sr, bc, p, stop};
            mid = code(&b, high - low) + low;
            sr = b.sr, bc = b.bc, p = b.p;
        }
        else while (mid = (high + low + 1) >> 1, high - low > limit)
        {
            if (bc < 2) sr |= (uint32_t)*p++ << bc, bc += 16;
            if (sr & 1) low = mid;
            else high = mid - 1;
            sr >>= 1;
            bc--;
        }
        if (!bc) sr = *p++, bc = 16;
        *to++ = mid ^ -(sr & 1);
        sr >>= 1;
        bc--;
        r.slow[c] += log2_wv(mid) - ((r.slow[c] + 128) >> 8);
    }
    w.bits = (wv_bits_t){sr, bc, p, stop};
    w.held = held;
    s->w = w;
    s->rate = r;
    return to - out;
}

static bool words(stream_t *s, int count)
{
    unsigned two = !(s->flags & F_ONE);
    bool fast = !(s->flags & F_HYBRID), lossy = !fast && (s->flags & F_BITRATE) && !s->exact;
    for (int i = 0; i < count;)
    {
        if (s->w.bits.p >= s->w.bits.stop) refill(&s->main, &s->w.bits);
        if (s->exact && s->corr_bits.p >= s->corr_bits.stop) refill(&s->corr, &s->corr_bits);
#ifdef __arm__
        if (fast)
        {
            i += wv_words(&s->w, s->x + i, count - i, i & two, two * 12);
            if (i == count) break;
            if (s->w.bits.p >= s->w.bits.stop && s->main.left) continue;
        }
#endif
        (void)fast;
        if (lossy)
        {
            i += hybrid(s, s->x + i, count - i, i & two, two);
            if (i == count) break;
            if (s->w.bits.p >= s->w.bits.stop && s->main.left) continue;
        }
        if (!word(s, i & two, &s->x[i], s->exact ? &s->fix[i] : NULL)) return false;
        i++;
    }
    return true;
}

// --- Decorrelation -----------------------------------------------------------

static inline int32_t apply(int32_t w, int32_t s) { return (int32_t)(((int64_t)w * s + 512) >> 10); }

static inline int32_t update(int32_t w, int32_t delta, int32_t s, int32_t in)
{
    return !s || !in ? w : (s ^ in) < 0 ? w - delta : w + delta;
}
static inline int32_t update_clip(int32_t w, int32_t delta, int32_t s, int32_t in)
{
    if (!s || !in) return w;
    if ((s ^ in) < 0) return w - delta < -1024 ? -1024 : w - delta;
    return w + delta > 1024 ? 1024 : w + delta;
}

// Any pass, any size of samples. fix: the exact samples, which take their
// prediction from the lossy ones. NULL without them.
static void pass_any(wv_term_t *t, int32_t *x, int32_t *end, int step, int32_t *fix)
{
    int term = t->term, delta = t->delta;
    int32_t *w = t->weight;
    if (term > 0)
        for (; x < end; x += step)
            for (int c = 0; c < step; c++)
            {
                int32_t s, in = x[c];
                if (term > 8)
                {
                    int32_t a = x[c - step], b = x[c - 2 * step];
                    s = term == 17 ? 2 * a - b : a + ((a - b) >> 1);
                }
                else s = x[c - term * step];
                int32_t add = apply(w[c], s);
                if (fix) *fix++ += add;
                x[c] = in + add;
                w[c] = update(w[c], delta, s, in);
            }
    else
        for (; x < end; x += 2)
        {
            int32_t l = x[0], r = x[1], s;
            if (term == -2)
            {
                s = x[-2];
                x[1] = r + apply(w[1], s);
                if (fix) fix[1] += apply(w[1], s);
                w[1] = update_clip(w[1], delta, s, r);
                s = x[1];
                x[0] = l + apply(w[0], s);
                if (fix) fix[0] += apply(w[0], fix[1]);
                w[0] = update_clip(w[0], delta, s, l);
            }
            else
            {
                s = x[-1];
                x[0] = l + apply(w[0], s);
                if (fix) fix[0] += apply(w[0], s);
                w[0] = update_clip(w[0], delta, s, l);
                s = term == -1 ? x[0] : x[-2];
                x[1] = r + apply(w[1], s);
                if (fix) fix[1] += apply(w[1], term == -1 ? fix[0] : s);
                w[1] = update_clip(w[1], delta, s, r);
            }
            if (fix) fix += 2;
        }
}

static void pass(stream_t *s, wv_term_t *t, int n, int32_t *fix)
{
    int step = s->flags & F_ONE ? 1 : 2, past = (t->term < 0 ? 1 : t->term > 8 ? 2 : t->term) * step;
    int32_t *x = s->x, *end = x + n * step;
    memcpy(x - past, t->past, past * 4);
#ifdef __arm__
    // The weights have to stay below 4096 for a chunk.
    int far = 4096 - 7 * WV_CHUNK;
    if (!fix && abs(t->weight[0]) < far && abs(t->weight[1]) < far)
        x = (step == 1 ? wv_mono : wv_stereo)(x, x + (n & ~1) * step, t, (s->flags >> 18 & 31) > 16);
#endif
    if (x < end) pass_any(t, x, end, step, fix);
    memcpy(t->past, end - past, past * 4);
}

// --- Samples -----------------------------------------------------------------

// What a 32 bit float is in Q31, clipped.
static int32_t float_q31(uint32_t m, int exp, uint32_t sign)
{
    int up = exp - 119;
    if (!m || !exp) return 0;
    if (exp >= 127) return sign ? INT32_MIN : INT32_MAX;
    uint32_t v = up >= 0 ? m << up : up > -25 ? (m + (1u << (-up - 1))) >> -up : 0;
    return sign ? -v : v;
}

static void floats(stream_t *s, int count)
{
    wv_bits_t *b = &s->extra_bits;
    bool sent = s->extra.open;
    uint32_t crc = s->crc_extra;
    int norm = 127 - s->float_norm;
    for (int i = 0; i < count; i++)
    {
        uint32_t m = 0, sign = 0, v = s->x[i];
        int exp = 0;
        if (sent && b->p >= b->stop) refill(&s->extra, b);
        if (!v)
        {
            if (sent && (s->float_flags & FLOAT_ZEROS))
            {
                if (bit(b))
                {
                    m = take(b, 23);
                    if (s->float_exp >= 25) exp = take(b, 8);
                    sign = bit(b);
                }
                else if (s->float_flags & FLOAT_NEG_ZEROS) sign = bit(b);
            }
        }
        else
        {
            v <<= s->float_shift & 31;
            exp = s->float_exp;
            if ((int32_t)v < 0) v = -v, sign = 1;
            if (sent && v == 0x1000000)
            {
                if (bit(b)) m = take(b, 23);
                exp = 255;
            }
            else if (v >= 0x1000000)
            {
                for (; v >= 0x1000000; v >>= 1) exp++;
                m = v & 0x7fffff;
            }
            else
            {
                int shift = 0;
                if (exp && v)
                {
                    shift = __builtin_clz(v) - 8;
                    if (shift >= exp) shift = exp - 1, exp = 0;
                    else exp -= shift;
                    v <<= shift &= 31;
                }
                if (shift)
                {
                    uint32_t ones = (1u << shift) - 1;
                    if ((s->float_flags & FLOAT_ONES) || (sent && (s->float_flags & FLOAT_SAME) && bit(b))) v |= ones;
                    else if (sent && (s->float_flags & FLOAT_SENT))
                    {
                        int none = s->float_ones && shift > s->float_ones ? shift - s->float_ones : 0;
                        if (s->float_zeros > none) none = s->float_zeros > shift ? shift : s->float_zeros;
                        if (shift > none) v |= take(b, shift - none) << none & ones;
                    }
                }
                m = v & 0x7fffff;
            }
        }
        crc = crc * 27 + m * 9 + exp * 3 + sign;
        s->x[i] = exp == 255 && m ? 0 : float_q31(m | 0x800000, exp ? exp + norm : 0, sign);
    }
    s->crc_extra = crc;
}

// 32 bit integers with bits of their own, or low bits that are all the same.
// Returns the shift that is left to do.
static int integers(stream_t *s, int count, int shift, bool lossy)
{
    wv_bits_t *b = &s->extra_bits;
    uint32_t crc = s->crc_extra;
    unsigned sent = s->sent, zeros = s->low_zeros, ones = s->low_ones, same = s->low_same;
    if (!s->extra.open)
    {
        if (sent || !(zeros | ones | same)) return shift + sent + zeros + ones + same;
        for (; lossy && (s->flags & F_BYTES) == 3 && shift < 8 && (zeros | ones | same); shift++)
        {
            if (zeros) zeros--;
            else if (ones) ones--;
            else same--;
        }
    }
    for (int i = 0; i < count; i++)
    {
        int32_t v = s->x[i];
        if (s->extra.open)
        {
            if (b->p >= b->stop) refill(&s->extra, b);
            unsigned n = sent;
            if (s->max_width)
            {
                uint32_t size = v < 0 ? ~v : v;
                int over = (size ? 32 - __builtin_clz(size) : 0) + (int)sent - s->max_width;
                if (over > 0) n = over < (int)sent ? sent - over : 0;
            }
            v = (int32_t)((((uint32_t)v << n) | take(b, n)) << (sent - n));
        }
        if (zeros) v = (int32_t)((uint32_t)v << zeros);
        else if (ones) v = (int32_t)((uint32_t)(v + 1) << ones) - 1;
        else if (same) v = (int32_t)((uint32_t)(v + (v & 1)) << same) - (v & 1);
        crc = crc * 9 + (v & 0xffff) * 3 + (v >> 16 & 0xffff);
        s->x[i] = v;
    }
    s->crc_extra = crc;
    return shift;
}

// Adds the correction, with the noise shaping of the encoder taken back.
static void correct(stream_t *s, int count, int step)
{
    int32_t *x = s->x, *fix = s->fix;
    bool cross = s->flags & F_CROSS;
    for (int i = 0; i < count; i += step)
    {
        int32_t v[2] = {x[i], step == 2 ? x[i + 1] : 0}, e[2] = {fix[i], step == 2 ? fix[i + 1] : 0};
        if (!cross || step == 1) e[0] += v[0], e[1] += v[1];
        if (step == 2 && (s->flags & F_JOINT))
        {
            e[1] -= e[0] >> 1;
            e[0] += e[1];
            v[1] -= v[0] >> 1;
            v[0] += v[1];
        }
        for (int c = 0; c < step; c++)
        {
            if (s->flags & F_SHAPE)
            {
                int32_t fixed = e[c] - v[c];
                int weight = (s->shape[c] += s->shape_step[c]) >> 16;
                int32_t t = -apply(weight, s->shape_error[c]);
                if ((s->flags & F_NEW_SHAPE) && weight < 0 && t)
                {
                    if (t == s->shape_error[c]) t += t < 0 ? 1 : -1;
                    s->shape_error[c] = t - fixed;
                }
                else s->shape_error[c] = -fixed;
                e[c] -= t;
            }
            x[i + c] = e[c];
        }
    }
}

// The next n frames of a stream, two channels or one, to Q31 in x.
static void decode(stream_t *s, int n)
{
    int step = s->flags & F_ONE ? 1 : 2, count = n * step, bytes = (s->flags & F_BYTES) + 1;
    int32_t *x = s->x, *end = x + count;
    if (!s->mute && !words(s, count)) s->mute = true;
    if (!s->mute)
    {
        bool cross = s->exact && step == 2 && (s->flags & F_CROSS), lossy = (s->flags & F_HYBRID) && !s->exact;
        if (cross) for (int i = 0; i < count; i++) s->fix[i] += x[i];
        for (int i = 0; i < s->terms; i++) pass(s, &s->term[i], n, cross ? s->fix : NULL);
        if (s->exact) correct(s, count, step);
        uint32_t crc = s->crc;
        uint32_t high = 0;
        if (step == 1) for (int32_t *p = x; p < end; p++) crc = crc * 3 + *p, high |= *p ^ *p >> 31;
        else if ((s->flags & F_JOINT) && !s->exact)
            for (int32_t *p = x; p < end; p += 2)
            {
                int32_t l = p[0], r = p[1] - (l >> 1);
                l += r;
                p[0] = l;
                p[1] = r;
                crc += (crc << 3) + l * 3 + r;
            }
        else for (int32_t *p = x; p < end; p += 2) crc += (crc << 3) + p[0] * 3 + p[1];
        s->crc = crc;
        // Damage shows as values the block cannot have.
        if (step == 2) for (int32_t *p = x; p < end; p += 16) high |= (p[0] ^ p[0] >> 31) | (p[1] ^ p[1] >> 31);
        if (!lossy && high >> (s->flags >> 18 & 31) > 1) s->mute = true;
        int shift = s->flags >> 13 & 31;
        if (s->flags & F_FLOAT) floats(s, count);
        else
        {
            if (s->flags & F_INT32) shift = integers(s, count, shift, lossy) & 31;
            if (lossy)
            {
                int32_t top = (int32_t)(0x7fffffffu >> (32 - bytes * 8) >> shift), bottom = ~top;
                for (int32_t *p = x; p < end; p++) *p = *p > top ? top : *p < bottom ? bottom : *p;
            }
            shift = (shift + 32 - bytes * 8) & 31;
            if (shift) for (int32_t *p = x; p < end; p++) *p = (int32_t)((uint32_t)*p << shift);
        }
    }
    if (s->mute) memset(x, 0, count * 4);
}

// --- Blocks ------------------------------------------------------------------

// Reads the header of the next item of a block. Returns its id, or -1.
static int item(source_t *f, long *at, long end, uint32_t *bytes)
{
    uint8_t p[4];
    uint32_t got = read_at(f, *at, p, end - *at < 4 ? end - *at : 4);
    if (got < 2) return -1;
    uint32_t n = p[1] * 2;
    *at += 2;
    if (p[0] & 0x80)
    {
        if (got < 4) return -1;
        n += (p[2] | p[3] << 8) << 9;
        *at += 2;
    }
    if (n > (uint32_t)(end - *at) || (!n && (p[0] & 0x40))) return -1;
    *bytes = n - (p[0] >> 6 & 1);
    return p[0] & 0x3f;
}

static bool decorr_terms(stream_t *s, const uint8_t *p, uint32_t n)
{
    if (n > TERMS) return false;
    s->terms = n;
    for (wv_term_t *t = s->term + n; n; n--, p++)
    {
        (--t)->term = (*p & 31) - 5;
        t->delta = *p >> 5;
        if (!t->term || t->term < -3 || (t->term > 8 && t->term < 17) || t->term > 18 || ((s->flags & F_ONE) && t->term < 0))
            return false;
    }
    return true;
}

static bool decorr_past(stream_t *s, const uint8_t *p, uint32_t n)
{
    const uint8_t *end = p + n;
    unsigned step = s->flags & F_ONE ? 1 : 2;
    for (wv_term_t *t = s->term + s->terms; t-- > s->term && p < end;)
    {
        unsigned count = t->term < 0 ? 1 : t->term > 8 ? 2 : t->term;
        if ((uint32_t)(end - p) < count * step * 2) return false;
        if (t->term > 8)            // The newest first, one channel after the other
            for (unsigned c = 0; c < step; c++, p += 4) t->past[step + c] = exp2_at(p), t->past[c] = exp2_at(p + 2);
        else if (t->term < 0)       // Right, left
        {
            t->past[1] = exp2_at(p);
            t->past[0] = exp2_at(p + 2);
            p += 4;
        }
        else for (unsigned i = 0; i < count * step; i++, p += 2) t->past[i] = exp2_at(p);
    }
    return p == end;
}

// One small item. False if it makes no sense.
static bool setting(stream_t *s, int id, const uint8_t *p, uint32_t n)
{
    unsigned two = !(s->flags & F_ONE), step = two + 1;
    switch (id)
    {
        case 2: return decorr_terms(s, p, n);
        case 3:
            if (n / step > s->terms) return false;
            for (wv_term_t *t = s->term + s->terms; n >= step; n -= step)
            {
                t--;
                for (unsigned c = 0; c < step; c++) t->weight[c] = weight_at(p++);
            }
            return true;
        case 4: return decorr_past(s, p, n);
        case 5:
            if (n != step * 6) return false;
            for (unsigned c = 0; c < step; c++) for (int i = 0; i < 3; i++, p += 2) s->w.median[c][i] = exp2_wv(le16(p));
            return true;
        case 6:
            if (s->flags & F_BITRATE)
            {
                if (n < step * 2) return false;
                for (unsigned c = 0; c < step; c++, p += 2, n -= 2) s->rate.slow[c] = exp2_wv(le16(p));
            }
            if (n < step * 2) return false;
            for (unsigned c = 0; c < step; c++, p += 2, n -= 2) s->rate.bitrate[c] = (uint32_t)le16(p) << 16;
            if (n && n != step * 2) return false;
            for (unsigned c = 0; c < step && n; c++, p += 2) s->rate.step[c] = exp2_at(p);
            return true;
        case 7:
            if (n == 2)
                for (int c = 0; c < 2; c++) s->shape[c] = (int32_t)((uint32_t)weight_at(p + c) << 16);
            else
            {
                if (n < step * 4) return false;
                for (unsigned c = 0; c < step; c++, p += 4) s->shape_error[c] = exp2_at(p), s->shape[c] = exp2_at(p + 2);
                if (n == step * 6) for (unsigned c = 0; c < step; c++, p += 2) s->shape_step[c] = exp2_at(p);
            }
            return true;
        case 8:
            if (n != 4) return false;
            s->float_flags = p[0];
            s->float_shift = p[1];
            s->float_exp = p[2];
            s->float_norm = p[3];
            return true;
        case 9:
            if (n != 4) return false;
            s->sent = p[0] & 31;
            s->low_zeros = p[1] & 31;
            s->low_ones = p[2] & 31;
            s->low_same = p[3] & 31;
            return true;
    }
    return true;
}

// Everything of a block, up to where its bits start.
static bool read_block(stream_t *s, source_t *f, long at, const block_t *b)
{
    long end = at + b->bytes;
    if (end > f->end) end = f->end;
    at += HEADER;
    while (at < end)
    {
        uint8_t p[512];
        uint32_t n;
        int id = item(f, &at, end, &n);
        if (id < 0) return false;
        if (id >= 2 && id <= 9)
        {
            if (n > sizeof(p) || read_at(f, at, p, n) != n || !setting(s, id, p, n)) return false;
        }
        else if (id == 10 && !s->main.open)
        {
            begin_bits(&s->main, &s->w.bits, f, at, n);
            if (!(s->flags & F_FLOAT) && !((s->flags & F_INT32) && s->sent)) return true;
        }
        else if (id == 11 && s->corr.buf) begin_bits(&s->corr, &s->corr_bits, f, at, n);
        else if ((id == 12 || id == 0x2c) && n > 4 && s->extra.buf && !s->extra.open)
        {
            if (read_at(f, at, p, 4) != 4) return false;
            s->crc_extra_want = le32(p);
            begin_bits(&s->extra, &s->extra_bits, f, at + 4, n - 4);
            if (id == 0x2c)
            {
                if (s->flags & F_FLOAT)
                {
                    s->float_zeros = take(&s->extra_bits, 5);
                    s->float_ones = take(&s->extra_bits, 5);
                }
                else s->max_width = take(&s->extra_bits, 5);
            }
        }
        at += n + (n & 1);
    }
    return true;
}

static void begin_stream(wv_t *t, stream_t *s, long at, const block_t *b)
{
    // Everything but the buffers starts anew with each block.
    uint8_t *buf[3] = {s->main.buf, s->extra.buf, s->corr.buf};
    uint32_t size[3] = {s->main.size, s->extra.size, s->corr.size};
    memset(s, 0, sizeof(*s));
    s->main.buf = buf[0], s->extra.buf = buf[1], s->corr.buf = buf[2];
    s->main.size = size[0], s->extra.size = size[1], s->corr.size = size[2];
    s->flags = b->flags;
    s->crc = s->crc_extra = 0xffffffff;
    s->crc_want = b->crc;
    if (!read_block(s, &t->song, at, b) || !s->main.open || (b->flags & F_DSD)) s->mute = true;
    if (!t->side.f || !(b->flags & F_HYBRID) || s->mute) return;
    // The block of the correction file with the same samples.
    for (int tries = 0; tries < 64; tries++)
    {
        block_t c;
        long from = find(&t->side, t->side_next, t->side_next + (1 << 20), &c);
        if (from < 0 || (c.frames && (int32_t)(c.first - b->first) > 0)) return;
        t->side_next = from + c.bytes;
        if (!c.frames || c.first != b->first || c.frames != b->frames) continue;
        s->flags = c.flags;
        s->crc_want = c.crc;
        if (!((c.flags ^ b->flags) & F_ONE) && read_block(s, &t->side, from, &c) && s->corr.open) s->exact = true;
        else s->flags = b->flags, s->crc_want = b->crc;
        return;
    }
}

// The next blocks with sound, one per stream. False at the end of the file.
static bool next_blocks(wv_t *t)
{
    block_t b;
    long at = t->next;
    for (;;)
    {
        at = find(&t->song, at, t->song.end, &b);
        if (at < 0) return false;
        if (b.frames && (b.flags & F_INITIAL) && b.first - t->origin >= t->pos && b.first - t->origin < t->total) break;
        at += b.bytes;
        if (!decoder_continue()) return false;
    }
    uint32_t first = b.first, frames = b.frames;
    for (unsigned i = 0;; i++)
    {
        if (i < t->streams) begin_stream(t, t->stream[i], at, &b);
        at += b.bytes;
        uint8_t p[HEADER];
        bool more = !(b.flags & F_FINAL) && read_at(&t->song, at, p, HEADER) == HEADER && parse(p, &b) && b.first == first
                    && b.frames == frames && !(b.flags & F_INITIAL);
        if (more) continue;
        for (i++; i < t->streams; i++) t->stream[i]->mute = true, t->stream[i]->flags = 0;
        break;
    }
    t->next = at;
    t->gap_end = first - t->origin;
    t->block_end = t->gap_end + frames;
    if (t->block_end > t->total) t->block_end = t->total;
    if (t->gap_end > t->pos) decoder_bad_frames++;
    return true;
}

// Fills pcm with the next frames. Returns how many, 0 at the end.
static uint32_t chunk(decoder_t *d, wv_t *t)
{
    t->held = t->taken = 0;
    if (t->pos >= t->total || (t->pos >= t->block_end && !next_blocks(t)) || d->io_failed) return 0;
    uint32_t n = (t->pos < t->gap_end ? t->gap_end : t->block_end) - t->pos;
    if (n > WV_CHUNK) n = WV_CHUNK;
    t->pcm = t->mixed;
    if (t->pos < t->gap_end) memset(t->mixed, 0, n * t->out * 4);
    else
    {
        for (unsigned i = 0; i < t->streams; i++)
        {
            stream_t *s = t->stream[i];
            decode(s, n);
            if (t->pos + n < t->block_end) continue;
            if (s->mute || s->crc != s->crc_want || (s->extra.open && s->crc_extra != s->crc_extra_want)) decoder_bad_frames++;
        }
        stream_t *s = t->stream[0];
        bool one = s->flags & F_ONE;
        if (t->channels > 2)
            for (uint32_t i = 0; i < n; i++)
            {
                int32_t frame[MIX_MAX] = {0};
                for (unsigned k = 0, c = 0; k < t->streams; k++)
                {
                    s = t->stream[k];
                    int32_t *x = s->flags & F_ONE ? s->x + i : s->x + i * 2;
                    frame[c++] = *x;
                    if (!(s->flags & F_MONO) && c < MIX_MAX) frame[c++] = s->flags & F_ONE ? *x : x[1];
                    if (c >= t->channels) break;
                }
                mix_frame(&t->mix, frame, t->channels, t->mixed + i * 2);
            }
        else if (one == (t->out == 1)) t->pcm = s->x;
        else for (uint32_t i = 0; i < n; i++)
        {
            if (one) t->mixed[i * 2] = t->mixed[i * 2 + 1] = s->x[i];
            else t->mixed[i] = s->x[i * 2];
        }
    }
    t->pos += n;
    return t->held = n;
}

static int read_narrow(decoder_t *d, int16_t *out, int max)
{
    wv_t *t = d->priv;
    int done = 0;
    while (done < max)
    {
        uint32_t n = t->held - t->taken;
        if (!n && !(n = chunk(d, t))) break;
        if (n > (uint32_t)(max - done)) n = max - done;
        const int32_t *p = t->pcm + t->taken * t->out;
        for (uint32_t i = n * t->out; i; i--) *out++ = *p++ >> 16;
        t->taken += n;
        done += n;
    }
    return done;
}

static int read_wide(decoder_t *d, int32_t *out, int max)
{
    wv_t *t = d->priv;
    int done = 0;
    while (done < max)
    {
        uint32_t n = t->held - t->taken;
        if (!n && !(n = chunk(d, t))) break;
        if (n > (uint32_t)(max - done)) n = max - done;
        memcpy(out + done * t->out, t->pcm + t->taken * t->out, n * t->out * 4);
        t->taken += n;
        done += n;
    }
    return done;
}

// --- Seek --------------------------------------------------------------------

// The first block of the last group that starts at or before a frame.
static long locate(wv_t *t, source_t *f, uint32_t want, block_t *found)
{
    long low = f->start, high = f->end;
    uint32_t first = 0, last = t->total;
    block_t b;
    for (int tries = 0; tries < 24 && high - low > 1 << 16 && last > first; tries++)
    {
        // A guess that is a little early, and halves if that does not help.
        long span = high - low, at = low + (tries & 3 ? (int64_t)span * (want - first) / (last - first) - 40000 : span / 2);
        if (!tries) at = low + (int64_t)span * (want - first) / (last - first) - 40000;
        if (at <= low) break;
        long hit = at;
        do hit = find(f, hit, high, &b);
        while (hit >= 0 && (!b.frames || !(b.flags & F_INITIAL)) && (hit += b.bytes) < high);
        bool none = hit < 0 || hit >= high;
        if (none || b.first - t->origin > want)
        {
            if (!none) last = b.first - t->origin;
            high = at;
        }
        else
        {
            low = hit;
            first = b.first - t->origin;
            if (want - first < b.frames) break;
        }
        if (!decoder_continue()) break;
    }
    // Then from block to block.
    long best = -1;
    for (long at = low; (at = find(f, at, f->end, &b)) >= 0; at += b.bytes)
    {
        if (b.frames && (b.flags & F_INITIAL))
        {
            uint32_t index = b.first - t->origin;
            if (best >= 0 && index > want) break;
            best = at;
            *found = b;
            if (want - index < b.frames || index > want) break;
        }
        if (!decoder_continue()) break;
    }
    return best;
}

static uint32_t position(const wv_t *t) { return t->pos - t->held + t->taken; }

static uint64_t seek(decoder_t *d, uint64_t want)
{
    wv_t *t = d->priv;
    if (want >= t->total)
    {
        t->pos = t->block_end = t->total;
        t->held = t->taken = t->gap_end = 0;
        return t->total;
    }
    uint32_t to = (uint32_t)want;
    if (to < position(t) || to >= t->block_end)
    {
        block_t b;
        long at = locate(t, &t->song, to, &b);
        t->held = t->taken = 0;
        if (at < 0) return t->pos;
        uint32_t index = b.first - t->origin;
        t->next = at;
        t->pos = index <= to && to - index < b.frames ? index : to;
        t->block_end = t->pos;
        if (t->side.f && (at = locate(t, &t->side, to, &b)) >= 0) t->side_next = at;
    }
    while (position(t) < to)
    {
        uint32_t n = t->held - t->taken, left = to - position(t);
        if (!n && !(n = chunk(d, t))) break;
        t->taken += n < left ? n : left;
        if (!decoder_continue()) break;
    }
    return position(t);
}

static void close_wv(decoder_t *d)
{
    wv_t *t = d->priv;
    for (unsigned i = 0; i < t->streams; i++) free(t->stream[i]);
    if (t->side.f) fclose(t->side.f);
    free(t);
    d->priv = NULL;
}

// --- Open --------------------------------------------------------------------

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

typedef struct { source_t song; long first; block_t block; uint32_t rate, mask, total; uint8_t streams, channels; } header_t;

static bool header(decoder_t *d, track_info_t *info, header_t *h)
{
    static const uint32_t rates[16] = {6000, 8000, 9600, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000,
                                       88200, 96000, 192000, 0};
    long end = d->file_size, start = format_tags(d, info, &end);
    h->song = (source_t){ d, NULL, start, end };
    uint8_t p[HEADER];
    block_t b;
    long at = start;
    do
    {
        at = find(&h->song, at, at + (1 << 20), &b);
        if (at < 0)
        {
            bool old = read_at(&h->song, start, p, 12) == 12 && (!memcmp(p, "wvpk", 4) || !memcmp(p, "RIFF", 4));
            return fail(d, old ? "Only WavPack 4 and 5 are supported" : "Not a WavPack file");
        }
        h->first = at;
        at += b.bytes;
    } while (!b.frames || !(b.flags & F_INITIAL));
    h->block = b;
    h->rate = rates[b.flags >> 23 & 15];
    h->mask = 0;
    // Rate and speakers can follow as items of the first block.
    uint32_t n, named = 0;
    int id;
    for (long i = h->first + HEADER; i < at && (id = item(&h->song, &i, at, &n)) >= 0; i += n + (n & 1))
    {
        if (id == 14) return fail(d, "WavPack DSD is not supported");
        if ((id != 13 && id != 0x27) || n > 8)
        {
            if (id == 10) break;
            continue;
        }
        if (read_at(&h->song, i, p, n) != n) break;
        if (id == 0x27 && n >= 3) h->rate = p[0] | p[1] << 8 | p[2] << 16 | (n > 3 ? (uint32_t)p[3] << 24 : 0);
        if (id != 13 || !n) continue;
        unsigned skip = n >= 6 ? 3 : 1;
        named = n >= 6 ? (p[0] | (p[2] & 15) << 8) + 1 : p[0];
        for (unsigned k = skip; k < n && k < skip + 4; k++) h->mask |= (uint32_t)p[k] << (k - skip) * 8;
    }
    if (b.flags & F_DSD) return fail(d, "WavPack DSD is not supported");
    // The blocks up to the final one hold the channels.
    unsigned channels = b.flags & F_MONO ? 1 : 2;
    h->streams = 1;
    for (block_t c = b; !(c.flags & F_FINAL); h->streams++)
    {
        if (read_at(&h->song, at, p, HEADER) != HEADER || !parse(p, &c) || c.first != b.first || (c.flags & F_INITIAL)) break;
        at += c.bytes;
        channels += c.flags & F_MONO ? 1 : 2;
        if (channels > MIX_MAX) return fail(d, "Too many channels");
    }
    if (named && named < channels) channels = named;
    h->channels = channels;
    if (h->rate < 1000 || h->rate > 400000) return fail(d, "Damaged WavPack header");
    h->total = b.total;
    if (h->total == UINT32_MAX && !d->probing)
    {
        // Written to a pipe. The last block tells the length.
        for (long back = 1 << 18; back <= 1 << 22; back <<= 2)
        {
            block_t c;
            long i = end - back > h->first ? end - back : h->first;
            uint32_t last = 0;
            for (; (i = find(&h->song, i, end, &c)) >= 0; i += c.bytes) if (c.frames) last = c.first + c.frames;
            if (last > b.first) h->total = last;
            if (h->total != UINT32_MAX || end - back <= h->first) break;
        }
    }
    if (h->total != UINT32_MAX) h->total = h->total > b.first ? h->total - b.first : 0;
    if (!h->total) return fail(d, "Damaged WavPack header");
    unsigned bits = b.flags & F_FLOAT ? 32 : ((b.flags & F_BYTES) + 1) * 8;
    memcpy(info->codec, "WavPack", 8);
    info->rate = h->rate;
    info->channels = channels > 2 ? 2 : channels;
    info->bits = channels > 2 && bits < 24 ? 24 : bits;
    info->total_frames = h->total == UINT32_MAX ? 0 : h->total;
    info->gapless = true;
    return true;
}

static bool probe(decoder_t *d, track_info_t *info)
{
    header_t h;
    return header(d, info, &h);
}

static void open_side(decoder_t *d, wv_t *t)
{
    unsigned song;
    size_t n = format_split(d->path, &song);
    char *name = malloc(n + 2);
    if (!name) return;
    memcpy(name, d->path, n);
    memcpy(name + n, "c", 2);
    t->side.f = fopen(name, "rb");
    free(name);
    if (!t->side.f) return;
    setvbuf(t->side.f, NULL, _IONBF, 0);
    if (!fseek(t->side.f, 0, SEEK_END)) t->side.end = ftell(t->side.f);
}

static const decoder_ops_t narrow_ops, wide_ops;

static bool open_wv(decoder_t *d, track_info_t *info)
{
    header_t h;
    if (!header(d, info, &h)) return false;
    d->ops = info->bits > 16 ? &wide_ops : &narrow_ops;
    wv_t *t = d->priv = calloc(1, sizeof(*t));
    if (!t) return fail(d, "Out of memory");
    t->song = h.song;
    t->next = t->song.start = h.first;
    t->origin = h.block.first;
    t->total = h.total;
    t->channels = h.channels;
    t->out = info->channels;
    if (h.channels > 2) mix_setup(&t->mix, h.channels, h.mask);
    if (h.block.flags & F_HYBRID) open_side(d, t);
    // More than one stream at a time: large buffers, against reading the same
    // part of the card again and again.
    bool side = t->side.f, extra = h.block.flags & (F_FLOAT | F_INT32);
    uint32_t size = h.streams + extra > 1 ? 16384 : 4096, fix = side ? sizeof(int32_t[WV_CHUNK * 2]) : 0;
    for (; t->streams < h.streams; t->streams++)
    {
        stream_t *s = calloc(1, sizeof(*s) + fix + (size + PAD) * (1 + extra + side));
        if (!s) return fail(d, "Out of memory");
        t->stream[t->streams] = s;
        uint8_t *buf = (uint8_t *)(s + 1) + fix;
        input_t *in[3] = {&s->main, extra ? &s->extra : NULL, side ? &s->corr : NULL};
        for (int i = 0; i < 3; i++) if (in[i]) in[i]->buf = buf, in[i]->size = size, buf += size + PAD;
    }
    return true;
}

static const decoder_ops_t narrow_ops = {.open = open_wv, .seek = seek, .close = close_wv, .read16 = read_narrow, .probe = probe};
static const decoder_ops_t wide_ops = {.open = open_wv, .read = read_wide, .seek = seek, .close = close_wv, .probe = probe};
const decoder_ops_t wv_ops = {.open = open_wv, .seek = seek, .close = close_wv, .read16 = read_narrow, .probe = probe};
