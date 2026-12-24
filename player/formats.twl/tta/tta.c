// TTA1 (True Audio), after the public format description. Own implementation.
// Every frame starts from a clean state, so a seek needs the seek table and
// at most one frame (1.04 s) of decoding.
#include <stdlib.h>
#include <string.h>
#include "tags.h"
#include "tta.h"
#include "../alac/mix.h"

enum { INPUT = 2048 };      // Bytes of input held, with room for zeros behind

typedef struct {
    tta_bits_t bits;
    tta_filter_t filter[MIX_MAX];
    tta_rice_t rice[MIX_MAX];
    int32_t last[MIX_MAX];
    int32_t pcm[TTA_CHUNK * MIX_MAX];
    int32_t lane[TTA_CHUNK];
    uint32_t input[INPUT / 4 + 4];
    mix_t mix;
    uint32_t crc_table[256];
    uint32_t *at;               // File offset of every known frame
    uint32_t known, count;      // Entries of at that are valid, and frames in the file
    uint32_t length, total;     // Samples per frame and in the file
    uint32_t frame, done, size; // Current frame, samples decoded of it and its length
    uint32_t held, taken;       // Samples in pcm, and how many of them were given out
    uint32_t left;              // Bytes of the frame that are not in the buffer yet
    uint32_t base;              // Bytes of the frame before input[0]
    uint32_t valid;             // Bytes in the buffer
    uint32_t summed;            // Bytes of the buffer in the checksum
    uint32_t crc, audio_end;
    uint8_t channels, width;    // Bytes per sample
    bool dead;                  // The rest of this frame is damaged
    bool ready;                 // frame is set up
} tta_t;

// --- Hot loops in C ----------------------------------------------------------

// One value, bit by bit. Zeros follow the data, so it always ends.
static uint32_t take(tta_bits_t *b, unsigned n)
{
    uint32_t v = n ? b->lo & (0xffffffffu >> (32 - n)) : 0;
    for (; n; n--)
    {
        b->lo = b->lo >> 1 | b->hi << 31;
        b->hi >>= 1;
        if (b->more) b->more--;
        else
        {
            // hi was empty: the bit comes from the next word.
            uint32_t w = *b->p++;
            b->lo |= w << 31;
            b->hi = w >> 1;
            b->more = 31;
        }
    }
    return v;
}

static inline void adapt(uint32_t *k, uint32_t *sum, uint32_t v)
{
    *sum += v - (*sum >> 4);
    if (*sum < 16u << *k) *k -= *k > 0;
    else if (*sum > 32u << *k) ++*k;
}

static inline int32_t unfold(uint32_t v)
{
    return v & 1 ? (int32_t)((v >> 1) + 1) : -(int32_t)(v >> 1);
}

#ifndef __arm__
int tta_rice(tta_bits_t *b, tta_rice_t *rice, unsigned channels, int32_t *out, int count)
{
    unsigned c = 0;
    int i = 0;
    for (; i < count; i++)
    {
        tta_rice_t *r = &rice[c];
        if (b->lo == 0xffffffffu) break;
        unsigned ones = __builtin_ctz(~b->lo), k = ones ? r->k1 : r->k0, n = ones + 1 + k;
        if (n > 32 || (n > b->more && b->p >= b->stop)) break;
        uint32_t v = k ? b->lo >> (ones + 1) & (0xffffffffu >> (32 - k)) : 0;
        uint64_t all = b->lo | (uint64_t)b->hi << 32;
        all >>= n;
        if (n > b->more)
        {
            uint32_t w = *b->p++;
            all |= (uint64_t)w << (32 + b->more - n);
            b->more += 32;
        }
        b->more -= n;
        b->lo = (uint32_t)all;
        b->hi = (uint32_t)(all >> 32);
        if (ones)
        {
            v += (ones - 1) << k;
            adapt(&r->k1, &r->sum1, v);
            v += 1u << r->k0;
        }
        adapt(&r->k0, &r->sum0, v);
        out[i] = unfold(v);
        if (++c == channels) c = 0;
    }
    return i;
}
#endif

