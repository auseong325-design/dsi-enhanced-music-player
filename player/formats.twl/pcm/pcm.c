// Uncompressed audio, G.711 and block ADPCM in RIFF/RF64 WAVE, Wave64, AIFF,
// AIFF-C, AU, CAF and Creative Voice files. Any channel count up to 8.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "tags.h"

typedef enum { U8, S8, S16, S24, S32, F32, F64, ALAW, ULAW, IMA_WAV, IMA_QT, MS_ADPCM, VOC4, VOC3, VOC2 } code_t;

enum { MAX_CHANNELS = 8, SEGMENTS = 64, CHUNK = 6144 };

typedef struct { uint32_t at, bytes; } segment_t;   // at 0: silence of this many frames

typedef struct {
    code_t code;
    bool big;
    uint8_t in, out;            // Channels in the file and after the mix
    uint16_t block;             // Bytes per frame, or per ADPCM block
    uint16_t per_block;         // Frames per ADPCM block, 1 for the others
    uint32_t mask, rate, valid;
    uint32_t frames, pos;       // The whole file, and the read position
    uint32_t declared;          // fact, COMM or pakt frame count, 0 if absent
    uint32_t start, bytes;      // Sample data
    int32_t mix[2][MAX_CHANNELS];   // Q30
    // Creative Voice files are chains of blocks.
    segment_t *segment;
    unsigned segments;
    int16_t coef[32][2];        // MS ADPCM
    unsigned coefs;
    int voc_value, voc_step;
    int qt_value[2], qt_index[2];
    // Decoded ADPCM block
    int16_t *held;
    uint32_t held_at, held_count;
    uint8_t *raw;
} pcm_t;

static const int16_t ima_step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408,
    449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};
