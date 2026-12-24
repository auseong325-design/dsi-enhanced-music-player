// Windows Media Audio in ASF files: position, time stamps and output.
#include <stdlib.h>
#include <string.h>
#include "mdct.h"
#include "wma.h"

enum { CALIBRATE = 8 };         // Objects that tell how time stamps and frames relate

// Shares of the speakers in left and right, together at most 1 in Q30.
void wma_speakers(int32_t mix[2][8], int channels, uint32_t mask)
{
    // Speaker bits in WAVE order: FL FR FC LFE BL BR FLC FRC BC SL SR
    static const uint32_t guess[9] = {0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x13f, 0x63f};
    static const int16_t left[11] = {1000, 0, 707, 0, 707, 0, 707, 0, 500, 707, 0};
    static const int16_t right[11] = {0, 1000, 707, 0, 0, 707, 0, 707, 500, 0, 707};
    if (__builtin_popcount(mask & 0x7ff) != channels) mask = guess[channels];
    int gain[2][8] = {{0}}, sum[2] = {0};
    for (int b = 0, k = 0; b < 11 && k < channels; b++)
        if (mask >> b & 1)
        {
            sum[0] += gain[0][k] = left[b];
            sum[1] += gain[1][k++] = right[b];
        }
    int top = sum[0] > sum[1] ? sum[0] : sum[1];
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < channels; k++) mix[c][k] = top ? (int32_t)((int64_t)gain[c][k] * (1 << 30) / top) : 0;
}

static void close_wma(decoder_t *d)
{
    wma_t *w = d->priv;
    if (!w) return;
    if (w->codec) w->codec->close(w);
    asf_close(&w->asf);
    free(w);
    d->priv = NULL;
}

// Time of an object in 1/65536 frames.
static int64_t frame_time(const wma_t *w, uint32_t ms)
{
    int64_t t = (int64_t)ms - w->asf.preroll;
    if (t < 0) t = 0;
    // rate / 1000 / frame_len, with 16 bits of fraction
    int64_t part = 125 * (int64_t)w->frame_len, v = t * w->asf.s.rate * 64;
    return v / part * 128 + v % part * 128 / part;
}

static inline bool first_object(const wma_t *w) { return w->asf.from == w->first_packet && w->asf.object == w->first_object; }

// Frames that end before the object of the last block.
static int64_t frames_before(const wma_t *w)
{
    // The first object has no part of an earlier frame and does not fit in.
    if (first_object(w)) return 0;
    int64_t t = frame_time(w, w->asf.time) - w->offset;
    if (!w->codec->count) return (t + 32768) >> 16;
    if (w->reservoir) return t < 0 ? 0 : t >> 16;
    int64_t object = (t / w->object_blocks + 32768) >> 16;
    object += (int8_t)(w->asf.object - w->first_object - (uint8_t)object);
    return object < 0 ? 0 : object * w->object_blocks;
}

// Reads the first objects to learn the offset between time and frames.
static void calibrate(wma_t *w)
{
    asf_t *a = &w->asf;
    int64_t low = 0, high = 0, frames = 0;
    unsigned objects = 0, blocks = 0;
    const uint8_t *p;
    asf_jump(a, 0);
    while (objects <= CALIBRATE && blocks < 256 && (p = asf_block(a)))
    {
        if (!a->part)
        {
            int64_t t = frame_time(w, a->time) - (frames << 16);
            if (!objects) w->first_object = a->object, w->first_packet = a->from;
            // The first one starts without a part of an earlier frame.
            if (objects == (w->reservoir ? 1 : 0)) low = high = t;
            if (t < low) low = t;
            if (t > high && objects) high = t;
            objects++;
        }
        else if (objects == 1) w->object_blocks = a->part + 1;
        frames += w->codec->count(w, p) - (w->reservoir && !blocks);
        blocks++;
    }
    if (objects < 2)
    {
        w->offset = w->reservoir ? -65536 : 0;
        w->timing = objects ? TIMED : UNTIMED;
        return;
    }
    if (!w->reservoir)
    {
        w->offset = 0;
        w->timing = TIMED;
        return;
    }
    // Good files stay in a window of half a frame.
    w->offset = (low + high) / 2 - 32768;
    w->timing = high - low > 40000 ? LOOSE : TIMED;
}

