// MPEG-1/2/2.5 audio Layer I and Layer II. Every frame stands alone, so a seek
// only has to warm up the synthesis window.
#include <stdlib.h>
#include <string.h>
#include "coder.h"
#include "player_buffers.h"
#include "polyphase32.h"
#include "tags.h"

enum { MAX_FRAME = 4096, ANCHORS = 512, LOOK = 32, NEED_BYTES = sizeof(((SubbandInfo *)0)->vbuf) };
#define NONE UINT32_MAX

typedef struct {
    uint8_t layer, mode, ext;       // mode 3: mono. ext: first intensity subband / 4 - 1
    bool lsf, crc, padded;
    uint32_t rate, kbps, bytes;     // kbps and bytes 0: free format
} head_t;

typedef struct {
    int *bank, own[NEED_BYTES / 4], turn;       // Synthesis window, and its place. bank: own or fast
    int band[2][3][32];
    uint8_t alloc[2][32], scfsi[2][32], sf[2][32][3];
    uint8_t scratch[MAX_FRAME + 8];
    int32_t pcm[1152 * 2];
    uint32_t have, used;            // Decoded frames in pcm, and how many were delivered
    uint32_t key, key_mask;         // Header bits that stay the same
    uint32_t first, end;            // Audio bytes in the file
    uint32_t count, next;           // Frames in the file, and the next one to decode
    uint32_t num, den, free_bytes;  // Average frame size in slots = num / den. num 0: indexed
    uint32_t *anchor, stride;
    uint16_t spf;
    uint8_t slot, channels;
    bool found;                     // The stream is known: free format needs a size from now on
} mpa_t;

static bool parse(const uint8_t *h, head_t *f)
{
    static const uint16_t kbps[4][15] = {
        {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
    };
    static const uint16_t rate[3] = {44100, 48000, 32000};
    unsigned version = h[1] >> 3 & 3, layer = 4 - (h[1] >> 1 & 3), br = h[2] >> 4, sr = h[2] >> 2 & 3;
    if (h[0] != 255 || h[1] < 224 || version == 1 || layer > 2 || br == 15 || sr == 3 || (h[3] & 3) == 2)
        return false;
    f->layer = layer;
    f->lsf = version != 3;
    f->crc = !(h[1] & 1);
    f->rate = rate[sr] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    f->kbps = kbps[f->lsf * 2 + layer - 1][br];
    f->padded = h[2] >> 1 & 1;
    f->mode = h[3] >> 6;
    f->ext = h[3] >> 4 & 3;
    f->bytes = !f->kbps ? 0 : layer == 1 ? (12000 * f->kbps / f->rate + f->padded) * 4 :
                                           144000 * f->kbps / f->rate + f->padded;
    return true;
}

static uint32_t frame_bytes(const mpa_t *s, const head_t *f)
{
    return f->bytes ? f->bytes : s->free_bytes ? s->free_bytes + (f->padded ? s->slot : 0) : 0;
}

// Reads the header at an offset and checks that it belongs to this stream.
static bool header_at(decoder_t *d, uint32_t at, head_t *f)
{
    const mpa_t *s = d->priv;
    uint8_t h[4];
    return at + 4 <= s->end && !dio_seek(d, at, SEEK_SET) && dio_read(d, h, 4) == 4 &&
           ((be32(h) ^ s->key) & s->key_mask) == 0 && parse(h, f) && (!s->found || frame_bytes(s, f));
}

// First offset at or after at with two matching frames in a row, or NONE.
static uint32_t sync(decoder_t *d, uint32_t at, uint32_t range, head_t *f)
{
    mpa_t *s = d->priv;
    uint32_t stop = s->end - at > range ? at + range : s->end, tries = 0;
    uint8_t part[512];
    while (at + 4 < stop)
    {
        uint32_t n = s->end - at < sizeof(part) ? s->end - at : sizeof(part);
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, part, n) != n) return NONE;
        for (uint32_t i = 0; i + 4 <= n; i++)
        {
            if (part[i] != 255 || ((be32(part + i) ^ s->key) & s->key_mask) || !parse(part + i, f) ||
                (s->found && !frame_bytes(s, f))) continue;
            uint32_t key = s->key, mask = s->key_mask, size = frame_bytes(s, f);
            head_t g;
            s->key = be32(part + i);
            s->key_mask = 0xfffe0c00;       // Version, layer and rate
            bool ok = false;
            if (size) ok = at + i + size >= s->end - 4 || header_at(d, at + i + size, &g);
            else if (tries++ < 16)          // Free format: the next header gives the size
                for (uint32_t k = 32; k < MAX_FRAME - 4 && !ok; k++)
                    if (header_at(d, at + i + k, &g) && !g.kbps)
                    {
                        uint32_t whole = k - (f->padded ? s->slot : 0);
                        ok = header_at(d, at + i + k + whole + (g.padded ? s->slot : 0), &g) && !g.kbps;
                        if (ok) s->free_bytes = whole;
                    }
            s->key = key;
            s->key_mask = mask;
            if (ok) return at + i;
        }
        at += n - 3;
        if (!decoder_continue()) return NONE;
    }
    return NONE;
}