static const int8_t ima_index[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static inline int clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static inline int ima_nibble(int *value, int *index, unsigned n)
{
    int step = ima_step[*index], diff = step >> 3;
    if (n & 4) diff += step;
    if (n & 2) diff += step >> 1;
    if (n & 1) diff += step >> 2;
    *value = clip16(n & 8 ? *value - diff : *value + diff);
    int i = *index + ima_index[n & 7];
    *index = i < 0 ? 0 : i > 88 ? 88 : i;
    return *value;
}

static int law(unsigned c, bool alaw)
{
    if (alaw)
    {
        c ^= 0x55;
        int e = c >> 4 & 7, v = (c & 15) << 4 | 8;
        if (e) v = (v + 256) << (e - 1);
        return c & 128 ? v : -v;
    }
    c = ~c;
    int v = (((c & 15) << 3) + 132) << (c >> 4 & 7);
    return c & 128 ? 132 - v : v - 132;
}

static int32_t float_q31(uint32_t v)
{
    int e = (int)(v >> 23 & 255) - 127;
    if (e == 128) return v << 9 ? 0 : v >> 31 ? INT32_MIN : INT32_MAX;
    if (e >= 0) return v >> 31 ? INT32_MIN : INT32_MAX;
    uint32_t m = (v & 0x7fffff) | 0x800000;     // 1.23, value m * 2^(e-23)
    int shift = e + 8;                          // to Q31
    uint32_t q = shift >= 0 ? m << shift : shift > -25 ? (m + (1u << (-shift - 1))) >> -shift : 0;
    return v >> 31 ? -(int32_t)q : (int32_t)q;
}

static int32_t double_q31(uint32_t hi, uint32_t lo)
{
    int e = (int)(hi >> 20 & 2047) - 1023;
    if (e == 1024 && ((hi & 0xfffff) | lo)) return 0;
    if (e >= 0) return hi >> 31 ? INT32_MIN : INT32_MAX;
    uint32_t m = 1u << 30 | (hi & 0xfffff) << 10 | lo >> 22;   // 1.30, value m * 2^(e-30)
    int shift = -(e + 1);
    uint32_t q = shift > 31 ? 0 : shift ? (m + (1u << (shift - 1))) >> shift : m;
    return hi >> 31 ? -(int32_t)q : (int32_t)q;
}

// One value per channel sample, Q31.
static void widen(const pcm_t *s, const uint8_t *p, int32_t *out, int n)
{
    bool big = s->big;
    switch (s->code)
    {
    case S16:
        for (; n > 0; n--, p += 2) *out++ = (int32_t)((big ? be16(p) : le16(p)) << 16);
        break;
    case S24:
        for (; n > 0; n--, p += 3)
            *out++ = (int32_t)(big ? (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 :
                               (uint32_t)p[2] << 24 | p[1] << 16 | p[0] << 8);
        break;
    case S32:
        for (; n > 0; n--, p += 4) *out++ = (int32_t)(big ? be32(p) : le32(p));
        break;
    case F32:
        for (; n > 0; n--, p += 4) *out++ = float_q31(big ? be32(p) : le32(p));
        break;
    case F64:
        for (; n > 0; n--, p += 8)
            *out++ = big ? double_q31(be32(p), be32(p+4)) : double_q31(le32(p+4), le32(p));
        break;
    case ALAW:
    case ULAW:
        for (; n > 0; n--) *out++ = law(*p++, s->code == ALAW) * 65536;
        break;
    default:
        for (; n > 0; n--) *out++ = (int32_t)((uint32_t)(*p++ ^ (s->code == U8 ? 128 : 0)) << 24);
        break;
    }
}

static void narrow(const pcm_t *s, uint8_t *raw, int16_t *out, int n)
{
    const uint8_t *p = raw;
    if (s->code == S16)
        for (int i = 0; i < n; i++, p += 2) out[i] = (int16_t)(s->big ? be16(p) : le16(p));
    else if (s->code == ALAW || s->code == ULAW)
        for (int i = 0; i < n; i++) out[i] = law(p[i], s->code == ALAW);
    else
        for (int i = 0; i < n; i++) out[i] = (int16_t)((p[i] ^ (s->code == U8 ? 128 : 0)) << 8);
}

// --- ADPCM blocks ----------------------------------------------------------

static bool block_ima_wav(pcm_t *s, const uint8_t *p, uint32_t bytes, uint32_t *frames)
{
    int ch = s->in, value[2], index[2];
    if (bytes < (uint32_t)4 * ch) return false;
    for (int c = 0; c < ch; c++, p += 4, bytes -= 4)
    {
        value[c] = (int16_t)le16(p);
        index[c] = p[2] > 88 ? 88 : p[2];
        s->held[c] = value[c];
    }
    uint32_t groups = bytes / (4 * ch), made = 1;
    for (uint32_t g = 0; g < groups; g++, made += 8)
        for (int c = 0; c < ch; c++, p += 4)
        {
            uint32_t v = le32(p);
            int16_t *out = s->held + made * ch + c;
            for (int k = 0; k < 8 && made + k < s->per_block; k++, v >>= 4, out += ch)
                *out = ima_nibble(&value[c], &index[c], v & 15);
        }
    *frames = made < s->per_block ? made : s->per_block;
    return true;
}

// Apple: a 34 byte packet per channel. The header has only 9 bits of the
// predictor. A decoder that ran up to here keeps its own, exact value.
static bool block_ima_qt(pcm_t *s, const uint8_t *p, uint32_t bytes, uint32_t *frames, bool running)
{
    if (bytes < 34u * s->in) return false;
    for (int c = 0; c < s->in; c++, p += 34)
    {
        unsigned head = be16(p);
        int value = (int16_t)(head & 0xff80), index = head & 127;
        if (index > 88) index = 88;
        if (running && index == s->qt_index[c] && abs(value - s->qt_value[c]) < 128) value = s->qt_value[c];
        int16_t *out = s->held + c;
        for (int k = 0; k < 64; k++, out += s->in)
            *out = ima_nibble(&value, &index, p[2 + k/2] >> (k & 1 ? 4 : 0) & 15);
        s->qt_value[c] = value;
        s->qt_index[c] = index;
    }
    *frames = 64;
    return true;
}

static bool block_ms(pcm_t *s, const uint8_t *p, uint32_t bytes, uint32_t *frames)
{
    static const int16_t adapt[16] = {
        230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
    int ch = s->in, delta[2], a[2], b[2], k1[2], k2[2];
    if (bytes < 7u * ch) return false;
    for (int c = 0; c < ch; c++)
    {
        unsigned i = p[c];
        if (i >= s->coefs) return false;
        k1[c] = s->coef[i][0];
        k2[c] = s->coef[i][1];
        delta[c] = (int16_t)le16(p + ch + 2*c);
        a[c] = (int16_t)le16(p + 3*ch + 2*c);
        b[c] = (int16_t)le16(p + 5*ch + 2*c);
        s->held[c] = b[c];
        s->held[ch + c] = a[c];
    }
    p += 7 * ch;
    uint32_t samples = (bytes - 7 * ch) * 2, room = (s->per_block - 2) * ch;
    if (samples > room) samples = room;
    int16_t *out = s->held + 2 * ch;
    for (uint32_t i = 0; i < samples; i++)
    {
        int c = ch == 2 ? i & 1 : 0, n = i & 1 ? p[i/2] & 15 : p[i/2] >> 4;
        int v = clip16(((a[c] * k1[c] + b[c] * k2[c]) >> 8) + (n - (n & 8) * 2) * delta[c]);
        b[c] = a[c];
        *out++ = a[c] = v;
        delta[c] = adapt[n] * delta[c] >> 8;
        if (delta[c] < 16) delta[c] = 16;
    }
    *frames = 2 + samples / ch;
    return true;
}

// Creative 4, 2.6 and 2 bit ADPCM. The state runs through the whole block, so
// a seek starts again from the first byte.
static int voc_code(pcm_t *s, unsigned n, int bits)
{
    static const uint8_t scale[6] = {0, 1, 2, 4, 8, 16};
    int sign = n >> (bits - 1), mag = n & ((1 << (bits - 1)) - 1), last = bits == 4 ? 3 : bits == 3 ? 4 : 5;
    int unit = bits == 3 && s->voc_step == 4 ? 5 : scale[s->voc_step];
    int diff = unit ? (mag * 2 + 1) * unit : mag;
    s->voc_value += sign ? -diff : diff;
    if (s->voc_value < 0) s->voc_value = 0;
    if (s->voc_value > 255) s->voc_value = 255;
    if (mag >= (bits == 4 ? 5 : bits == 3 ? 3 : 1)) s->voc_step += s->voc_step < last;
    else if (!mag) s->voc_step -= s->voc_step > 0;
    return (s->voc_value - 128) * 256;
}

static bool hold(decoder_t *d, pcm_t *s, uint32_t index)
{
    uint32_t at = index * s->block, left = s->bytes - at;
    if (at >= s->bytes) return false;
    uint32_t n = left < s->block ? left : s->block, frames = 0;
    if (dio_seek(d, s->start + at, SEEK_SET)) return false;
    const uint8_t *p = dio_view(d, n, s->raw);
    if (!p) return false;
    bool ok = s->code == IMA_WAV ? block_ima_wav(s, p, n, &frames) :
              s->code == IMA_QT ? block_ima_qt(s, p, n, &frames, index && index * 64 == s->held_at + s->held_count) : block_ms(s, p, n, &frames);
    if (!ok)
    {
        decoder_bad_frames++;
        frames = s->per_block;
        memset(s->held, 0, frames * s->in * 2);
    }
    s->held_at = index * s->per_block;
    s->held_count = frames;
    return true;
}

// --- Reading ---------------------------------------------------------------

// Bytes of plain sample data across the segments of a voice file.
static size_t fetch(decoder_t *d, pcm_t *s, uint32_t at, uint8_t *dst, size_t n)
{
    if (!s->segment) return dio_seek(d, s->start + at, SEEK_SET) ? 0 : dio_read(d, dst, n);
    size_t done = 0;
    for (unsigned i = 0; i < s->segments && done < n; i++)
    {
        segment_t g = s->segment[i];
        if (at >= g.bytes) { at -= g.bytes; continue; }
        size_t take = g.bytes - at < n - done ? g.bytes - at : n - done;
        if (!g.at) memset(dst + done, s->code == U8 ? 128 : 0, take);
        else if (dio_seek(d, g.at + at, SEEK_SET) || dio_read(d, dst + done, take) != take) break;
        done += take;
        at = 0;
    }
    return done;
}

static int read_narrow(decoder_t *d, int16_t *out, int max)
{
    pcm_t *s = d->priv;
    uint32_t left = s->frames - s->pos, n = left < (uint32_t)max ? left : (uint32_t)max;
    if (!n) return 0;
    if (s->code >= VOC4)
    {
        // Codes per byte: 2, 3 (2.6 bit) or 4.
        unsigned per = s->code - VOC4 + 2, bits = s->code == VOC4 ? 4 : s->code == VOC3 ? 3 : 2;
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t at = s->pos + i;
            if (!at)
            {
                uint8_t first;
                if (fetch(d, s, 0, &first, 1) != 1) return 0;
                s->voc_value = first;
                s->voc_step = 0;
                out[i] = (first - 128) * 256;
                continue;
            }
            unsigned k = (at - 1) % per;
            uint32_t byte = 1 + (at - 1) / per;
            if (byte - s->held_at >= s->held_count)
            {
                s->held_at = byte;
                s->held_count = fetch(d, s, byte, s->raw, CHUNK);
                if (!s->held_count) return i;
            }
            unsigned c = s->raw[byte - s->held_at];
            unsigned v = bits == 4 ? c >> (4 - 4*k) & 15 : bits == 2 ? c >> (6 - 2*k) & 3 :
                         k == 0 ? c >> 5 : k == 1 ? c >> 2 & 7 : (c & 3) << 1;
            out[i] = voc_code(s, v, bits);
        }
        s->pos += n;
        return n;
    }
    if (s->code >= IMA_WAV)
    {
        if (s->pos - s->held_at >= s->held_count && !hold(d, s, s->pos / s->per_block)) return 0;
        uint32_t at = s->pos - s->held_at;
        if (at >= s->held_count) return 0;
        if (n > s->held_count - at) n = s->held_count - at;
        memcpy(out, s->held + at * s->in, n * s->in * 2);
        s->pos += n;
        return n;
    }
    if (s->code == S16 && !s->big)
    {
        // Straight into the caller's buffer.
        n = fetch(d, s, s->pos * s->block, (uint8_t *)out, n * s->block) / s->block;
        s->pos += n;
        return n;
    }
    if (n * s->block > CHUNK) n = CHUNK / s->block;
    n = fetch(d, s, s->pos * s->block, s->raw, n * s->block) / s->block;
    narrow(s, s->raw, out, n * s->in);
    s->pos += n;
    return n;
}

static int read_wide(decoder_t *d, int32_t *out, int max)
{
    pcm_t *s = d->priv;
    uint32_t left = s->frames - s->pos, n = left < (uint32_t)max ? left : (uint32_t)max;
    if (!n) return 0;
    if (n * s->block > CHUNK) n = CHUNK / s->block;
    if (s->segment) n = fetch(d, s, s->pos * s->block, s->raw, n * s->block) / s->block;
    const uint8_t *p = s->raw;
    if (!s->segment)
    {
        if (dio_seek(d, s->start + s->pos * s->block, SEEK_SET)) return 0;
        p = dio_view(d, n * s->block, s->raw);
        if (!p) return 0;
    }
    if (s->in == s->out) widen(s, p, out, n * s->in);
    else for (uint32_t i = 0; i < n; i++, p += s->block, out += 2)
    {
        int32_t v[MAX_CHANNELS];
        widen(s, p, v, s->in);
        for (int c = 0; c < 2; c++)
        {
            int64_t sum = 1 << 29;
            for (int k = 0; k < s->in; k++) sum += (int64_t)v[k] * s->mix[c][k];
            out[c] = sum >> 30;     // The weights of one side sum to at most 1
        }
    }
    s->pos += n;
    return n;
}

static uint64_t seek(decoder_t *d, uint64_t frame)
{
    pcm_t *s = d->priv;
    if (frame > s->frames) frame = s->frames;
    if (s->code >= VOC4)
    {
        int16_t skip[64];
        if (frame < s->pos) s->pos = 0;
        while (s->pos < frame)
        {
            uint32_t n = frame - s->pos;
            if (read_narrow(d, skip, n < 64 ? n : 64) <= 0) break;
        }
        return s->pos;
    }
    return s->pos = frame;
}

static void close_pcm(decoder_t *d)
{
    pcm_t *s = d->priv;
    free(s->segment);
    free(s->held);
    free(s->raw);
    free(s);
    d->priv = NULL;
}

// --- Containers ------------------------------------------------------------

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

static bool integer(pcm_t *s, unsigned bits, bool byte_signed)
{
    s->valid = bits;
    s->code = bits <= 8 ? byte_signed ? S8 : U8 : bits <= 16 ? S16 : bits <= 24 ? S24 : S32;
    return bits >= 1 && bits <= 32;
}

static bool wave_format(decoder_t *d, pcm_t *s, const uint8_t *f, uint32_t n)
{
    if (n < 16) return false;
    unsigned tag = le16(f), bits = le16(f + 14);
    s->in = le16(f + 2) > 255 ? 255 : le16(f + 2);
    s->rate = le32(f + 4);
    s->block = le16(f + 12);
    unsigned valid = bits;
    if (tag == 0xfffe && n >= 40)
    {
        tag = le16(f + 24);
        if (le16(f + 18) && le16(f + 18) <= bits) valid = le16(f + 18);
        s->mask = le32(f + 20);
    }
    if (tag == 1)
    {
        // The container size counts, wherever the valid bits are fewer.
        if (s->in && s->block % s->in == 0 && s->block / s->in * 8u >= bits) bits = s->block / s->in * 8;
        bool ok = integer(s, bits, false);
        s->valid = valid;
        return ok;
    }
    if (tag == 3 && (bits == 32 || bits == 64))
    {
        s->code = bits == 32 ? F32 : F64;
        s->valid = 24;
        return true;
    }
    if (tag == 6 || tag == 7)
    {
        s->code = tag == 6 ? ALAW : ULAW;
        s->valid = 16;
        return true;
    }
    if (tag == 0x11 || tag == 0x69 || tag == 2)
    {
        bool ms = tag == 2;
        s->code = ms ? MS_ADPCM : IMA_WAV;
        s->valid = 16;
        if (bits != 4 || s->in < 1 || s->in > 2 || s->block < 7 * s->in || s->block > 16384) return false;
        unsigned full = ms ? (s->block - 7 * s->in) * 2 / s->in + 2 :
                             (s->block - 4 * s->in) / (4 * s->in) * 8 + 1;
        unsigned given = n >= 20 ? le16(f + 18) : 0;
        s->per_block = given && given < full ? given : full;
        if (ms)
        {
            static const int16_t standard[7][2] = {
                {256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232} };
            memcpy(s->coef, standard, sizeof(standard));
            s->coefs = 7;
            unsigned count = n >= 22 ? le16(f + 20) : 0;
            if (count && count <= 32 && n >= 22 + 4 * count)
                for (unsigned i = s->coefs = count; i--;)
                {
                    s->coef[i][0] = le16(f + 22 + 4*i);
                    s->coef[i][1] = le16(f + 24 + 4*i);
                }
        }
        return true;
    }
    return fail(d, "Unsupported WAVE coding");
}

static void list_info(decoder_t *d, track_info_t *info, long at, uint32_t left)
{
    static const char id[][5] = {"INAM", "IART", "IPRD", "IGNR", "ITRK", "IPRT"};
    static const char *const key[] = {"TITLE", "ARTIST", "ALBUM", "GENRE", "TRACKNUMBER", "TRACKNUMBER"};
    uint8_t h[8], text[128];
    if (left < 4 || dio_read(d, h, 4) != 4 || memcmp(h, "INFO", 4)) return;
    at += 4;
    left -= 4;
    while (left >= 8 && !dio_seek(d, at, SEEK_SET) && dio_read(d, h, 8) == 8)
    {
        uint32_t n = le32(h + 4), take = n < sizeof(text) ? n : sizeof(text);
        left -= 8;
        if (n > left || dio_read(d, text, take) != take) return;
        for (int i = 0; i < 6; i++)
            if (!memcmp(h, id[i], 4)) format_tag(info, key[i], TEXT_LEGACY, text, take);
        n += n & 1;
        if (n > left) return;
        at += 8 + n;
        left -= n;
    }
}

static bool open_wave(decoder_t *d, track_info_t *info, pcm_t *s, bool w64)
{
    static const uint8_t guid[12] = {0xf3,0xac,0xd3,0x11,0x8c,0xd1,0x00,0xc0,0x4f,0x8e,0xdb,0x8a};
    uint8_t h[24], f[160];
    uint64_t data64 = 0;
    long at = w64 ? 40 : 12;
    bool have = false;
    for (int i = 0; i < 256; i++)
    {
        unsigned head = w64 ? 24 : 8;
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, h, head) != head) break;
        uint32_t n = le32(h + (w64 ? 16 : 4));
        long body = at + head;
        uint32_t room = d->file_size - body;
        if (w64)
        {
            if (memcmp(h + 4, guid, 12)) break;
            if (le32(h + 20) || n < 24) n = room;
            else n -= 24;
        }
        if (!memcmp(h, "ds64", 4) && dio_read(d, f, 16) == 16) data64 = le64(f + 8);
        else if (!memcmp(h, "fmt ", 4))
        {
            uint32_t take = n < sizeof(f) ? n : sizeof(f);
            if (dio_read(d, f, take) != take || !wave_format(d, s, f, take)) return false;
            have = true;
        }
        else if (!memcmp(h, "fact", 4) && n >= 4 && dio_read(d, f, 4) == 4) s->declared = le32(f);
        else if (!memcmp(h, "data", 4))
        {
            // Streamed files leave the size at zero or all ones.
            if (n == 0xffffffffu && data64 && data64 < room) n = data64;
            if (!n || n > room) n = room;
            s->start = body;
            s->bytes = n;
        }
        else if ((!memcmp(h, "LIST", 4) || !memcmp(h, "list", 4)) && n <= room) list_info(d, info, body, n);
        else if ((!memcmp(h, "id3 ", 4) || !memcmp(h, "ID3 ", 4)) && n <= room) id3v2_tags(d, info, body);
        n = w64 ? (n + 7) & ~7u : n + (n & 1);
        if (n >= room) break;
        at = body + n;
    }
    return have && s->start;
}