// skip: weight steps of the first taps that do not exist yet in a new frame.
static inline void filter(tta_filter_t *f, int32_t *x, int count, int step, int shift, int skip)
{
    static const uint8_t weight[8] = {1, 1, 1, 1, 1, 2, 2, 4};
    int32_t *d = f->line;
    for (; count > 0; count--, d++)
    {
        int32_t sum = 1 << (shift - 1), r = *x;
        for (int i = 0; i < 8; i++) sum += f->gain[i] * d[i];
        uint32_t s = f->signs << 1 & 0xf0000000;
        for (int i = 4; i < 8; i++) s |= (uint32_t)(d[i] < 0) << (31 - i);
        f->signs = s;
        if (r)
            for (int i = skip; i < 8; i++)
                f->gain[i] += ((s << i >> 31) ^ (r < 0)) ? -weight[i] : weight[i];
        if (skip) skip--;
        *x = r += sum >> shift;
        x = (int32_t *)((uint8_t *)x + step);
        d[8] = r;
        d[7] = r - d[7];
        d[6] = d[7] - d[6];
        d[5] = d[6] - d[5];
    }
    memmove(f->line, d, 32);
}

#ifndef __arm__
void tta_filter9(tta_filter_t *f, int32_t *x, int count, int step) { filter(f, x, count, step, 9, 0); }
void tta_filter10(tta_filter_t *f, int32_t *x, int count, int step) { filter(f, x, count, step, 10, 0); }
#endif

// --- Input -------------------------------------------------------------------

static void checksum(tta_t *t, uint32_t until)
{
    const uint8_t *p = (const uint8_t *)t->input + t->summed, *end = (const uint8_t *)t->input + until;
    uint32_t c = t->crc;
    while (p < end) c = c >> 8 ^ t->crc_table[(c ^ *p++) & 255];
    t->crc = c;
    t->summed = until;
}

// Bytes of the buffer that the decoder has used, counting a started byte.
static uint32_t used(const tta_t *t)
{
    uint32_t bits = ((const uint8_t *)t->bits.p - (const uint8_t *)t->input) * 8 - 32 - t->bits.more;
    return (bits + 7) >> 3;
}

// Move the unread bytes to the front and read more. While more is to come the
// buffer holds whole words. False on a card error.
static bool refill(decoder_t *d, tta_t *t)
{
    uint32_t at = used(t);
    if (at > t->valid) at = t->valid;
    checksum(t, at);
    at &= ~3u;
    uint32_t keep = t->valid - at;
    memmove(t->input, (uint8_t *)t->input + at, keep);
    t->bits.p -= at / 4;
    t->base += at;
    t->summed -= at;
    uint32_t room = INPUT - keep, n = t->left < room ? t->left : room;
    if (n && dio_read(d, (uint8_t *)t->input + keep, n) != n) return false;
    t->left -= n;
    t->valid = keep + n;
    memset((uint8_t *)t->input + t->valid, 0, 16);
    t->bits.stop = t->input + (t->valid + 3) / 4;
    return true;
}

static bool begin(decoder_t *d, tta_t *t, uint32_t frame)
{
    if (frame >= t->known || dio_seek(d, t->at[frame], SEEK_SET)) return false;
    uint32_t end = frame + 1 < t->known ? t->at[frame + 1] : t->audio_end;
    memset(t->filter, 0, sizeof(t->filter[0]) * t->channels);
    memset(t->last, 0, sizeof(t->last));
    for (unsigned c = 0; c < t->channels; c++) t->rice[c] = (tta_rice_t){10, 10, 1u << 14, 1u << 14};
    t->frame = frame;
    t->done = t->held = t->taken = 0;
    t->size = frame + 1 < t->count ? t->length : t->total - frame * t->length;
    t->left = end - t->at[frame];
    t->base = t->valid = t->summed = 0;
    t->crc = 0xffffffffu;
    t->dead = false;
    t->bits = (tta_bits_t){ .p = t->input + 1 };     // Nothing used yet
    if (!refill(d, t)) return false;
    t->bits.lo = t->input[0];
    t->ready = true;
    return true;
}