// Offset of a frame. Constant bit rates are computed and confirmed at the
// header, the others start from an anchor.
static uint32_t locate(decoder_t *d, uint32_t n)
{
    mpa_t *s = d->priv;
    head_t f;
    if (n >= s->count) return s->end;
    if (s->num)
    {
        uint32_t slots = (uint32_t)((uint64_t)n * s->num / s->den), at = s->first + slots * s->slot;
        static const int8_t step[] = {0, 1, -1, 2, -2};
        for (unsigned i = 0; i < sizeof(step); i++)
        {
            uint32_t p = at + step[i] * s->slot;
            if (p >= s->first && header_at(d, p, &f)) return p;
        }
        return NONE;
    }
    uint32_t at = s->anchor[n / s->stride];
    for (n %= s->stride; n; n--)
    {
        if (!header_at(d, at, &f)) return NONE;
        at += frame_bytes(s, &f);
    }
    return at;
}

// Works out the frame count. Constant bit rate: from the size, checked at a few
// places. Otherwise every header is visited once.
static bool measure(decoder_t *d, const head_t *f, track_info_t *info)
{
    mpa_t *s = d->priv;
    uint32_t at = s->first, padded = 0, n = 0;
    head_t g;
    bool same = true;
    for (; n < LOOK && at + 4 < s->end && header_at(d, at, &g); n++)
    {
        same &= g.kbps == f->kbps;
        padded += g.padded;
        at += frame_bytes(s, &g);
    }
    uint32_t bytes = s->end - s->first;
    if (same && f->kbps)
    {
        s->num = (f->layer == 1 ? 12000 : 144000) * f->kbps;
        s->den = f->rate;
        if (!padded) s->num -= s->num % s->den;
    }
    else if (same)
    {
        s->num = s->free_bytes / s->slot * 256 + padded * 256 / n;
        s->den = 256;
    }
    if (s->num)
    {
        uint64_t frame = (uint64_t)s->num * s->slot;
        s->count = (uint32_t)(((uint64_t)bytes * s->den + frame / 2) / frame);
        if (!s->count) s->count = 1;
        bool ok = true;
        for (unsigned i = 1; i <= 4 && ok; i++)
            ok = locate(d, (uint32_t)((uint64_t)(s->count - 1) * i / 4)) != NONE;
        if (ok) return true;
    }
    if (d->probing)                 // Good enough for a list
    {
        s->count = n ? (uint32_t)((uint64_t)bytes * n / (at - s->first)) : 1;
        info->vbr = true;
        return true;
    }
    s->num = 0;
    s->anchor = malloc(ANCHORS * sizeof(*s->anchor));
    if (!s->anchor) return false;
    s->stride = 1;
    for (at = s->first, n = 0; at + 4 < s->end; n++)
    {
        if (!header_at(d, at, &g) && (at = sync(d, at, 65536, &g)) == NONE) break;
        if (n / s->stride >= ANCHORS)
        {
            for (unsigned i = 0; i < ANCHORS / 2; i++) s->anchor[i] = s->anchor[i * 2];
            s->stride *= 2;
        }
        if (n % s->stride == 0) s->anchor[n / s->stride] = at;
        at += frame_bytes(s, &g);
        if (!(n & 63) && !decoder_continue()) return false;
    }
    info->vbr = true;
    s->count = n;
    return n > 0;
}