static uint32_t extended(const uint8_t *p)
{
    int e = (p[0] & 127) << 8 | p[1];
    uint32_t m = be32(p + 2);
    e = 16383 + 31 - e;
    return e < 0 || e > 31 ? 0 : (m >> e) + (e && (m >> (e - 1) & 1));
}

static bool open_aiff(decoder_t *d, track_info_t *info, pcm_t *s, bool compressed)
{
    uint8_t h[32], text[128];
    long at = 12;
    bool have = false;
    s->big = true;
    for (int i = 0; i < 256; i++)
    {
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, h, 8) != 8) break;
        uint32_t n = be32(h + 4), room = d->file_size - at - 8;
        long body = at + 8;
        if (!memcmp(h, "COMM", 4) && n >= 18)
        {
            uint32_t take = n < 22 ? n : 22;
            if (dio_read(d, h, take) != take) return false;
            unsigned bits = be16(h + 6);
            s->in = h[0] ? 255 : h[1];
            s->declared = be32(h + 2);
            s->rate = extended(h + 8);
            const char *type = compressed && take == 22 ? (char *)h + 18 : "NONE";
            bool ok = true;
            if (!memcmp(type, "NONE", 4) || !memcmp(type, "twos", 4) || !memcmp(type, "sowt", 4) ||
                !memcmp(type, "in24", 4) || !memcmp(type, "in32", 4) || !memcmp(type, "raw ", 4))
            {
                ok = integer(s, bits, type[0] != 'r');
                s->big = type[0] != 's';
            }
            else if (!strncasecmp(type, "fl32", 4) || !strncasecmp(type, "fl64", 4))
            {
                s->code = type[2] == '3' ? F32 : F64;
                s->valid = 24;
            }
            else if (!strncasecmp(type, "alaw", 4) || !strncasecmp(type, "ulaw", 4))
            {
                s->code = (type[0] | 32) == 'a' ? ALAW : ULAW;
                s->valid = 16;
            }
            else if (!memcmp(type, "ima4", 4))
            {
                s->code = IMA_QT;
                s->valid = 16;
                s->per_block = 64;
                s->block = 34 * s->in;
                s->declared = s->declared > UINT32_MAX / 64 ? 0 : s->declared * 64;
            }
            else return fail(d, "Unsupported AIFF-C coding");
            if (!ok) return false;
            have = true;
        }
        else if (!memcmp(h, "SSND", 4) && n >= 8 && dio_read(d, h, 8) == 8)
        {
            uint32_t skip = be32(h);
            if (n > room) n = room;
            if (skip > n - 8) return false;
            s->start = body + 8 + skip;
            s->bytes = n - 8 - skip;
        }
        else if ((!memcmp(h, "NAME", 4) || !memcmp(h, "AUTH", 4)) && n <= room)
        {
            bool name = h[0] == 'N';
            uint32_t take = n < sizeof(text) ? n : sizeof(text);
            if (dio_read(d, text, take) == take)
                format_tag(info, name ? "TITLE" : "ARTIST", TEXT_LEGACY, text, take);
        }
        else if (!memcmp(h, "ID3 ", 4) && n <= room) id3v2_tags(d, info, body);
        if (n + (n & 1) >= room) break;
        at = body + n + (n & 1);
    }
    return have && s->start;
}