// Samples up to the end of the last frame in the file, 0 if unknown.
static uint64_t available(wma_t *w)
{
    asf_t *a = &w->asf;
    int64_t frames = -1;
    for (uint32_t back = 1; frames < 0 && back <= 4096 && !a->stopped; back *= 4)
    {
        uint32_t from = back < a->packets ? a->packets - back : 0;
        const uint8_t *p;
        asf_jump(a, from);
        while ((p = asf_block(a)))
        {
            if (!a->part) frames = frames_before(w);
            if (frames < 0) continue;
            frames += w->codec->count(w, p);
            if (w->reservoir && !a->part && first_object(w)) frames--;
        }
        if (!from) break;
    }
    // The last frame has a second half.
    int64_t samples = (frames + 1) * w->frame_len - w->latency;
    return samples > 0 ? samples : 0;
}

// The last packet up to this one with a block where decoding can start.
static uint32_t restart_packet(wma_t *w, uint32_t packet)
{
    asf_t *a = &w->asf;
    for (uint32_t time, found; packet > w->first_packet && !a->stopped; packet--)
    {
        if (!asf_time(a, packet, packet + 1, &time, &found)) continue;
        asf_jump(a, packet);
        const uint8_t *p = asf_block(a);
        if (p && a->from == packet && w->codec->restart(w, p)) return packet;
    }
    return 0;
}

static void start(wma_t *w, uint32_t packet)
{
    asf_jump(&w->asf, packet);
    w->codec->jump(w, !packet);
    w->tail = false;
    w->have = 0;
    w->next = -(int64_t)w->latency;
}

static bool pull(wma_t *w);

// The same for a codec that has to look at the frames themselves.
static uint64_t scan(wma_t *w)
{
    asf_t *a = &w->asf;
    uint32_t packet = a->packets;
    for (int tries = 0; tries < 3 && packet > w->first_packet && !a->stopped; tries++)
    {
        packet = restart_packet(w, packet - 1);
        start(w, packet);
        w->scan = w->settling = true;
        bool any = false;
        while (pull(w)) any = true;
        w->scan = w->settling = false;
        if (any) return w->next;
        if (!packet) break;
    }
    return 0;
}

static bool setup(decoder_t *d, track_info_t *info)
{
    wma_t *w = d->priv = calloc(1, sizeof(*w));
    if (!w) return false;
    asf_t *a = &w->asf;
    if (!asf_open(a, d, info)) return false;
    const asf_stream_t *f = &a->s;
    if (f->tag == WMA_VOICE || f->tag == WMA_VOICE9) return wma_fail(w, "WMA Voice not supported");
    if (f->tag < WMA_V1 || f->tag > WMA_LOSSLESS)
    {
        snprintf(d->error, sizeof(d->error), "Unknown audio codec 0x%x", f->tag);
        return false;
    }
    if (!f->block || !f->rate || !f->channels) return wma_fail(w, "Damaged header");
    w->codec = f->tag == WMA_PRO ? &wma_pro : f->tag == WMA_LOSSLESS ? &wma_lossless : &wma_std;
    w->object_blocks = 1;
    w->channels = f->channels > 2 ? 2 : f->channels;
    if (!w->codec->open(w)) return false;
    snprintf(info->codec, sizeof(info->codec), "%s", f->tag == WMA_PRO ? "WMAPRO" : f->tag == WMA_LOSSLESS ? "WMALL" : "WMA");
    info->rate = f->rate;
    info->channels = w->channels;
    info->bits = w->bits;
    info->kbps = (f->bytes + 62) / 125;
    uint64_t skip = (uint64_t)a->preroll * 10000;
    if (a->play > skip && (a->play - skip) / 10000000 < 1000000)
        info->total_frames = ((a->play - skip) * f->rate + 5000000) / 10000000;
    return true;
}

static int read_wide(decoder_t *d, int32_t *out, int max);
static int read_narrow(decoder_t *d, int16_t *out, int max);
static uint64_t seek(decoder_t *d, uint64_t frame);
static bool open_wma(decoder_t *d, track_info_t *info);
static const decoder_ops_t narrow_ops = {.open = open_wma, .seek = seek, .close = close_wma, .read16 = read_narrow};