static bool start(decoder_t *d, track_info_t *info, mpa_t *s)
{
    long end;
    d->priv = s;
    s->first = format_tags(d, info, &end);
    s->end = end;
    s->slot = 1;
    head_t f;
    uint8_t h[4];
    // The slot size is needed to follow free format frames.
    if (!dio_seek(d, s->first, SEEK_SET) && dio_read(d, h, 4) == 4 && parse(h, &f) && f.layer == 1) s->slot = 4;
    uint32_t at = s->end > s->first + 4 ? sync(d, s->first, 262144, &f) : NONE;
    if (at == NONE || dio_seek(d, at, SEEK_SET) || dio_read(d, h, 4) != 4)
    {
        strcpy(d->error, "No MPEG audio found");
        return false;
    }
    s->first = at;
    s->key = be32(h);
    s->key_mask = 0xfffe0c00;
    s->found = true;
    s->slot = f.layer == 1 ? 4 : 1;
    s->spf = f.layer == 1 ? 384 : 1152;
    s->channels = f.mode == 3 ? 1 : 2;
    if (!measure(d, &f, info)) return false;
    strcpy(info->codec, f.layer == 1 ? "MP1" : "MP2");
    info->rate = f.rate;
    info->channels = s->channels;
    info->bits = 24;
    info->total_frames = (uint64_t)s->count * s->spf;
    if (!info->vbr) info->kbps = f.kbps;
    return !dio_seek(d, s->first, SEEK_SET);
}

// Files with these names can hold Layer III.
static bool layer3(decoder_t *d)
{
    track_info_t *info = malloc(sizeof(*info));
    if (!info) return false;
    memset(info, 0, sizeof(*info));
    long end, at = format_tags(d, info, &end);
    free(info);
    uint8_t h[4];
    return !dio_seek(d, at, SEEK_SET) && dio_read(d, h, 4) == 4 && h[0] == 255 && (h[1] & 0xe6) == 0xe2 &&
           (h[1] & 0x18) != 8 && h[2] >> 4 != 15 && h[2] >> 4 && (h[2] & 12) != 12;
}

static bool mpa_open(decoder_t *d, track_info_t *info)
{
    if (layer3(d))
    {
        d->ops = &mp3_ops;
        return mp3_ops.open(d, info);
    }
    mpa_t *s = calloc(1, sizeof(*s));
    if (!s)
    {
        strcpy(d->error, "Out of memory");
        return false;
    }
    s->bank = s->own;
    return start(d, info, s);
}

static bool mpa_probe(decoder_t *d, track_info_t *info)
{
    if (layer3(d)) return mp3_ops.probe(d, info);
    return mpa_open(d, info);
}

static void mpa_close(decoder_t *d)
{
    mpa_t *s = d->priv;
    fast_give(s->bank);
    free(s->anchor);
    free(s);
}

typedef struct {
    const uint8_t *p, *end;
    uint32_t word;              // Next bits, left aligned
    int have;
    bool over;
} bits_t;

static inline uint32_t get(bits_t *b, int n)
{
    while (b->have < n)
    {
        if (b->p < b->end) b->word |= (uint32_t)*b->p++ << (24 - b->have);
        else b->over = true;
        b->have += 8;
    }
    uint32_t v = b->word >> (32 - n);
    b->word <<= n;
    b->have -= n;
    return v;
}

// Quantizer classes: levels, bits for one sample or for a group of three.
static const struct { uint16_t levels; uint8_t bits, grouped; } quant[18] = {
    {0, 0, 0}, {3, 5, 1}, {5, 7, 1}, {7, 3, 0}, {9, 10, 1}, {15, 4, 0}, {31, 5, 0}, {63, 6, 0}, {127, 7, 0},
    {255, 8, 0}, {511, 9, 0}, {1023, 10, 0}, {2047, 11, 0}, {4095, 12, 0}, {8191, 13, 0}, {16383, 14, 0},
    {32767, 15, 0}, {65535, 16, 0},
};
// 2^32 / levels
static const uint32_t unit[18] = {
    0, 1431655765, 858993459, 613566757, 477218588, 286331153, 138547332, 68174084, 33818640, 16843009, 8405024,
    4198404, 2098176, 1048832, 524352, 262160, 131076, 65537,
};
static const int32_t root[3] = {0x7fffffff, 0x65965fea, 0x50a28be6};     // 2^(-n/3), Q31

// raw is centred on zero, |raw| <= levels / 2. The filter bank wants Q23 for
// a full scale of 1, scale factor 0 is 2.0.
static inline int scale(int raw, uint32_t unit, int32_t mantissa, int shift)
{
    int32_t fraction = (int32_t)((uint32_t)raw * unit);
    return ((int32_t)((int64_t)fraction * mantissa >> 32) + (1 << (shift - 1))) >> shift;
}

static void synth(mpa_t *s, int ch, int slot, unsigned odd, int32_t *out)
{
    int *b = s->bank + 32 * ch;
    FDCT32(s->band[ch][slot], b, s->turn, odd, 6);
    polyphase32(out + ch, b + s->turn + VBUF_LENGTH * odd, s->channels);
}