static bool open_au(decoder_t *d, track_info_t *info, pcm_t *s, const uint8_t *h)
{
    uint32_t start = be32(h + 4), bytes = be32(h + 8), code = be32(h + 12);
    s->big = true;
    s->rate = be32(h + 16);
    s->in = be32(h + 20) > 255 ? 255 : be32(h + 20);
    if (start < 24 || start >= (uint32_t)d->file_size) return false;
    s->start = start;
    s->bytes = d->file_size - start;
    if (bytes != 0xffffffffu && bytes && bytes < s->bytes) s->bytes = bytes;
    switch (code)
    {
    case 1: s->code = ULAW; s->valid = 16; break;
    case 27: s->code = ALAW; s->valid = 16; break;
    case 2: case 3: case 4: case 5: integer(s, (code - 1) * 8, true); break;
    case 6: s->code = F32; s->valid = 24; break;
    case 7: s->code = F64; s->valid = 24; break;
    default: return fail(d, "Unsupported AU coding");
    }
    return true;
}

static bool open_caf(decoder_t *d, track_info_t *info, pcm_t *s)
{
    uint8_t h[32], text[256];
    long at = 8;
    bool have = false;
    for (int i = 0; i < 256; i++)
    {
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, h, 12) != 12) break;
        uint32_t n = be32(h + 8), room = d->file_size - at - 12;
        long body = at + 12;
        if (be32(h + 4)) n = room;      // -1: up to the end
        if (!memcmp(h, "desc", 4) && n >= 32 && dio_read(d, h, 32) == 32)
        {
            uint64_t bits = be64(h);
            double rate;
            memcpy(&rate, &bits, 8);
            uint32_t flags = be32(h + 12), depth = be32(h + 28);
            s->rate = rate >= 1000 && rate < 1e6 ? (uint32_t)(rate + 0.5) : 0;
            s->in = be32(h + 24) > 255 ? 255 : be32(h + 24);
            s->big = !(flags & 2);
            if (!memcmp(h + 8, "lpcm", 4))
            {
                unsigned packet = be32(h + 16);
                if (flags & 1) s->code = depth == 64 ? F64 : F32, s->valid = 24;
                else if (!integer(s, s->in && packet % s->in == 0 && packet / s->in * 8 >= depth ?
                                  packet / s->in * 8 : depth, true)) return false;
                else s->valid = depth;
            }
            else if (!memcmp(h + 8, "ima4", 4))
            {
                s->code = IMA_QT;
                s->valid = 16;
                s->per_block = 64;
                s->block = 34 * s->in;
            }
            else if (!memcmp(h + 8, "alaw", 4) || !memcmp(h + 8, "ulaw", 4))
            {
                s->code = h[8] == 'a' ? ALAW : ULAW;
                s->valid = 16;
            }
            else return false;      // Packets, see below
            have = true;
        }
        else if (!memcmp(h, "data", 4) && n > 4)
        {
            s->start = body + 4;
            s->bytes = (n < room ? n : room) - 4;
        }
        else if (!memcmp(h, "pakt", 4) && n >= 24 && dio_read(d, h, 24) == 24 && !be32(h + 8))
            s->declared = be32(h + 12);
        else if (!memcmp(h, "info", 4) && n > 4 && n <= room)
        {
            uint32_t take = n < sizeof(text) ? n : sizeof(text);
            if (dio_read(d, text, take) != take) return false;
            // Pairs of terminated strings.
            for (uint32_t p = 4; p < take;)
            {
                char *key = (char *)text + p, *value = memchr(key, 0, take - p);
                if (!value++ || (uint8_t *)value >= text + take) break;
                size_t left = text + take - (uint8_t *)value;
                char *end = memchr(value, 0, left);
                size_t len = end ? (size_t)(end - value) : left;
                format_tag(info, !strcmp(key, "track number") ? "TRACKNUMBER" : key, TEXT_UTF8, value, len);
                p = (uint8_t *)value - text + len + 1;
            }
        }
        if (n >= room) break;
        at = body + n;
    }
    return have && s->start;
}