// The stored checksum follows at the next byte. Without a usable seek table
// this is also where the next frame starts.
static void finish(decoder_t *d, tta_t *t)
{
    t->ready = false;
    bool table = t->frame + 1 < t->known || t->frame + 1 == t->count;
    if (used(t) + 4 > t->valid && !refill(d, t)) return;
    uint32_t at = used(t);
    if (at + 4 > t->valid) t->dead = true;
    else if (!t->dead)
    {
        checksum(t, at);
        const uint8_t *p = (const uint8_t *)t->input + at;
        t->dead = le32(p) != (t->crc ^ 0xffffffffu);
    }
    if (t->dead) decoder_bad_frames++;
    if (!table)
    {
        uint32_t next = t->at[t->frame] + t->base + at + 4;
        if (t->dead || next >= t->audio_end)
        {
            t->count = t->frame + 1;
            if (t->total > t->count * t->length) t->total = t->count * t->length;
        }
        else t->at[t->known++] = next;
    }
}

// --- Decoding ----------------------------------------------------------------

// One value with any number of ones. False if the data makes no sense.
static bool value(decoder_t *d, tta_t *t, tta_rice_t *r, int32_t *out)
{
    tta_bits_t *b = &t->bits;
    uint32_t ones = 0;
    while (b->lo == 0xffffffffu)
    {
        take(b, 16);
        take(b, 16);
        ones += 32;
        if (b->p + 2 >= b->stop && t->left && !refill(d, t)) return false;
        if (b->p > b->stop + 1 || ones > 1u << 25) return false;
    }
    unsigned few = __builtin_ctz(~b->lo);
    take(b, few + 1);
    ones += few;
    unsigned k = ones ? r->k1 : r->k0;
    if (b->p > b->stop + 1 || k > 25 || (ones && (uint64_t)(ones - 1) << k > 1u << 26)) return false;
    uint32_t v = take(b, k);
    if (ones)
    {
        v += (ones - 1) << k;
        adapt(&r->k1, &r->sum1, v);
        v += 1u << r->k0;
    }
    adapt(&r->k0, &r->sum0, v);
    *out = unfold(v);
    return true;
}

// The residuals of n frames.
static bool residuals(decoder_t *d, tta_t *t, int n)
{
    int count = n * t->channels;
    for (int i = 0; i < count;)
    {
        // A careful value needs up to three words.
        if (t->bits.p + 2 >= t->bits.stop && t->left && !refill(d, t)) return false;
        unsigned c = i % t->channels;
        int got = c ? 0 : tta_rice(&t->bits, t->rice, t->channels, t->pcm + i, count - i);
        if (got) i += got;
        else if (!value(d, t, &t->rice[c], t->pcm + i++)) return false;
    }
    return true;
}

static void predict(tta_t *t, unsigned c, int n)
{
    int32_t *x = t->pcm + c;
    int step = t->channels * 4, skip = t->done < 4 ? 4 - t->done : 0;
    if (t->channels > 2)
    {
        for (int i = 0; i < n; i++) t->lane[i] = t->pcm[i * t->channels + c];
        x = t->lane;
        step = 4;
    }
    int32_t *y = x;
    int left = n;
    if (skip)
    {
        int first = n < 4 ? n : 4;
        filter(&t->filter[c], x, first, step, t->width == 2 ? 9 : 10, skip);
        y = (int32_t *)((uint8_t *)x + first * step);
        left -= first;
    }
    if (left > 0) (t->width == 2 ? tta_filter9 : tta_filter10)(&t->filter[c], y, left, step);
    // A fixed first order predictor, 15/16 or 31/32 of the last value.
    int32_t last = t->last[c], bias = t->width == 1 ? 15 : 31, shift = t->width == 1 ? 4 : 5;
    int32_t *out = t->pcm + c;
    for (int i = 0; i < n; i++, out += t->channels)
    {
        last = *x + last - ((last + bias) >> shift);
        x = (int32_t *)((uint8_t *)x + step);
        *out = last;
    }
    t->last[c] = last;
}

