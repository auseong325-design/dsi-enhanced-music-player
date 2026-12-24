// Console streams with loops: Nintendo RSTM/CSTM/FSTM, RWAV/CWAV/FWAV, BWAV,
// GameCube DSP, DS STRM and SWAV, CRI ADX and PlayStation VAG.
//
// A loop plays SYNTH_LOOPS times and fades in the next pass. The state of the
// ADPCM filter at the loop start comes from the file, or from the first pass.
// Files with several tracks play the first one: the others are variants or
// layers that the game fades in, and would double the level of the music.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "stream.h"
#include "synth.h"
#include "tags.h"

typedef enum { PCM8, PCM16, DSP, IMA, IMA_BLOCK, ADX, PSX } code_t;

enum {
    MAX_CHANNELS = 32,
    FINE = 1024,            // Interleaves below this are gathered on reading
    GATHER = 4608,          // A multiple of 8, 16 and 18
    NEAR = 16384,
    MARKS = 256,            // Known filter states over the length of a file
};

typedef struct {
    uint8_t *buf;           // Bytes at..at+held of the channel
    uint8_t *data;
    uint32_t at, held;
    uint32_t start;         // Offset in the file, for data without blocks
    uint8_t slot;           // Place in a group of blocks
    int16_t coef[16] __attribute__((aligned(4)));
    stream_hist_t now, first, loop;
    stream_hist_t *mark;
} channel_t;

typedef struct {
    code_t code;
    bool big;
    uint8_t in, out;
    uint8_t frame, samples;     // Bytes and samples of one ADPCM frame
    uint32_t block, spb;        // Bytes and samples per channel block, block 0: contiguous channels
    uint32_t gap;               // Header bytes in front of a group of blocks
    uint32_t last, last_pad;    // Index of a shorter last block and its size
    uint32_t start, limit;      // First byte of audio, end of the stream in the file
    uint32_t total, loop_start, loop_end;
    bool loops, context;        // context: the file has the state at loop_start
    uint32_t pos;               // Next sample in the file
    uint32_t interval, marked;  // Samples between marks, how many are known
    uint32_t table, table_step; // History table in the file, samples per entry
    uint32_t room;              // Size of a channel buffer
    uint32_t rate;
    synth_clock_t clock;
    FILE *side;                 // The right channel in its own file
    uint32_t side_size;
    uint8_t swap;               // 1: the side file is the left channel
    uint8_t adx_type;
    int16_t adx[4][2];          // Filters, one unless adx_type is 2
    channel_t ch[2];
} stream_t;

const int16_t stream_ima_step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408,
    449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};