static bool open_voc(decoder_t *d, pcm_t *s, const uint8_t *h)
{
    long at = le16(h + 20);
    s->segment = malloc(SEGMENTS * sizeof(segment_t));
    if (!s->segment) return false;
    unsigned extra_rate = 0, extra_channels = 0;
    bool have = false;
    uint32_t total = 0;
    while (s->segments < SEGMENTS && !dio_seek(d, at, SEEK_SET))
    {
        uint8_t b[16];
        if (dio_read(d, b, 1) != 1 || !b[0] || dio_read(d, b + 1, 3) != 3) break;
        uint32_t n = b[1] | b[2] << 8 | b[3] << 16, room = d->file_size - at - 4, head = 0;
        if (n > room) n = room;
        unsigned rate = 0, channels = 1, codec = 0, bits = 8;
        if (b[0] == 1 && n > 2 && dio_read(d, b + 4, 2) == 2)
        {
            rate = 1000000 / (256 - b[4]);
            codec = b[5];
            head = 2;
            if (extra_rate)
            {
                channels = extra_channels;
                rate = 256000000 / (65536 - extra_rate) / channels;
            }
            extra_rate = 0;
        }
        else if (b[0] == 9 && n > 12 && dio_read(d, b + 4, 12) == 12)
        {
            rate = le32(b + 4);
            bits = b[8];
            channels = b[9];
            codec = le16(b + 10);
            head = 12;
        }
        else if (b[0] == 8 && n >= 4 && dio_read(d, b + 4, 4) == 4)
        {
            extra_rate = le16(b + 4);
            extra_channels = b[7] ? 2 : 1;
        }
        else if (b[0] == 3 && have && s->code < IMA_WAV && n >= 3 && dio_read(d, b + 4, 3) == 3)
        {
            uint32_t frames = (uint64_t)(le16(b + 4) + 1) * s->rate * (256 - b[6]) / 1000000;
            if (frames < 60 * s->rate) s->segment[s->segments++] = (segment_t){0, frames * s->block};
        }
        if (head && !have)
        {
            s->rate = rate;
            s->in = channels;
            s->valid = 16;
            switch (codec)
            {
            case 0: if (!integer(s, bits, false)) return false; break;
            case 1: s->code = VOC4; break;
            case 2: s->code = VOC3; break;
            case 3: s->code = VOC2; break;
            case 4: if (!integer(s, 16, true)) return false; break;
            case 6: s->code = ALAW; break;
            case 7: s->code = ULAW; break;
            default: return fail(d, "Unsupported VOC coding");
            }
            if (s->code >= VOC4 && channels != 1) return false;
            s->block = s->code >= VOC4 ? 1 : (bits + 7) / 8 * channels;
            have = true;
        }
        if (have && (head || b[0] == 2) && n > head)
        {
            uint32_t bytes = (n - head) / s->block * s->block;
            s->segment[s->segments++] = (segment_t){at + 4 + head, bytes};
        }
        at += 4 + n;
    }
    for (unsigned i = 0; i < s->segments; i++) total += s->segment[i].bytes;
    s->bytes = total;
    s->start = 1;
    return have && total;
}