static void layer1(mpa_t *s, bits_t *b, const head_t *f, int channels, int32_t *out)
{
    int bound = f->mode == 1 ? 4 * (f->ext + 1) : 32;
    for (int i = 0; i < 32; i++)
        for (int ch = 0; ch < channels; ch++)
        {
            unsigned a = ch && i >= bound ? s->alloc[0][i] : get(b, 4);
            s->alloc[ch][i] = a == 15 ? 0 : a;
            if (a == 15) b->over = true;
        }
    for (int i = 0; i < 32; i++)
        for (int ch = 0; ch < channels; ch++)
            if (s->alloc[ch][i]) s->sf[ch][i][0] = get(b, 6);
    for (int t = 0; t < 12; t++, out += 32 * s->channels)
    {
        for (int i = 0; i < 32; i++)
        {
            int raw = 0;
            for (int ch = 0; ch < channels; ch++)
            {
                unsigned a = s->alloc[ch][i], sf = s->sf[ch][i][0];
                if (!a)
                {
                    s->band[ch][0][i] = 0;
                    continue;
                }
                int half = (1 << a) - 1;
                if (!ch || i < bound) raw = (int)get(b, a + 1) - half;
                if (raw > half) raw = half;
                s->band[ch][0][i] = scale(raw, unit[a < 3 ? 2 * a - 1 : a + 2], root[sf % 3], 6 + sf / 3);
            }
        }
        for (int ch = 0; ch < channels; ch++) synth(s, ch, 0, t & 1, out);
        s->turn = (s->turn - (t & 1)) & 7;
    }
}