// The next chunk of the current frame. One or two channels at the size of the
// file, more of them mixed to Q31.
static bool chunk(decoder_t *d, tta_t *t)
{
    uint32_t left = t->size - t->done;
    int n = left < TTA_CHUNK ? left : TTA_CHUNK, ch = t->channels;
    if (!t->dead && !residuals(d, t, n)) t->dead = true;
    if (d->io_failed) return false;
    if (t->dead) memset(t->pcm, 0, n * ch * 4);
    else
    {
        for (int c = 0; c < ch; c++) predict(t, c, n);
        int32_t *p = t->pcm;
        if (ch == 2)
            for (int i = 0; i < n; i++, p += 2)
            {
                int32_t a = p[0], b = p[1] + a / 2;
                p[0] = b - a;
                p[1] = b;
            }
        else if (ch > 2)
            for (int i = 0; i < n; i++, p += ch)
            {
                p[ch-1] += p[ch-2] / 2;
                for (int c = ch - 2; c >= 0; c--) p[c] = p[c+1] - p[c];
                for (int c = 0; c < ch; c++) p[c] = (int32_t)((uint32_t)p[c] << (32 - t->width * 8));
                mix_frame(&t->mix, p, ch, t->pcm + i * 2);
            }
    }
    t->done += n;
    t->held = n;
    t->taken = 0;
    if (t->done == t->size) finish(d, t);
    return true;
}

// Samples ready to copy, 0 at the end.
static uint32_t ready(decoder_t *d, tta_t *t)
{
    if (t->taken < t->held) return t->held - t->taken;
    if (!t->ready)
    {
        // held stays set until a frame was played, 0 before the first one.
        uint32_t next = t->frame + (t->held != 0);
        if (next >= t->count || !begin(d, t, next)) return 0;
    }
    return chunk(d, t) ? t->held : 0;
}

static int read_narrow(decoder_t *d, int16_t *out, int max)
{
    tta_t *t = d->priv;
    int done = 0, up = 16 - t->width * 8;
    for (uint32_t n; done < max && (n = ready(d, t));)
    {
        if (n > (uint32_t)(max - done)) n = max - done;
        const int32_t *p = t->pcm + t->taken * t->channels;
        for (uint32_t i = n * t->channels; i; i--) *out++ = (int16_t)(*p++ << up);
        t->taken += n;
        done += n;
    }
    return done;
}

static int read_wide(decoder_t *d, int32_t *out, int max)
{
    tta_t *t = d->priv;
    int done = 0, ch = t->channels > 2 ? 2 : t->channels, up = t->channels > 2 ? 0 : 32 - t->width * 8;
    for (uint32_t n; done < max && (n = ready(d, t));)
    {
        if (n > (uint32_t)(max - done)) n = max - done;
        const int32_t *p = t->pcm + t->taken * ch;
        for (uint32_t i = n * ch; i; i--) *out++ = (int32_t)((uint32_t)*p++ << up);
        t->taken += n;
        done += n;
    }
    return done;
}

static uint32_t position(const tta_t *t) { return t->frame * t->length + t->done - t->held + t->taken; }

static uint64_t seek(decoder_t *d, uint64_t want)
{
    tta_t *t = d->priv;
    if (want >= t->total)
    {
        t->frame = t->count - 1;
        t->done = t->total - t->frame * t->length;
        t->held = t->taken = 1;
        t->ready = false;
        return t->total;
    }
    uint32_t to = (uint32_t)want, frame = to / t->length;
    if (frame >= t->count) frame = t->count - 1;
    // Without a table the frames up to here have to be walked once.
    if (frame >= t->known) frame = t->known - 1;
    if ((t->frame != frame || position(t) > to || !(t->ready || t->held)) && !begin(d, t, frame)) return 0;
    while (position(t) < to)
    {
        uint32_t n = ready(d, t), left = to - position(t);
        if (!n) break;
        t->taken += n < left ? n : left;
        if (!decoder_continue()) break;
    }
    return position(t);
}

static void close_tta(decoder_t *d)
{
    tta_t *t = d->priv;
    free(t->at);
    free(t);
    d->priv = NULL;
}

// --- Header ------------------------------------------------------------------

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

typedef struct { uint32_t start, total, length, count, rate, end; uint16_t channels, bits; } header_t;