// Front pair at full level, centre and surrounds at -3 dB, LFE dropped, then
// scaled so that no input can clip.
static void mixdown(pcm_t *s)
{
    // Speaker bits in WAVE order: FL FR FC LFE BL BR FLC FRC BC SL SR
    static const uint32_t guess[9] = {0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x13f, 0x63f};
    static const int16_t left[11] = {1000, 0, 707, 0, 707, 0, 707, 0, 500, 707, 0};
    static const int16_t right[11] = {0, 1000, 707, 0, 0, 707, 0, 707, 500, 0, 707};
    uint32_t mask = s->mask;
    if (__builtin_popcount(mask & 0x7ff) != s->in) mask = guess[s->in];
    int gain[2][MAX_CHANNELS] = {0}, sum[2] = {0};
    int k = 0;
    for (int b = 0; b < 11 && k < s->in; b++)
        if (mask >> b & 1)
        {
            sum[0] += gain[0][k] = left[b];
            sum[1] += gain[1][k] = right[b];
            k++;
        }
    int top = sum[0] > sum[1] ? sum[0] : sum[1];
    for (int c = 0; c < 2; c++)
        for (k = 0; k < s->in; k++)
            s->mix[c][k] = top ? (int32_t)((int64_t)gain[c][k] * (1 << 30) / top) : 0;
}