static bool open_wma(decoder_t *d, track_info_t *info)
{
    if (!setup(d, info)) return false;
    wma_t *w = d->priv;
    if (d->probing) return true;
    if (!asf_start(&w->asf)) return wma_fail(w, "Out of memory");
    w->asf.poll = true;
    if (w->codec->check && !w->codec->check(w)) return false;
    if (w->codec->count)
    {
        calibrate(w);
        uint64_t there = w->timing == UNTIMED ? 0 : available(w);
        if (there && (!info->total_frames || info->total_frames > there)) info->total_frames = there;
        info->gapless = w->timing == TIMED;
    }
    else
    {
        w->timing = asf_block(&w->asf) ? TIMED : UNTIMED;
        w->first_object = w->asf.object;
        w->first_packet = w->asf.from;
        uint64_t there = w->timing == TIMED ? scan(w) : 0;
        if (there) info->total_frames = there;
        info->gapless = there;
    }
    w->asf.poll = false;
    w->total = info->total_frames ? info->total_frames : INT64_MAX;
    start(w, 0);
    if (w->bits <= 16) d->ops = &narrow_ops;
    return true;
}

static bool probe(decoder_t *d, track_info_t *info) { return setup(d, info); }

// The next frame of the codec and its place.
static bool pull(wma_t *w)
{
    asf_t *a = &w->asf;
    w->have = 0;
    for (;;)
    {
        // The one before the position overlaps with it.
        int n = w->codec->frame(w, w->next + 2 * (int64_t)w->frame_len > (int64_t)w->pos);
        if (n > 0)
        {
            w->at = w->next;
            w->have = n;
            w->next += n;
            return true;
        }
        if (w->tail) return false;
        const uint8_t *p = asf_block(a);
        if (!p && a->stopped) return false;
        w->tail = !p;
        w->codec->block(w, p, p && a->lost);
        if (!p || a->part || w->timing == UNTIMED) continue;
        if (w->codec->restart ? !w->fresh : !(w->settling || a->lost)) continue;
        int64_t next = (frames_before(w) + w->lead) * w->frame_len - w->latency;
        // Behind a gap in the file go on where the time stamp says.
        if (w->settling || (next > w->next && w->timing == TIMED)) w->next = next;
    }
}

// The last packet from which the codec gets this frame: its first object
// starts with at most that many frames done. 0 if it cannot tell.
static uint32_t find_packet(wma_t *w, int64_t need)
{
    asf_t *a = &w->asf;
    if (need <= 0 || w->timing == UNTIMED || w->chained) return 0;
    // From times to frames as in frames_before(), the other way round.
    int64_t t = w->offset;
    if (w->reservoir) t += (need + 1) << 16;
    else t += ((need / w->object_blocks * w->object_blocks) << 16) + 32768;
    const uint32_t rate = w->asf.s.rate;
    uint32_t low = 0, high = a->packets, low_ms = a->preroll;
    uint64_t limit = low_ms + (t > 0 ? ((uint64_t)t * w->frame_len / rate * 1000 >> 16) : 0);
    uint64_t high_ms = low_ms + (w->total < INT64_MAX ? w->total * 1000 / rate + 1000 : 36000000);
    if (a->index && limit > low_ms)
    {
        // The Simple Index is a first guess.
        uint8_t e[6];
        uint64_t k = limit / a->index_ms;
        if (k >= a->index_count) k = a->index_count ? a->index_count - 1 : 0;
        uint32_t time, found, guess = 0;
        dio_seek(a->d, a->index + 6 * (uint32_t)k, SEEK_SET);
        if (a->index_count && dio_read(a->d, e, 6) == 6) guess = le32(e);
        if (guess && guess < high && asf_time(a, guess, high, &time, &found))
        {
            if (time < limit) low = found, low_ms = time;
            else high = guess, high_ms = time;
        }
    }
    for (int tries = 1; high - low > 1 && tries < 64 && !a->stopped; tries++)
    {
        // Interpolate twice, then halve.
        uint32_t guess = low + (high - low) / 2, time, found;
        if (tries % 3 && limit >= low_ms && limit < high_ms) guess = low + (uint64_t)(high - low) * (limit - low_ms) / (high_ms - low_ms);
        if (guess <= low) guess = low + 1;
        if (guess >= high) guess = high - 1;
        if (!asf_time(a, guess, high, &time, &found)) high = guess;
        else if (time < limit) low = found, low_ms = time;
        else high = guess, high_ms = time;
    }
    return low <= w->first_packet ? 0 : low;
}