static bool header(decoder_t *d, track_info_t *info, header_t *h)
{
    uint8_t p[22];
    long end = d->file_size, start = format_tags(d, info, &end);
    if (end - start < 30 || dio_seek(d, start, SEEK_SET) || dio_read(d, p, 22) != 22) return fail(d, "Not a TTA file");
    if (!memcmp(p, "TTA2", 4)) return fail(d, "TTA2 files are not supported");
    if (memcmp(p, "TTA1", 4)) return fail(d, "Not a TTA file");
    unsigned format = le16(p + 4);
    if (format == 2) return fail(d, "This TTA file is encrypted");
    h->channels = le16(p + 6);
    h->bits = le16(p + 8);
    h->rate = le32(p + 10);
    h->total = le32(p + 14);
    if (format != 1) return fail(d, "Unsupported TTA format");
    if (!h->channels || h->channels > MIX_MAX) return fail(d, "Too many channels");
    if (h->bits < 8 || h->bits > 24) return fail(d, "Unsupported sample size");
    if (h->rate < 1000 || h->rate > 400000 || !h->total) return fail(d, "Damaged TTA header");
    h->length = h->rate * 256 / 245;
    h->count = (h->total - 1) / h->length + 1;
    h->start = start + 22;
    h->end = end;
    // A frame takes at least a bit per sample and its checksum.
    if (h->count > (uint32_t)(end - start) / 8) return fail(d, "Damaged TTA header");
    memcpy(info->codec, "TTA", 4);
    info->rate = h->rate;
    info->channels = h->channels > 2 ? 2 : h->channels;
    info->bits = h->channels > 2 && h->bits <= 16 ? 24 : h->bits;
    info->total_frames = h->total;
    info->gapless = true;
    return true;
}

static bool probe(decoder_t *d, track_info_t *info)
{
    header_t h;
    return header(d, info, &h);
}

static const decoder_ops_t narrow_ops, wide_ops;

static bool open_tta(decoder_t *d, track_info_t *info)
{
    header_t h;
    if (!header(d, info, &h)) return false;
    d->ops = h.channels > 2 || h.bits > 16 ? &wide_ops : &narrow_ops;
    tta_t *t = d->priv = calloc(1, sizeof(*t));
    if (!t || !(t->at = malloc((h.count + 1) * 4))) return fail(d, "Out of memory");
    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xedb88320u : c >> 1;
        t->crc_table[i] = c;
    }
    t->channels = h.channels;
    t->width = (h.bits + 7) / 8;
    t->length = h.length;
    t->count = h.count;
    t->total = h.total;
    t->audio_end = h.end;
    if (h.channels > 2) mix_setup(&t->mix, h.channels, 0);
    // Frame sizes, then their checksum. Without one that matches, the frames
    // are found one after the other while playing.
    uint32_t at = h.start + (h.count + 1) * 4, crc = 0xffffffffu;
    bool good = at < h.end;
    if (dio_seek(d, h.start, SEEK_SET)) return false;
    for (uint32_t i = 0; i < h.count && good; i++)
    {
        uint8_t p[4];
        if (dio_read(d, p, 4) != 4) return false;
        for (int k = 0; k < 4; k++) crc = crc >> 8 ^ t->crc_table[(crc ^ p[k]) & 255];
        uint32_t n = le32(p);
        t->at[i] = at;
        // A file that was cut off keeps its whole frames.
        uint32_t room = at < h.end ? h.end - at : 0;
        if (n > room) n = room;
        at += n;
    }
    uint8_t p[4];
    if (!good) return fail(d, "Damaged TTA header");
    good = dio_read(d, p, 4) == 4 && le32(p) == (crc ^ 0xffffffffu);
    t->known = good ? h.count : 1;
    t->at[0] = h.start + (h.count + 1) * 4;
    if (good)
    {
        while (t->count > 1 && t->at[t->count - 1] >= h.end) t->known = --t->count;
        if (t->count < h.count) info->total_frames = t->total = t->count * t->length;
    }
    if (!begin(d, t, 0)) return fail(d, "Damaged TTA file");
    return true;
}

static const decoder_ops_t narrow_ops = {.open = open_tta, .seek = seek, .close = close_tta, .read16 = read_narrow, .probe = probe};
static const decoder_ops_t wide_ops = {.open = open_tta, .read = read_wide, .seek = seek, .close = close_tta, .probe = probe};
const decoder_ops_t tta_ops = {.open = open_tta, .seek = seek, .close = close_tta, .read16 = read_narrow, .probe = probe};