static const decoder_ops_t narrow_ops, wide_ops;

static bool open_pcm(decoder_t *d, track_info_t *info)
{
    uint8_t h[40];
    pcm_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s || dio_read(d, h, 24) != 24) return false;
    s->per_block = 1;
    const char *name = "WAV";
    bool ok = false;
    if (!memcmp(h + 8, "WAVE", 4) && (!memcmp(h, "RIFF", 4) || !memcmp(h, "RF64", 4) || !memcmp(h, "BW64", 4)))
        ok = open_wave(d, info, s, false);
    else if (!memcmp(h, "riff\x2e\x91\xcf\x11", 8)) ok = open_wave(d, info, s, true);
    else if (!memcmp(h, "FORM", 4) && !memcmp(h + 8, "AIF", 3) && (h[11] == 'F' || h[11] == 'C'))
    {
        name = "AIFF";
        ok = open_aiff(d, info, s, h[11] == 'C');
    }
    else if (!memcmp(h, ".snd", 4)) name = "AU", ok = open_au(d, info, s, h);
    else if (!memcmp(h, "caff", 4)) name = "CAF", ok = open_caf(d, info, s);
    else if (!memcmp(h, "Creative Voice File", 19))
    {
        name = "VOC";
        ok = dio_read(d, h + 24, 2) == 2 && open_voc(d, s, h);
    }
    if (!ok || !s->rate || s->in < 1 || s->in > MAX_CHANNELS) return false;

    bool block = s->code >= IMA_WAV && s->code < VOC4;
    if (block && s->in > 2) return false;
    if (s->code < IMA_WAV)
    {
        static const uint8_t size[] = {1, 1, 2, 3, 4, 4, 8, 1, 1};
        s->block = size[s->code] * s->in;
    }
    if (s->code >= VOC4) s->frames = 1 + (s->bytes - 1) * (s->code - VOC4 + 2);
    else if (!block) s->frames = s->bytes / s->block;
    else
    {
        uint32_t whole = s->bytes / s->block, rest = s->bytes % s->block, tail = 0;
        if (s->code == IMA_WAV && rest > 4u * s->in) tail = 1 + (rest - 4 * s->in) / (4 * s->in) * 8;
        if (s->code == MS_ADPCM && rest > 7u * s->in) tail = 2 + (rest - 7 * s->in) * 2 / s->in;
        s->frames = whole * s->per_block + tail;
        if (s->declared && s->declared < s->frames) s->frames = s->declared;
    }
    if (!s->frames) return fail(d, "No audio data");
    bool wide = s->in > 2 || (s->code >= S24 && s->code <= F64);
    s->out = s->in > 2 ? 2 : s->in;
    snprintf(info->codec, sizeof(info->codec), "%s", block || s->code >= VOC4 ? "ADPCM" : name);
    info->rate = s->rate;
    info->channels = s->out;
    info->bits = wide ? s->in > 2 && s->valid <= 16 ? 24 : s->valid > 16 ? s->valid : 24 : s->valid <= 8 ? 8 : 16;
    info->total_frames = s->frames;
    info->gapless = true;
    info->kbps = (uint64_t)s->bytes * s->rate / s->frames / 125;
    if (d->probing) return true;
    if (s->in > 2) mixdown(s);
    s->raw = malloc(block ? s->block : CHUNK);
    if (block) s->held = malloc(s->per_block * s->in * 2 + 16);
    d->ops = wide ? &wide_ops : &narrow_ops;
    if (!s->raw || (block && !s->held)) return fail(d, "Out of memory");
    return true;
}

static const decoder_ops_t narrow_ops = {.open = open_pcm, .seek = seek, .close = close_pcm, .read16 = read_narrow};
static const decoder_ops_t wide_ops = {.open = open_pcm, .read = read_wide, .seek = seek, .close = close_pcm};
const decoder_ops_t pcm_ops = {.open = open_pcm, .seek = seek, .close = close_pcm, .read16 = read_narrow};