static uint64_t seek(decoder_t *d, uint64_t frame)
{
    wma_t *w = d->priv;
    asf_t *a = &w->asf;
    if (frame >= w->total) return w->pos = w->total;
    a->poll = w->settling = true;
    // Close enough to go on from here?
    bool ahead = w->have ? (int64_t)frame >= w->at : (int64_t)frame >= w->next + (int64_t)w->frame_len;
    if (!ahead || (!w->chained && (int64_t)frame > w->next + (int64_t)(w->asf.s.rate / 4)))
    {
        // The frame before this one must be whole as well, for the overlap.
        int64_t need = (int64_t)((frame + w->latency) / w->frame_len) - (w->reservoir ? 2 : w->latency ? 1 : 0);
        for (int more = 0; more <= 16; more += 8)
        {
            uint32_t packet = find_packet(w, need - more);
            if (w->codec->restart) packet = restart_packet(w, packet);
            start(w, packet);
            w->pos = frame;
            w->trouble = INT64_MIN;
            while (!w->have || w->at + w->have <= (int64_t)frame)
                if (!pull(w) || !decoder_continue()) break;
            // The codec may have missed something from before. Try with more.
            if (!packet || a->stopped || w->trouble < (int64_t)frame - 2 * (int64_t)w->frame_len) break;
        }
    }
    w->pos = frame;
    while (!w->have || w->at + w->have <= (int64_t)frame)
        if (!pull(w) || !decoder_continue()) break;
    if (w->have && w->at > (int64_t)frame) w->pos = w->at;
    w->settling = a->poll = false;
    return w->pos;
}

// Samples at the position, at most max. Before out[]: *gap of them are missing.
static int samples(wma_t *w, int max, uint32_t *offset, bool *gap)
{
    if (w->pos >= w->total) return 0;
    if ((uint64_t)max > w->total - w->pos) max = w->total - w->pos;
    while (!w->have || w->at + w->have <= (int64_t)w->pos)
        if (!pull(w)) return 0;
    int64_t skip = (int64_t)w->pos - w->at;
    *gap = skip < 0;
    uint64_t n = *gap ? (uint64_t)-skip : w->have - (uint64_t)skip;
    *offset = *gap ? 0 : skip;
    return n < (uint64_t)max ? (int)n : max;
}

static int read_wide(decoder_t *d, int32_t *out, int max)
{
    wma_t *w = d->priv;
    int done = 0, n;
    uint32_t offset;
    bool gap;
    while (done < max && (n = samples(w, max - done, &offset, &gap)) > 0)
    {
        int32_t *p = out + done * w->channels;
        if (gap) memset(p, 0, n * w->channels * 4);
        else if (w->whole)
        {
            int up = 32 - w->bits;
            for (int ch = 0; ch < w->channels; ch++)
                for (int i = 0; i < n; i++) p[i * w->channels + ch] = (int32_t)((uint32_t)w->out[ch][offset + i] << up);
        }
        else if (w->channels == 1) mdct_store1(p, w->out[0] + offset, n);
        else mdct_store2(p, w->out[0] + offset, w->out[1] + offset, n);
        w->pos += n;
        done += n;
    }
    return done;
}

static int read_narrow(decoder_t *d, int16_t *out, int max)
{
    wma_t *w = d->priv;
    int done = 0, n;
    uint32_t offset;
    bool gap;
    while (done < max && (n = samples(w, max - done, &offset, &gap)) > 0)
    {
        int16_t *p = out + done * w->channels;
        if (gap) memset(p, 0, n * w->channels * 2);
        else if (w->channels == 2 && !((uintptr_t)p & 3)) wma_pack16(p, w->out[0] + offset, w->out[1] + offset, n);
        else
            for (int ch = 0; ch < w->channels; ch++)
                for (int i = 0; i < n; i++) p[i * w->channels + ch] = w->out[ch][offset + i];
        w->pos += n;
        done += n;
    }
    return done;
}

const decoder_ops_t wma_ops = {.open = open_wma, .read = read_wide, .seek = seek, .close = close_wma, .probe = probe};