const int8_t stream_ima_move[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

static inline int clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static inline uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

// --- Decoding --------------------------------------------------------------

static void dsp_part(const uint8_t *p, int from, int n, int16_t *out, int step, const int16_t *coef, stream_hist_t *h)
{
    int shift = (p[0] & 15) + 11, c = p[0] >> 4 & 7, c1 = coef[2*c], c2 = coef[2*c + 1], a = h->a, b = h->b;
    for (int i = from; i < from + n; i++, out += step)
    {
        int nibble = (int8_t)(i & 1 ? p[1 + i/2] << 4 : p[1 + i/2] & 0xf0) >> 4;
        int v = clip16((nibble * (1 << shift) + 1024 + c1 * a + c2 * b) >> 11);
        b = a;
        *out = a = v;
    }
    h->a = a;
    h->b = b;
}

#ifndef __arm__
void stream_dsp_frames(const uint8_t *src, int16_t *out, int frames, int step, const int16_t *coef, stream_hist_t *h)
{
    for (; frames > 0; frames--, src += 8, out += 14 * step) dsp_part(src, 0, 14, out, step, coef, h);
}
#endif

static void adx_part(const stream_t *s, const uint8_t *p, int from, int n, int16_t *out, int step, stream_hist_t *h)
{
    int scale = be16(p), kind = scale >> 13, a = h->a, b = h->b;
    if (scale & 0x8000) scale = 0;                  // End marker
    else if (s->adx_type == 4) scale = (scale & 15) > 12 ? 0 : 1 << (12 - (scale & 15));
    else scale = (scale & 0x1fff) + 1;
    const int16_t *c = s->adx[s->adx_type == 2 ? kind & 3 : 0];
    int c1 = c[0], c2 = c[1];
    for (int i = from; i < from + n; i++, out += step)
    {
        int nibble = (int8_t)(i & 1 ? p[2 + i/2] << 4 : p[2 + i/2] & 0xf0) >> 4;
        int v = clip16(nibble * scale + ((c1 * a + c2 * b) >> 12));
        b = a;
        *out = a = v;
    }
    h->a = a;
    h->b = b;
}

static void psx_part(const uint8_t *p, int from, int n, int16_t *out, int step, stream_hist_t *h)
{
    static const int8_t f0[16] = {0, 60, 115, 98, 122}, f1[16] = {0, 0, -52, -55, -60};
    int shift = p[0] & 15, c1 = f0[p[0] >> 4], c2 = f1[p[0] >> 4], a = h->a, b = h->b;
    if (shift > 12) shift = 9;
    bool mute = (p[1] & 15) == 7;                   // The terminator is not audio
    for (int i = from; i < from + n; i++, out += step)
    {
        int nibble = (int8_t)(i & 1 ? p[2 + i/2] & 0xf0 : p[2 + i/2] << 4) >> 4;
        int v = mute ? 0 : clip16((nibble * 4096 >> shift) + ((c1 * a + c2 * b + 32) >> 6));
        b = a;
        *out = a = v;
    }
    h->a = a;
    h->b = b;
}

static void ima_run(const uint8_t *p, uint32_t at, int n, int16_t *out, int step, stream_hist_t *h)
{
    int value = h->a, index = h->b;
    p += at >> 1;
    unsigned bits = *p++ >> (at & 1 ? 4 : 0) | (at & 1 ? 1 << 4 : 1 << 8);
    for (; n > 0; n--, out += step)
    {
        if (bits == 1) bits = *p++ | 1 << 8;
        int size = stream_ima_step[index], diff = size >> 3;
        if (bits & 1) diff += size >> 2;
        if (bits & 2) diff += size >> 1;
        if (bits & 4) diff += size;
        value = bits & 8 ? value - diff : value + diff;
        // The DS hardware clips at -32767.
        if (value > 32767) value = 32767;
        if (value < -32767) value = -32767;
        index += stream_ima_move[bits & 15];
        if (index < 0) index = 0;
        if (index > 88) index = 88;
        *out = value;
        bits >>= 4;
    }
    h->a = value;
    h->b = index;
}

// --- Reading ---------------------------------------------------------------

// Offset in the file of byte v of a channel. Used for whole refills only.
static uint64_t locate(const stream_t *s, int c, uint32_t v)
{
    const channel_t *ch = &s->ch[c];
    if (!s->block) return (uint64_t)ch->start + v;
    uint32_t b = v / s->block, r = v % s->block;
    uint32_t place = b == s->last ? s->last_pad : s->block;
    return (uint64_t)s->start + (uint64_t)b * (s->block * s->in + s->gap) + s->gap + (uint64_t)ch->slot * place + r;
}

static bool in_side(const stream_t *s, int c) { return s->side && c == 1; }

// Fills the channel buffers with the data that starts at byte v (whole frames).
static bool refill(decoder_t *d, stream_t *s, int c, uint32_t v)
{
    channel_t *ch = &s->ch[c];
    if (s->block && s->block < FINE)
    {
        uint32_t group = v / s->block, n = GATHER / s->block, whole = s->block * s->in + s->gap, made = 0;
        uint8_t scratch[256];
        for (; made < n; made++)
        {
            uint32_t pad = group + made == s->last ? s->last_pad : s->block;
            uint64_t at = (uint64_t)s->start + (uint64_t)(group + made) * whole + s->gap;
            uint32_t bytes = pad * s->in;
            if (at >= s->limit) break;
            bytes = least(bytes, s->limit - at);
            // Contiguous in the file buffer nearly always.
            const uint8_t *p = NULL;
            if (!dio_seek(d, at, SEEK_SET) && bytes <= sizeof(scratch)) p = dio_view(d, bytes, scratch);
            for (int k = 0; k < s->out; k++)
            {
                uint8_t *to = s->ch[k].buf + made * s->block;
                uint32_t from = s->ch[k].slot * pad, have = from < bytes ? least(bytes - from, s->block) : 0;
                if (p) memcpy(to, p + from, have);
                else if (dio_seek(d, at + from, SEEK_SET) || dio_read(d, to, have) != have) return false;
                if (have < s->block) memset(to + have, 0, s->block - have);
            }
            if (d->io_failed) return false;
        }
        for (int k = 0; k < s->out; k++)
        {
            s->ch[k].data = s->ch[k].buf;
            s->ch[k].at = group * s->block;
            s->ch[k].held = made * s->block;
        }
        return made > 0;
    }
    uint64_t at = locate(s, c, v);
    uint32_t end = in_side(s, c) ? s->side_size : s->limit;
    if (at >= end) return false;
    uint32_t n = least(s->room, end - at);
    if (s->block) n = least(n, s->block - v % s->block);
    ch->at = v;
    ch->held = 0;
    ch->data = ch->buf;
    if (in_side(s, c))
    {
        // Whole sectors into the aligned buffer.
        uint32_t skip = at & 511;
        if (fseek(s->side, (long)(at - skip), SEEK_SET)) return false;
        uint32_t got = fread(ch->buf, 1, s->room, s->side);
        if (got <= skip) return false;
        ch->data += skip;
        ch->held = got - skip;
        return true;
    }
    // Channels far apart: end on a sector, so that the next read starts on one.
    if (n == s->room && s->room > NEAR) n -= (at + n) & 511 & -8;
    if (dio_seek(d, at, SEEK_SET) || dio_read(d, ch->buf, n) != n) return false;
    ch->held = n;
    return true;
}

// Bytes from v on, at least one frame. NULL after a read error.
static const uint8_t *fetch(decoder_t *d, stream_t *s, int c, uint32_t v, uint32_t *have)
{
    channel_t *ch = &s->ch[c];
    if (v - ch->at >= ch->held || ch->held - (v - ch->at) < s->frame)
        if (!refill(d, s, c, v)) return NULL;
    *have = ch->held - (v - ch->at);
    return *have < s->frame ? NULL : ch->data + (v - ch->at);
}

static bool channel_run(decoder_t *d, stream_t *s, int c, uint32_t pos, int n, int16_t *out)
{
    channel_t *ch = &s->ch[c];
    int step = s->out;
    while (n > 0)
    {
        uint32_t have, from = 0, v;
        int take;
        switch (s->code)
        {
        case PCM8: v = pos; break;
        case PCM16: v = pos * 2; break;
        case IMA: v = pos >> 1; from = pos & 1; break;
        case IMA_BLOCK:
            {
                uint32_t b = pos / s->spb;
                from = pos - b * s->spb;
                v = b * s->block;
                break;
            }
        default:
            from = pos % s->samples;
            v = pos / s->samples * s->frame;
            break;
        }
        const uint8_t *p = NULL;
        if (s->code == IMA_BLOCK)
        {
            uint32_t inside = 4 + (from >> 1);
            if (!from)
            {
                p = fetch(d, s, c, v, &have);
                if (!p || have < 4) return false;
                ch->now.a = (int16_t)le16(p);
                ch->now.b = p[2] > 88 ? 88 : p[2];
            }
            p = fetch(d, s, c, v + inside, &have);
            if (!p) return false;
            take = least(n, least(s->spb - from, have * 2 - (from & 1)));
            ima_run(p, from & 1, take, out, step, &ch->now);
            n -= take;
            pos += take;
            out += take * step;
            continue;
        }
        p = fetch(d, s, c, v, &have);
        if (!p) return false;
        switch (s->code)
        {
        case PCM8:
            take = least(n, have);
            for (int i = 0; i < take; i++) out[i * step] = (int16_t)(p[i] << 8);
            break;
        case PCM16:
            take = least(n, have / 2);
            for (int i = 0; i < take; i++) out[i * step] = (int16_t)(s->big ? be16(p + 2*i) : le16(p + 2*i));
            break;
        case IMA:
            take = least(n, have * 2 - from);
            ima_run(p, from, take, out, step, &ch->now);
            break;
        default:
            take = s->samples - from;
            if (take > n) take = n;
            if (s->code == ADX) adx_part(s, p, from, take, out, step, &ch->now);
            else if (s->code == PSX) psx_part(p, from, take, out, step, &ch->now);
            else if (from || take < 14 || ((uintptr_t)p & 3)) dsp_part(p, from, take, out, step, ch->coef, &ch->now);
            else
            {
                int frames = least(n / 14u, have / 8);
                stream_dsp_frames(p, out, frames, step, ch->coef, &ch->now);
                take = frames * 14;
            }
            break;
        }
        n -= take;
        pos += take;
        out += take * step;
    }
    return true;
}

static bool has_history(const stream_t *s) { return s->code >= DSP && s->code != IMA_BLOCK; }

// Decodes n frames from s->pos, without crossing the loop end. Remembers the
// filter state at every mark on the way.
static bool run(decoder_t *d, stream_t *s, int n, int16_t *out)
{
    while (n > 0)
    {
        int take = n;
        if (has_history(s))
        {
            uint32_t k = s->pos / s->interval, into = s->pos - k * s->interval;
            if (!into && k == s->marked && k < MARKS)
            {
                for (int c = 0; c < s->out; c++) s->ch[c].mark[k] = s->ch[c].now;
                s->marked++;
            }
            take = least(take, s->interval - into);
        }
        for (int c = 0; c < s->out; c++)
            if (!channel_run(d, s, c, s->pos, take, out + (c ^ s->swap))) return false;
        s->pos += take;
        out += take * s->out;
        n -= take;
    }
    return true;
}

// Moves to a sample of the file with the exact filter state.
static bool go(decoder_t *d, stream_t *s, uint32_t to)
{
    if (s->code == IMA_BLOCK)
    {
        uint32_t from = to - to % s->spb;
        if (s->pos < from || s->pos > to) s->pos = from;
    }
    else if (!has_history(s)) s->pos = to;
    else
    {
        // The latest known state in front of the target.
        uint32_t best = s->pos, k = least(to / s->interval, s->marked - 1), at = k * s->interval;
        bool usable = best <= to;
        if (!usable || at > best)
        {
            best = at;
            for (int c = 0; c < s->out; c++) s->ch[c].now = s->ch[c].mark[k];
        }
        if (s->loops && s->context && s->loop_start <= to && s->loop_start > best)
        {
            best = s->loop_start;
            for (int c = 0; c < s->out; c++) s->ch[c].now = s->ch[c].loop;
        }
        if (s->table && to - best > s->table_step)
        {
            uint32_t entry = to / s->table_step;
            uint8_t raw[4 * MAX_CHANNELS];
            at = entry * s->table_step;
            uint32_t size = 4u * s->in;
            if (at > best && !dio_seek(d, s->table + entry * size, SEEK_SET) && dio_read(d, raw, size) == size)
            {
                best = at;
                for (int c = 0; c < s->out; c++)
                {
                    const uint8_t *p = raw + 4 * s->ch[c].slot;
                    s->ch[c].now.a = (int16_t)(s->big ? be16(p) : le16(p));
                    s->ch[c].now.b = (int16_t)(s->big ? be16(p + 2) : le16(p + 2));
                }
            }
        }
        s->pos = best;
    }
    int16_t skip[256];
    for (unsigned turn = 1; s->pos < to; turn++)
    {
        if (!run(d, s, least(to - s->pos, 256 / s->out), skip)) return false;
        if (!(turn & 63) && !decoder_continue()) return false;
    }
    return true;
}

static int read_stream(decoder_t *d, int16_t *out, int max)
{
    stream_t *s = d->priv;
    int n = synth_want(&s->clock, max), done = 0;
    while (done < n)
    {
        if (s->loops && s->pos >= s->loop_end)
        {
            if (s->context)
            {
                for (int c = 0; c < s->out; c++) s->ch[c].now = s->ch[c].loop;
                s->pos = s->loop_start;
            }
            else
            {
                // Keep the state of the first pass for the next time.
                if (!go(d, s, s->loop_start)) break;
                for (int c = 0; c < s->out; c++) s->ch[c].loop = s->ch[c].now;
                s->context = true;
            }
        }
        uint32_t left = (s->loops ? s->loop_end : s->total) - s->pos;
        int take = least(n - done, left);
        if (take <= 0 || !run(d, s, take, out + done * s->out)) break;
        done += take;
    }
    synth_advance(&s->clock, out, done, s->out);
    return done;
}

static uint64_t seek_stream(decoder_t *d, uint64_t frame)
{
    stream_t *s = d->priv;
    if (frame > s->clock.end) frame = s->clock.end;
    uint32_t to = frame;
    if (s->loops && frame >= s->loop_end)
        to = s->loop_start + (uint32_t)((frame - s->loop_start) % (s->loop_end - s->loop_start));
    if (!s->loops && to > s->total) to = s->total;
    bool whole = go(d, s, to);
    // Stopped by the user or a read error: report the place that was reached.
    return s->clock.pos = whole ? frame : frame - (to - s->pos);
}

static void close_stream(decoder_t *d)
{
    stream_t *s = d->priv;
    for (int c = 0; c < 2; c++)
    {
        free(s->ch[c].buf);
        free(s->ch[c].mark);
    }
    if (s->side) fclose(s->side);
    free(s);
    d->priv = NULL;
}

// --- Containers ------------------------------------------------------------

static bool grab(decoder_t *d, uint32_t at, void *to, uint32_t n)
{
    return at <= INT32_MAX && !dio_seek(d, at, SEEK_SET) && dio_read(d, to, n) == n;
}

static uint32_t u16(const stream_t *s, const uint8_t *p) { return s->big ? be16(p) : le16(p); }
static uint32_t u32(const stream_t *s, const uint8_t *p) { return s->big ? be32(p) : le32(p); }

static uint32_t word(decoder_t *d, const stream_t *s, uint32_t at)
{
    uint8_t p[4];
    return grab(d, at, p, 4) ? u32(s, p) : 0;
}

// 16 nibbles hold a frame header and 14 samples.
static uint32_t nibble_samples(uint32_t n) { return n / 16 * 14 + (n % 16 > 2 ? n % 16 - 2 : 0); }

static bool set_code(stream_t *s, unsigned codec)
{
    static const uint8_t code[4] = {PCM8, PCM16, DSP, IMA};
    if (codec > 3) return false;
    s->code = code[codec];
    return true;
}

// Coefficients, then a state of (gain,) scale, two samples at every use.
static bool dsp_info(decoder_t *d, stream_t *s, channel_t *ch, uint32_t at, bool gain)
{
    uint8_t p[48];
    if (!grab(d, at, p, 46 + 2 * gain)) return false;
    for (int i = 0; i < 16; i++) ch->coef[i] = (int16_t)u16(s, p + 2*i);
    const uint8_t *q = p + 32 + 2 * gain;
    ch->first = (stream_hist_t){(int16_t)u16(s, q + 2), (int16_t)u16(s, q + 4)};
    ch->loop = (stream_hist_t){(int16_t)u16(s, q + 8), (int16_t)u16(s, q + 10)};
    // All zero: the tool left the loop state out. Silence gives the same.
    if (u16(s, q + 6) || ch->loop.a || ch->loop.b) s->context = true;
    return true;
}

static bool open_rstm(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint8_t p[56];
    s->big = true;
    bool early = be16(h + 6) == 1;
    uint32_t head = base + (early ? be16(h + 12) : be32(h + 16)), zero = head + 8;
    if (!grab(d, head, p, 32) || memcmp(p, "HEAD", 4)) return false;
    uint32_t tracks = be32(p + 0x14), channels = be32(p + 0x1c);
    if (!grab(d, early ? zero : zero + be32(p + 0x0c), p, 52) || !set_code(s, p[0]) || s->code == IMA) return false;
    s->in = p[2];
    s->loops = p[1];
    s->rate = p[3] << 16 | be16(p + 4);
    s->loop_start = be32(p + 8);
    s->loop_end = s->total = be32(p + 12);
    s->start = base + be32(p + 16);
    s->block = be32(p + 24);
    s->spb = be32(p + 28);
    s->last = be32(p + 20) - 1;
    s->last_pad = be32(p + 40);
    s->table_step = be32(p + 44);
    if (s->in < 1 || s->in > MAX_CHANNELS) return false;
    s->ch[1].slot = 1;
    if (early)
    {
        for (int c = 0; c < 2 && c < s->in && s->code == DSP; c++)
            if (!dsp_info(d, s, &s->ch[c], head + 0x38 + 0x30 * c, true)) return false;
        s->out = s->in > 1 ? 2 : 1;
        s->table_step = 0;
        return true;
    }
    s->out = s->in > 1 ? 2 : 1;
    if (grab(d, zero + tracks, p, 12) && p[0])
    {
        uint32_t at = be32(p + 8);
        unsigned skip = p[1] ? 8 : 0;
        if (grab(d, zero + at, p, 12) && p[skip] && p[skip + 1] < s->in && p[skip + 2] < s->in)
        {
            s->ch[0].slot = p[skip + 1];
            s->ch[1].slot = p[skip + 2];
            s->out = p[skip] > 1 && s->in > 1 ? 2 : 1;
        }
    }
    for (int c = 0; c < s->out && s->code == DSP; c++)
    {
        uint32_t at = word(d, s, zero + channels + 8 + 8 * s->ch[c].slot);
        uint32_t info = word(d, s, zero + at + 4);
        if (!dsp_info(d, s, &s->ch[c], zero + (info ? info : at + 8), true)) return false;
    }
    uint32_t adpc = be32(h + 0x18);
    if (s->code == DSP && adpc && grab(d, base + adpc, p, 4) && !memcmp(p, "ADPC", 4)) s->table = base + adpc + 8;
    return true;
}

static uint32_t section(decoder_t *d, stream_t *s, uint32_t base, unsigned id, const char *name)
{
    uint8_t p[12];
    if (!grab(d, base + 16, p, 2)) return 0;
    for (unsigned i = 0, n = u16(s, p); i < n && i < 8; i++)
    {
        if (!grab(d, base + 20 + 12 * i, p, 12)) return 0;
        if (u16(s, p) != id) continue;
        uint32_t at = base + u32(s, p + 4);
        return grab(d, at, p, 4) && !memcmp(p, name, 4) ? at : 0;
    }
    return 0;
}

static bool ima_info(decoder_t *d, stream_t *s, channel_t *ch, uint32_t at)
{
    uint8_t p[8];
    if (!grab(d, at, p, 8)) return false;
    ch->first = (stream_hist_t){(int16_t)u16(s, p), p[2] > 88 ? 88 : p[2]};
    ch->loop = (stream_hist_t){(int16_t)u16(s, p + 4), p[6] > 88 ? 88 : p[6]};
    if (u32(s, p + 4)) s->context = true;
    return true;
}

// CSTM and FSTM differ in the magic and the usual byte order.
static bool open_cstm(decoder_t *d, stream_t *s, uint32_t base)
{
    uint8_t p[64];
    uint32_t info = section(d, s, base, 0x4000, "INFO"), data = section(d, s, base, 0x4002, "DATA");
    if (!info || !data || !grab(d, info, p, 32)) return false;
    uint32_t zero = info + 8, streams = zero + u32(s, p + 0x0c), tracks = zero + u32(s, p + 0x14);
    bool described = u16(s, p + 0x10) && u32(s, p + 0x14) != 0xffffffffu;
    uint32_t channels = zero + u32(s, p + 0x1c);
    if (!grab(d, streams, p, 56) || !set_code(s, p[0])) return false;
    s->loops = p[1];
    s->in = p[2];
    s->rate = u32(s, p + 4);
    s->loop_start = u32(s, p + 8);
    s->loop_end = s->total = u32(s, p + 12);
    s->last = u32(s, p + 16) - 1;
    s->block = u32(s, p + 20);
    s->spb = u32(s, p + 24);
    s->last_pad = u32(s, p + 36);
    s->table_step = u32(s, p + 44);
    uint32_t from = u32(s, p + 52);
    s->start = data + 8 + (from < 0x10000 ? from : 24);
    if (s->in < 1 || s->in > MAX_CHANNELS) return false;
    s->ch[1].slot = 1;
    s->out = s->in > 1 ? 2 : 1;
    if (described && word(d, s, tracks) && word(d, s, tracks) < 256)
    {
        uint32_t track = tracks + word(d, s, tracks + 8), list = track + word(d, s, track + 8);
        uint32_t count = word(d, s, list);
        if (count >= 1 && count <= s->in && grab(d, list + 4, p, 2) && p[0] < s->in && (count < 2 || p[1] < s->in))
        {
            s->out = count > 1 ? 2 : 1;
            s->ch[0].slot = p[0];
            s->ch[1].slot = p[1];
        }
    }
    for (int c = 0; c < s->out && s->code >= DSP; c++)
    {
        uint32_t at = channels + word(d, s, channels + 8 + 8 * s->ch[c].slot);
        uint32_t adpcm = at + word(d, s, at + 4);
        if (!(s->code == DSP ? dsp_info(d, s, &s->ch[c], adpcm, false) : ima_info(d, s, &s->ch[c], adpcm))) return false;
    }
    uint32_t table = s->code == DSP ? section(d, s, base, 0x4001, "SEEK") : 0;
    if (table) s->table = table + 8;
    return true;
}

static bool open_cwav(decoder_t *d, stream_t *s, uint32_t base)
{
    uint8_t p[32];
    uint32_t info = section(d, s, base, 0x7000, "INFO"), data = section(d, s, base, 0x7001, "DATA");
    if (!info || !data || !grab(d, info + 8, p, 24) || !set_code(s, p[0])) return false;
    s->loops = p[1];
    s->rate = u32(s, p + 4);
    s->loop_start = u32(s, p + 8);
    s->loop_end = s->total = u32(s, p + 12);
    uint32_t list = info + 28, n = u32(s, p + 20);
    if (n < 1 || n > MAX_CHANNELS) return false;
    s->in = n;
    s->out = n > 1 ? 2 : 1;
    for (int c = 0; c < s->out; c++)
    {
        uint32_t at = list + word(d, s, list + 8 + 8 * c);
        s->ch[c].start = data + 8 + word(d, s, at + 4);
        uint32_t adpcm = at + word(d, s, at + 12);
        if (s->code == DSP && !dsp_info(d, s, &s->ch[c], adpcm, false)) return false;
        if (s->code == IMA && !ima_info(d, s, &s->ch[c], adpcm)) return false;
    }
    return true;
}

static bool open_rwav(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint8_t p[32];
    s->big = true;
    uint32_t info = base + be32(h + 16), data = base + be32(h + 24), zero = info + 8;
    if (!grab(d, info, p, 4) || memcmp(p, "INFO", 4) || !grab(d, zero, p, 28) || !set_code(s, p[0]) || s->code == IMA)
        return false;
    s->loops = p[1];
    s->in = p[2];
    s->rate = p[3] << 16 | be16(p + 4);
    s->loop_start = be32(p + 8);
    s->total = be32(p + 12);
    if (s->code == DSP)
    {
        s->loop_start = nibble_samples(s->loop_start);
        s->total = nibble_samples(s->total);
    }
    s->loop_end = s->total;
    uint32_t list = be32(p + 16);
    if (s->in < 1 || s->in > MAX_CHANNELS) return false;
    s->out = s->in > 1 ? 2 : 1;
    for (int c = 0; c < s->out; c++)
    {
        uint32_t at = zero + word(d, s, zero + list + 4 * c);
        s->ch[c].start = data + 8 + word(d, s, at);
        if (s->code == DSP && !dsp_info(d, s, &s->ch[c], zero + word(d, s, at + 4), true)) return false;
    }
    return true;
}

static bool open_bwav(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    s->in = le16(h + 14) > MAX_CHANNELS ? 0 : le16(h + 14);
    if (!s->in) return false;
    s->out = s->in > 1 ? 2 : 1;
    for (int c = 0; c < s->out; c++)
    {
        uint8_t p[76];
        if (!grab(d, base + 16 + 76 * c, p, 76)) return false;
        unsigned codec = le16(p);
        if (codec > 1) return fail(d, "Unsupported BWAV coding");
        s->code = codec ? DSP : PCM16;
        s->ch[c].start = base + le32(p + 0x34);
        if (!c)
        {
            s->rate = le32(p + 4);
            s->total = le32(p + 12);
            s->loop_end = le32(p + 0x3c);
            s->loop_start = le32(p + 0x40);
            s->loops = s->loop_end != 0xffffffffu && s->loop_end;
        }
        for (int i = 0; i < 16; i++) s->ch[c].coef[i] = (int16_t)le16(p + 16 + 2*i);
    }
    return true;
}

typedef struct { uint32_t total, nibbles, rate, from, to; uint16_t scale, channels, block; bool loops; } dsp_head_t;

// The header of the GameCube SDK has no magic. Every field is checked.
static bool dsp_header(stream_t *s, const uint8_t *p, dsp_head_t *t, channel_t *ch)
{
    for (int turn = 0; turn < 2; turn++)
    {
        s->big = !turn;
        *t = (dsp_head_t){u32(s, p), u32(s, p + 4), u32(s, p + 8), u32(s, p + 16), u32(s, p + 20),
                          u16(s, p + 0x3e), u16(s, p + 0x4a), u16(s, p + 0x4c), u16(s, p + 12)};
        if (t->total && t->total <= 0x10000000 && t->nibbles && t->nibbles <= 0x20000000 && t->rate >= 4000 &&
            t->rate <= 96000 && u16(s, p + 12) <= 1 && !u16(s, p + 14) && !u16(s, p + 0x3c) && t->scale < 256) break;
        if (turn) return false;
    }
    int zero = 0;
    for (int i = 0; i < 16; i++) zero += !(ch->coef[i] = (int16_t)u16(s, p + 0x1c + 2*i));
    ch->first = (stream_hist_t){(int16_t)u16(s, p + 0x40), (int16_t)u16(s, p + 0x42)};
    ch->loop = (stream_hist_t){(int16_t)u16(s, p + 0x46), (int16_t)u16(s, p + 0x48)};
    if (u16(s, p + 0x44) || ch->loop.a || ch->loop.b) s->context = true;
    return zero < 16;
}

static bool same_header(const dsp_head_t *a, const dsp_head_t *b)
{
    return a->total == b->total && a->nibbles == b->nibbles && a->rate == b->rate && a->loops == b->loops;
}

static int byte_at(decoder_t *d, uint32_t at)
{
    uint8_t v;
    return grab(d, at, &v, 1) ? v : -1;
}

// "song_l.dsp" and "song_r.dsp". Either one plays both.
static bool find_partner(decoder_t *d, stream_t *s, const dsp_head_t *mine)
{
    static const char *const pair[][2] = {{"left", "right"}, {"Left", "Right"}, {"l", "r"}, {"L", "R"}};
    const char *dot = strrchr(d->path, '.');
    size_t room = strlen(d->path) + 8;
    uint8_t *p = dot ? aligned_alloc(32, 512 + ((room + 31) & -32)) : NULL;
    if (!p) return false;
    char *path = (char *)p + 512;
    for (int i = 0; i < 8 && !s->side; i++)
    {
        const char *here = pair[i/2][i & 1], *there = pair[i/2][!(i & 1)];
        size_t stem = dot - d->path, n = strlen(here);
        if (stem <= n || strncmp(dot - n, here, n)) continue;
        snprintf(path, room, "%.*s%s%s", (int)(stem - n), d->path, there, dot);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        setvbuf(f, NULL, _IONBF, 0);
        channel_t other = {0};
        dsp_head_t t;
        long size = 0;
        if (fread(p, 1, 512, f) >= 0x68 && dsp_header(s, p, &t, &other) && same_header(mine, &t) &&
            !fseek(f, 0, SEEK_END)) size = ftell(f);
        if (size <= 0x60) { fclose(f); continue; }
        s->side = f;
        s->side_size = size;
        s->swap = i & 1;
        s->ch[1] = other;
    }
    free(p);
    return s->side != NULL;
}

static bool open_dsp(decoder_t *d, stream_t *s, uint32_t base)
{
    uint8_t p[0x60];
    dsp_head_t t, u;
    if (!grab(d, base, p, sizeof(p)) || !dsp_header(s, p, &t, &s->ch[0])) return false;
    bool context = s->context;
    s->code = DSP;
    s->in = s->out = 1;
    s->total = t.total;
    s->rate = t.rate;
    s->loops = t.loops;
    s->loop_start = nibble_samples(t.from);
    s->loop_end = nibble_samples(t.to) + 1;
    if (s->loop_end > s->total) s->loop_end = s->total;
    s->ch[0].start = s->start = base + 0x60;
    uint32_t bytes = s->limit - base;
    static const uint32_t steps[] = {8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000,
                                     0xf000, 0x10000, 0x20000, 0x40000};
    channel_t second = {0};
    // Headers one after the other, then interleaved data.
    if (bytes > 0xc0 && grab(d, base + 0x60, p, sizeof(p)) && dsp_header(s, p, &u, &second) && same_header(&t, &u))
    {
        uint32_t start = base + 0xc0, data = bytes - 0xc0;
        if (t.channels > 2 && t.channels <= MAX_CHANNELS && t.block)
        {
            s->in = t.channels;
            start = base + 0x60 * t.channels;
            data = bytes - 0x60 * t.channels;
        }
        else s->in = 2;
        s->out = 2;
        s->ch[1] = second;
        s->ch[1].slot = 1;
        s->start = start;
        uint32_t step = t.block * 8u, need = (t.total + 13) / 14 * 8;
        if (!step)
        {
            // The first and the loop frame of the right channel tell the step.
            for (unsigned i = 0; i < sizeof(steps) / 4 && !step; i++)
            {
                uint32_t frame = s->loop_start / 14 * 8;
                if (steps[i] >= data || byte_at(d, start + steps[i]) != u.scale) continue;
                if (t.loops && context && byte_at(d, start + frame / steps[i] * steps[i] * 2 + steps[i] + frame % steps[i]) !=
                    (int)be16(p + 0x44) && be16(p + 0x44)) continue;
                step = steps[i];
            }
        }
        if (!step)
        {
            s->ch[0].start = start;
            s->ch[1].start = start + (data >= need * 2 && byte_at(d, start + need) == u.scale ? need : data / 2 & ~7u);
            return true;
        }
        s->block = step;
        s->spb = step / 8 * 14;
        s->last = (t.total - 1) / s->spb;
        // Tools pad the last block, or cut it to its used frames.
        uint32_t rest = ((t.total - s->last * s->spb) + 13) / 14 * 8, before = s->last * step * s->in;
        s->last_pad = data - before >= step * s->in ? step : data > before ? (data - before) / s->in & ~7u : step;
        if (s->last_pad < rest) s->last_pad = rest;
        return true;
    }
    // Two complete files in one.
    uint32_t used = 0x60 + (t.total + 13) / 14 * 8;
    static const uint8_t align[] = {1, 8, 16, 32, 128};
    for (int i = 0; i < 6; i++)
    {
        uint32_t at = i < 5 ? (used + align[i] - 1) / align[i] * align[i] : bytes / 2;
        if (at < used || at + 0x60 >= bytes || !grab(d, base + at, p, sizeof(p)) || !dsp_header(s, p, &u, &second) ||
            !same_header(&t, &u)) continue;
        s->in = s->out = 2;
        s->ch[1] = second;
        s->ch[1].start = base + at + 0x60;
        return true;
    }
    grab(d, base, p, sizeof(p));
    dsp_header(s, p, &t, &s->ch[0]);        // The byte order of this file again
    if (base == 0 && d->path && find_partner(d, s, &t))
    {
        s->in = s->out = 2;
        s->ch[1].start = 0x60;
    }
    s->context = context;
    return true;
}

static bool open_strm(decoder_t *d, stream_t *s, uint32_t base)
{
    uint8_t p[0x50];
    if (!grab(d, base + 0x10, p, 0x50) || memcmp(p, "HEAD", 4) || p[8] > 2) return false;
    s->code = p[8] == 2 ? IMA_BLOCK : p[8] ? PCM16 : PCM8;
    s->loops = p[9];
    s->in = p[10];
    s->rate = le16(p + 12);
    s->loop_start = le32(p + 16);
    s->loop_end = s->total = le32(p + 20);
    s->start = base + le32(p + 24);
    s->last = le32(p + 28) - 1;
    s->block = le32(p + 32);
    s->spb = le32(p + 36);
    s->last_pad = le32(p + 40);
    if (s->in < 1 || s->in > 8) return false;
    s->out = s->in > 1 ? 2 : 1;
    s->ch[1].slot = 1;
    return true;
}

static bool open_swav(decoder_t *d, stream_t *s, uint32_t base)
{
    uint8_t p[24];
    if (!grab(d, base + 0x10, p, 24) || memcmp(p, "DATA", 4) || !set_code(s, p[8] == 2 ? 3 : p[8] < 2 ? p[8] : 9)) return false;
    s->in = s->out = 1;
    s->loops = p[9];
    s->rate = le16(p + 10);
    uint32_t words = le32(p + 16), head = le16(p + 14);
    if (words > 0x1000000) return false;
    words += head;
    s->ch[0].start = base + 0x24;
    unsigned per = s->code == PCM8 ? 4 : s->code == PCM16 ? 2 : 8;
    if (s->code == IMA)
    {
        // The first word is the state, and counts in the loop start.
        s->ch[0].start += 4;
        s->ch[0].first = (stream_hist_t){(int16_t)le16(p + 20), p[22] > 88 ? 88 : p[22]};
        words -= words > 0;
        head -= head > 0;
    }
    s->total = s->loop_end = words * per;
    s->loop_start = head * per;
    return true;
}

static bool open_adx(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint8_t p[0x48];
    uint32_t start = be16(h + 2) + 4u;
    unsigned type = h[4], version = h[0x12];
    if (type == 0x10 || type == 0x11) return fail(d, "AHX is not supported");
    if (type < 2 || type > 4 || h[5] != 18 || h[6] != 4 || start < 0x14) return false;
    if (h[0x13] == 8 || h[0x13] == 9) return fail(d, "Encrypted ADX");
    memset(p, 0, sizeof(p));
    if (!grab(d, base, p, least(start, sizeof(p)))) return false;
    s->big = true;
    s->code = ADX;
    s->in = h[7];
    if (s->in < 1 || s->in > 8) return false;
    s->out = s->in > 1 ? 2 : 1;
    s->ch[1].slot = 1;
    s->start = base + start;
    s->block = 18;
    s->spb = 32;
    s->last = UINT32_MAX;
    uint32_t rate = be32(h + 8);
    s->rate = rate;
    s->total = be32(h + 12);
    if (rate < 1000) return false;
    // The second type picks one of four fixed filters per frame.
    static const int16_t fixed[4][2] = {{0, 0}, {0xf00, 0}, {0x1cc0, -0xd00}, {0x1880, -0xdc0}};
    if (type == 2) memcpy(s->adx, fixed, sizeof(fixed));
    else
    {
        double z = cos(2 * 3.14159265358979 * be16(h + 0x10) / rate), a = 1.41421356237310 - z, b = 0.41421356237310;
        double c = (a - sqrt((a + b) * (a - b))) / b;
        s->adx[0][0] = (int)(c * 8192);
        s->adx[0][1] = (int)(c * c * -4096);
    }
    s->adx_type = type;
    uint32_t loops = 0x14;
    if (version == 4)
    {
        loops = 0x18 + (s->in > 1 ? 4 * s->in : 8);
        for (int c = 0; c < s->out; c++)
            s->ch[c].first = (stream_hist_t){(int16_t)be16(p + 0x18 + 4*c), (int16_t)be16(p + 0x1a + 4*c)};
    }
    // The copyright text fills the last six bytes of the header.
    if ((version == 3 || version == 4) && start >= loops + 0x18 + 6 && loops + 0x18 <= sizeof(p) && be32(p + loops + 4))
    {
        s->loops = true;
        s->loop_start = be32(p + loops + 8);
        s->loop_end = be32(p + loops + 16);
    }
    return true;
}

// The loop of a VAG is in the flag byte of its frames: 1 end, 2 repeat, 4 start.
static void vag_loop(decoder_t *d, stream_t *s, uint32_t frames)
{
    uint8_t p[16];
    uint32_t end = frames, look = frames > 64 ? frames - 64 : 0;
    // Only the last end marker counts. Trailing terminators are silent.
    while (end > look && (!grab(d, (uint32_t)locate(s, 0, (end - 1) * 16), p, 2) || !(p[1] & 1) || (p[1] & 15) == 7)) end--;
    if (end == look)
    {
        while (frames > 1 && grab(d, (uint32_t)locate(s, 0, (frames - 1) * 16), p, 2) && (p[1] & 15) == 7) frames--;
        s->total = frames * 28;
        return;
    }
    s->total = end * 28;
    if (!(p[1] & 2)) return;
    uint32_t mark = end;
    for (uint32_t i = 0; i < end; i++)
    {
        if (!grab(d, (uint32_t)locate(s, 0, i * 16), p, 2)) return;
        if (p[1] & 4) { mark = i; break; }
        if (!(i & 1023) && !decoder_continue()) return;
    }
    s->loops = mark < end;
    s->loop_start = mark * 28;
    s->loop_end = s->total;
}

static bool open_vag(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint32_t version = be32(h + 4), size = be32(h + 12), start = 0x30;
    s->code = PSX;
    s->in = 1;
    s->rate = be32(h + 16);
    if (h[3] == 'i')
    {
        s->in = 2;
        s->block = le32(h + 8);
        start = 0x800;
    }
    else if (h[3] == '2') s->in = 2, s->block = 0x800, start = 0x40;
    else if (h[3] == '1' || version == 0x20001 || version == 0x30000)
    {
        if (h[0x1e] > 1 && h[0x1e] <= 8) s->in = h[0x1e], s->block = 16, size /= s->in;
        if (h[3] == '1') start = 0x40;
    }
    else if (h[3] != 'p') return false;
    if (s->block % 16 || s->block > 0x100000) return false;
    s->out = s->in > 1 ? 2 : 1;
    s->ch[1].slot = 1;
    s->last = UINT32_MAX;
    s->spb = s->block / 16 * 28;
    s->ch[0].start = s->start = base + start;
    if (s->start >= s->limit) return false;
    uint32_t most = (s->limit - s->start) / s->in;
    if (!size || size > most) size = most;
    if (size < 16) return false;
    s->total = size / 16 * 28;
    vag_loop(d, s, size / 16);
    return true;
}

static bool open_ast(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint8_t p[8];
    if (be16(h + 8) != 1) return fail(d, "Unsupported AST coding");
    s->code = PCM16;
    s->big = h[0] == 'S';
    s->in = u16(s, h + 12) > 8 ? 0 : u16(s, h + 12);
    if (!s->in || !grab(d, base + 0x40, p, 8) || (memcmp(p, "BLCK", 4) && memcmp(p, "KCLB", 4))) return false;
    s->out = s->in > 1 ? 2 : 1;
    s->ch[1].slot = 1;
    s->loops = u16(s, h + 14) != 0;
    s->rate = u32(s, h + 16);
    s->total = u32(s, h + 20);
    s->loop_start = u32(s, h + 24);
    s->loop_end = u32(s, h + 28);
    s->start = base + 0x40;
    s->gap = 32;
    s->block = u32(s, p + 4);
    s->spb = s->block / 2;
    if (s->spb) s->last = (s->total - 1) / s->spb;
    if (s->spb && s->last && s->last < 0x10000)
        s->last_pad = word(d, s, s->start + s->last * (s->block * s->in + 32) + 4);
    else s->last_pad = s->block;
    return true;
}

// --- Open ------------------------------------------------------------------

static uint32_t frame_bytes(const stream_t *s, uint32_t pos)
{
    switch (s->code)
    {
    case PCM8: return pos + 1;
    case PCM16: return pos * 2 + 2;
    case IMA: return pos / 2 + 1;
    case IMA_BLOCK: return pos / s->spb * s->block + 5 + pos % s->spb / 2;
    default: return (pos / s->samples + 1) * s->frame;
    }
}

// True if sample pos of every channel is inside the file.
static bool present(const stream_t *s, uint32_t pos)
{
    for (int c = 0; c < s->out; c++)
        if (locate(s, c, frame_bytes(s, pos) - 1) >= (in_side(s, c) ? s->side_size : s->limit)) return false;
    return true;
}

static bool finish(decoder_t *d, track_info_t *info, stream_t *s, const char *name)
{
    static const uint8_t frame[] = {1, 2, 8, 1, 1, 18, 16}, samples[] = {1, 1, 14, 2, 2, 32, 28};
    uint32_t rate = s->rate;
    s->frame = frame[s->code];
    s->samples = samples[s->code];
    if (s->block)
    {
        // The sample count of a block follows from its size, whatever the file says.
        uint32_t full = s->code == IMA_BLOCK ? s->block < 8 ? 0 : (s->block - 4) * 2 : s->block / s->frame * s->samples;
        if (s->block > 0x1000000 || s->block % s->frame || !full) return false;
        if (s->code != IMA_BLOCK || !s->spb || s->spb > full) s->spb = full;
        if (s->spb < full && s->code != IMA_BLOCK) return false;
        if (s->last_pad == 0 || s->last_pad > s->block) s->last_pad = s->block;
    }
    if (!s->total || s->total > 0x40000000 || rate < 1000 || rate > 200000) return fail(d, "No audio data");
    if (s->block && s->last != UINT32_MAX && s->last != (s->total - 1) / s->spb) s->last = (s->total - 1) / s->spb;
    if (!present(s, s->total - 1))
    {
        // Cut short: play what is there.
        uint32_t low = 0, high = s->total - 1;
        while (low < high)
        {
            uint32_t mid = low + (high - low) / 2;
            if (present(s, mid)) low = mid + 1;
            else high = mid;
        }
        s->total = low;
        if (s->block && s->last >= low / s->spb) s->last = UINT32_MAX;
        while (s->total && !present(s, s->total - 1)) s->total -= least(s->total, s->samples);
        if (!s->total) return fail(d, "No audio data");
    }
    if (s->loop_end > s->total || s->loop_start >= s->loop_end) s->loops = false;
    if (s->loops && s->loop_end - s->loop_start < 16) s->loops = false;
    if (s->loops)
        synth_length(&s->clock, s->loop_start + (uint64_t)(s->loop_end - s->loop_start) * SYNTH_LOOPS, SYNTH_FADE * rate);
    else synth_length(&s->clock, s->total, 0);

    snprintf(info->codec, sizeof(info->codec), "%s", name);
    info->rate = rate;
    info->channels = s->out;
    info->bits = s->code == PCM8 ? 8 : 16;
    info->total_frames = s->clock.end;
    info->gapless = true;
    info->kbps = (uint64_t)rate * s->out * s->frame * 8 / s->samples / 1000;
    if (d->probing) return true;

    s->room = !s->block ? s->out > 1 ? 2 * NEAR : NEAR : s->block < FINE ? GATHER : s->block <= NEAR ? s->block : 2 * NEAR;
    s->interval = (s->total / MARKS / s->samples + 1) * s->samples;
    if (s->table_step < 14 || s->table_step % 14 || s->table_step > 0x1000000) s->table = 0;
    for (int c = 0; c < s->out; c++)
    {
        channel_t *ch = &s->ch[c];
        ch->buf = aligned_alloc(32, (s->room + 63) & ~31u);
        ch->mark = has_history(s) ? malloc(MARKS * sizeof(stream_hist_t)) : NULL;
        if (!ch->buf || (has_history(s) && !ch->mark)) return fail(d, "Out of memory");
        ch->now = ch->first;
        if (ch->mark) ch->mark[0] = ch->first;
    }
    s->marked = 1;
    return true;
}

bool stream_open_at(decoder_t *d, track_info_t *info, uint32_t base, uint32_t size)
{
    uint8_t h[64];
    memset(h, 0, sizeof(h));
    stream_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s) return fail(d, "Out of memory");
    d->ops = &stream_ops;
    uint32_t file = d->file_size;
    if (base >= file || file - base < 48 || !grab(d, base, h, least(sizeof(h), file - base))) return fail(d, "No audio data");
    s->limit = size && size < file - base ? base + size : file;
    s->last = UINT32_MAX;
    s->big = be16(h + 4) == 0xfeff;
    const char *name = "";
    bool ok = false;
    if (!memcmp(h, "RSTM", 4)) name = "BRSTM", ok = open_rstm(d, s, base, h);
    else if (!memcmp(h, "CSTM", 4)) name = "BCSTM", ok = open_cstm(d, s, base);
    else if (!memcmp(h, "FSTM", 4)) name = "BFSTM", ok = open_cstm(d, s, base);
    else if (!memcmp(h, "RWAV", 4)) name = "BRWAV", ok = open_rwav(d, s, base, h);
    else if (!memcmp(h, "CWAV", 4)) name = "BCWAV", ok = open_cwav(d, s, base);
    else if (!memcmp(h, "FWAV", 4)) name = "BFWAV", ok = open_cwav(d, s, base);
    else if (!memcmp(h, "BWAV", 4)) name = "BWAV", ok = open_bwav(d, s, base, h);
    else if (!memcmp(h, "STRM", 4) && !memcmp(h + 16, "HEAD", 4)) s->big = false, name = "STRM", ok = open_strm(d, s, base);
    else if (!memcmp(h, "STRM", 4) || !memcmp(h, "MRTS", 4)) name = "AST", ok = open_ast(d, s, base, h);
    else if (!memcmp(h, "SWAV", 4)) s->big = false, name = "SWAV", ok = open_swav(d, s, base);
    else if (!memcmp(h, "VAG", 3)) name = "VAG", ok = open_vag(d, s, base, h);
    else if (h[0] == 0x80 && !h[1]) name = "ADX", ok = open_adx(d, s, base, h);
    else name = "DSP", ok = open_dsp(d, s, base);
    if (ok && finish(d, info, s, name)) return true;
    if (!d->error[0]) fail(d, "Damaged stream header");
    return false;
}

static bool open_stream(decoder_t *d, track_info_t *info) { return stream_open_at(d, info, 0, 0); }

const decoder_ops_t stream_ops = {.open = open_stream, .seek = seek_stream, .close = close_stream, .read16 = read_stream};