// Rows of tables 3-B.2a to 3-B.2d and 13818-3 B.1: allocation bits and class
// list for each subband.
static const uint8_t classes[6][16] = {
    {0, 1, 2, 17},
    {0, 1, 2, 3, 4, 5, 6, 17},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17},
    {0, 1, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    {0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
};
static const uint8_t rows[3][4][3] = {      // {subbands, bits, class list}
    {{3, 4, 3}, {8, 4, 2}, {12, 3, 1}, {7, 2, 0}},
    {{2, 4, 4}, {10, 3, 4}},
    {{4, 4, 5}, {7, 3, 4}, {19, 2, 4}},
};

static void layer2(mpa_t *s, bits_t *b, const head_t *f, uint32_t bytes, int channels, int32_t *out)
{
    uint32_t each = (f->kbps ? f->kbps : bytes * f->rate / 144000) / channels;
    int table = 2, limit = 30;
    if (!f->lsf)
    {
        table = each < 56;
        limit = table ? f->rate == 32000 ? 12 : 8 : f->rate == 48000 || each < 96 ? 27 : 30;
    }
    int bound = f->mode == 1 ? 4 * (f->ext + 1) : limit, i = 0;
    if (bound > limit) bound = limit;
    for (const uint8_t (*row)[3] = rows[table]; i < limit; row++)
        for (int n = (*row)[0]; n > 0 && i < limit; n--, i++)
        {
            const uint8_t *list = classes[(*row)[2]];
            s->alloc[0][i] = list[get(b, (*row)[1])];
            if (channels == 2) s->alloc[1][i] = i < bound ? list[get(b, (*row)[1])] : s->alloc[0][i];
        }
    for (i = 0; i < limit; i++)
        for (int ch = 0; ch < channels; ch++)
            if (s->alloc[ch][i]) s->scfsi[ch][i] = get(b, 2);
    for (i = 0; i < limit; i++)
        for (int ch = 0; ch < channels; ch++)
        {
            if (!s->alloc[ch][i]) continue;
            uint8_t *sf = s->sf[ch][i];
            unsigned select = s->scfsi[ch][i];
            sf[0] = get(b, 6);
            sf[1] = select == 0 || select == 3 ? get(b, 6) : sf[0];
            sf[2] = select < 2 ? get(b, 6) : sf[1];
        }
    for (int t = 0; t < 12; t++)
    {
        memset(s->band, 0, sizeof(s->band));
        for (i = 0; i < limit; i++)
        {
            int raw[3] = {0};
            for (int ch = 0; ch < channels; ch++)
            {
                unsigned q = s->alloc[ch][i];
                if (!q) continue;
                if (!ch || i < bound)
                {
                    int half = quant[q].levels / 2;
                    if (quant[q].grouped)
                    {
                        unsigned v = get(b, quant[q].bits), w, x;
                        // Constant divisors become multiplications
                        if (q == 1) w = v / 3, x = w / 3, raw[0] = v - w * 3, raw[1] = w - x * 3;
                        else if (q == 2) w = v / 5, x = w / 5, raw[0] = v - w * 5, raw[1] = w - x * 5;
                        else w = v / 9, x = w / 9, raw[0] = v - w * 9, raw[1] = w - x * 9;
                        if (x >= quant[q].levels) x = half, b->over = true;
                        raw[2] = (int)x - half;
                        raw[0] -= half;
                        raw[1] -= half;
                    }
                    else
                        for (int k = 0; k < 3; k++)
                        {
                            raw[k] = (int)get(b, quant[q].bits) - half;
                            if (raw[k] > half) raw[k] = half;
                        }
                }
                unsigned sf = s->sf[ch][i][t / 4];
                int32_t mantissa = root[sf % 3];
                for (int k = 0; k < 3; k++) s->band[ch][k][i] = scale(raw[k], unit[q], mantissa, 6 + sf / 3);
            }
        }
        for (int k = 0; k < 3; k++, out += 32 * s->channels)
        {
            unsigned odd = (t * 3 + k) & 1;
            for (int ch = 0; ch < channels; ch++) synth(s, ch, k, odd, out);
            s->turn = (s->turn - odd) & 7;
        }
    }
}

// Decodes the next frame of the file into out. False at the end.
static bool frame(decoder_t *d, int32_t *out)
{
    mpa_t *s = d->priv;
    head_t f;
    uint32_t at = dio_tell(d);
    if (s->next >= s->count || at + 4 >= s->end) return false;
    if (!header_at(d, at, &f))
    {
        decoder_bad_frames++;
        if ((at = sync(d, at, 1 << 20, &f)) == NONE) return false;
        if (s->num)                 // Keep to the timeline
        {
            uint32_t n = (uint32_t)(((uint64_t)(at - s->first) * s->den / s->slot + s->num / 2) / s->num);
            if (n > s->next) s->next = n;
        }
    }
    uint32_t bytes = frame_bytes(s, &f), left = s->end - at;
    if (bytes > MAX_FRAME) return false;
    if (bytes > left) bytes = left;
    dio_seek(d, at, SEEK_SET);
    const uint8_t *p = dio_view(d, bytes, s->scratch);
    if (!p) return false;
    bits_t b = {.p = p + (f.crc ? 6 : 4), .end = p + bytes};
    int *fast = s->bank == s->own ? fast_take(NEED_BYTES) : NULL;
    if (fast) s->bank = memcpy(fast, s->own, NEED_BYTES);
    int channels = f.mode == 3 ? 1 : 2, used = channels < s->channels ? channels : s->channels;
    if (channels != s->channels) b.over = true;
    else if (f.layer == 1) layer1(s, &b, &f, used, out);
    else layer2(s, &b, &f, bytes, used, out);
    if (b.over)
    {
        decoder_bad_frames++;
        memset(out, 0, s->spf * s->channels * sizeof(*out));
        memset(s->bank, 0, NEED_BYTES);
    }
    s->next++;
    return true;
}

static int mpa_read(decoder_t *d, int32_t *out, int max)
{
    mpa_t *s = d->priv;
    if (s->used == s->have)
    {
        if (max >= s->spf) return frame(d, out) ? s->spf : 0;
        if (!frame(d, s->pcm)) return 0;
        s->have = s->spf;
        s->used = 0;
    }
    int n = s->have - s->used < (uint32_t)max ? (int)(s->have - s->used) : max;
    memcpy(out, s->pcm + s->used * s->channels, n * s->channels * sizeof(*out));
    s->used += n;
    return n;
}

static uint64_t mpa_seek(decoder_t *d, uint64_t target)
{
    mpa_t *s = d->priv;
    uint64_t total = (uint64_t)s->count * s->spf;
    if (target > total) target = total;
    uint32_t n = (uint32_t)(target / s->spf), warm = s->spf == 384 ? 2 : 1;
    if (warm > n) warm = n;
    memset(s->bank, 0, NEED_BYTES);
    s->have = s->used = 0;
    uint32_t at = locate(d, n - warm);
    if (at == NONE)                 // Damaged there: take the next good frame
    {
        head_t f;
        at = s->num ? sync(d, s->first + (uint32_t)((uint64_t)(n - warm) * s->num / s->den) * s->slot, 1 << 20, &f) : NONE;
        if (at == NONE) at = s->end;
    }
    dio_seek(d, at, SEEK_SET);
    s->next = n - warm;
    while (s->next < n && frame(d, s->pcm)) { }
    if (target % s->spf && frame(d, s->pcm))
    {
        s->have = s->spf;
        s->used = (uint32_t)(target % s->spf);
    }
    return target;
}

const decoder_ops_t mpa_ops = {.open = mpa_open, .read = mpa_read, .seek = mpa_seek, .close = mpa_close, .probe = mpa_probe};
