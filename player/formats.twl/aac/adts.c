// AAC with ADTS headers. There is no index: the length is an estimate from samples of
// the file, and positions behind the known part are found by walking the headers, or
// estimated when that would take too long.
#include <stdlib.h>
#include <string.h>
#include "aac.h"
#include "../common/tags.h"

enum { HEADER = 7, MARKS = 1024, NEAR = 768 << 10, WARM = 2 };

typedef struct { uint32_t bytes; uint8_t skip, rate, channels, object; } head_t;

typedef struct {
    aac_t *aac;
    uint32_t start, end;            // Audio in the file
    uint8_t rate, object;           // All headers of a stream agree on these
    uint32_t packets, average;      // Estimated count, and 16.8 bytes per packet
    // Offsets of every step-th packet up to packet known, which lies at known_at
    uint32_t mark[MARKS], step, known, known_at;
    uint32_t next, at;              // Packet at the read position
    bool sure;                      // next is counted, not estimated
    unsigned channels, spf;
    uint32_t have, used;
    uint8_t *packet;
    int32_t *pcm;
} adts_t;

static bool parse(const uint8_t *h, head_t *f)
{
    if (h[0] != 0xff || (h[1] & 0xf6) != 0xf0) return false;
    f->skip = h[1] & 1 ? HEADER : HEADER + 2;
    f->object = (h[2] >> 6) + 1;
    f->rate = h[2] >> 2 & 15;
    f->channels = (h[2] & 1) << 2 | h[3] >> 6;
    f->bytes = (h[3] & 3) << 11 | h[4] << 3 | h[5] >> 5;
    return f->rate < 13 && f->bytes > f->skip;
}

static bool head_at(decoder_t *d, const adts_t *s, uint32_t at, head_t *f)
{
    uint8_t h[HEADER];
    return at + HEADER <= s->end && !dio_seek(d, at, SEEK_SET) && dio_read(d, h, HEADER) == HEADER && parse(h, f) &&
           (s->object == 0 || (f->rate == s->rate && f->object == s->object)) && at + f->bytes <= s->end;
}

// The first header from at on that others follow. NONE: not within limit bytes.
#define NONE UINT32_MAX
static uint32_t sync(decoder_t *d, const adts_t *s, uint32_t at, uint32_t limit)
{
    uint8_t part[256];
    limit = at + limit < s->end ? at + limit : s->end;
    while (at + HEADER <= limit)
    {
        uint32_t n = s->end - at < sizeof(part) ? s->end - at : sizeof(part);
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, part, n) != n) return NONE;
        for (uint32_t i = 0; i + 1 < n; i++)
        {
            if (part[i] != 0xff || (part[i+1] & 0xf6) != 0xf0) continue;
            head_t f;
            uint32_t p = at + i;
            int run = 0;
            while (run < 3 && head_at(d, s, p, &f)) p += f.bytes, run++;
            if (run == 3 || (run && p == s->end)) return at + i;
        }
        at += n - 1;
        if (!decoder_continue()) return NONE;
    }
    return NONE;
}

static void remember(adts_t *s, uint32_t packet, uint32_t at)
{
    if (packet != s->known + 1) return;
    s->known = packet;
    s->known_at = at;
    if (packet % s->step) return;
    if (packet / s->step == MARKS)
    {
        for (unsigned i = 1; i < MARKS / 2; i++) s->mark[i] = s->mark[2*i];
        s->step *= 2;
    }
    if (packet % s->step == 0) s->mark[packet / s->step] = at;
}

// Average size of a packet from up to 16 places of the file
static void measure(decoder_t *d, adts_t *s)
{
    uint32_t span = s->end - s->start, bytes = 0, count = 0;
    for (unsigned i = 0; i < 16; i++)
    {
        uint32_t at = span > 65536 ? sync(d, s, s->start + span / 16 * i, 8192) : s->start;
        head_t f;
        for (unsigned n = 0; at != NONE && (span <= 65536 || n < 12) && head_at(d, s, at, &f); n++)
            at += f.bytes, bytes += f.bytes, count++;
        if (span <= 65536) break;
    }
    s->average = count ? (uint32_t)(((uint64_t)bytes << 8) / count) : 256 << 8;
    s->packets = span <= 65536 && count ? count : (uint32_t)((((uint64_t)span << 8) + s->average / 2) / s->average);
}

static void adts_close(decoder_t *d)
{
    adts_t *s = d->priv;
    aac_close(s->aac);
    free(s->packet);
    free(s->pcm);
    free(s);
}

// Decodes the packet at the read position. False at the end.
static bool step(decoder_t *d, int32_t *pcm)
{
    adts_t *s = d->priv;
    head_t f;
    s->have = s->used = 0;
    if (!head_at(d, s, s->at, &f))
    {
        uint32_t at = s->at + HEADER < s->end ? sync(d, s, s->at, 1 << 20) : NONE;
        if (at == NONE || !head_at(d, s, at, &f)) return false;
        decoder_bad_frames++;
        s->at = at;
    }
    uint32_t n = f.bytes - f.skip;
    if (n > AAC_MAX_PACKET) n = AAC_MAX_PACKET;
    if (dio_seek(d, s->at + f.skip, SEEK_SET) || dio_read(d, s->packet, n) != n) return false;
    if (aac_decode(s->aac, s->packet, n, pcm) < 0) decoder_bad_frames++;
    s->at += f.bytes;
    s->next++;
    if (s->sure) remember(s, s->next, s->at);
    s->have = s->spf;
    return true;
}

static bool adts_open(decoder_t *d, track_info_t *info)
{
    adts_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s) return false;
    long end = d->file_size;
    s->start = format_tags(d, info, &end);
    s->end = end;
    s->step = 1;
    uint32_t at = sync(d, s, s->start, 1 << 16);
    head_t f;
    if (at == NONE || !head_at(d, s, at, &f))
    {
        uint8_t h[4];
        bool adif = !dio_seek(d, s->start, SEEK_SET) && dio_read(d, h, 4) == 4 && !memcmp(h, "ADIF", 4);
        snprintf(d->error, sizeof(d->error), adif ? "AAC with an ADIF header is not supported" : "No AAC frames found");
        return false;
    }
    s->start = s->at = s->known_at = s->mark[0] = at;
    s->rate = f.rate;
    s->object = f.object;
    static const int rates[13] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    aac_config_t c = {.object = f.object, .rate = rates[f.rate], .channels = f.channels};
    const char *error;
    s->aac = aac_open(&c, &error);
    s->packet = malloc(AAC_MAX_PACKET + AAC_PAD);
    s->pcm = malloc(AAC_MAX_FRAMES * 2 * sizeof(int32_t));
    if (!s->aac || !s->packet || !s->pcm)
    {
        snprintf(d->error, sizeof(d->error), "%s", s->aac ? "Out of memory" : error);
        return false;
    }
    measure(d, s);
    // The first packets tell about SBR and parametric stereo.
    s->spf = AAC_MAX_FRAMES;
    for (unsigned i = 0; i < 4 && step(d, s->pcm); i++) {}
    s->channels = aac_channels(s->aac);
    s->spf = aac_frames(s->aac);
    aac_restart(s->aac, 0);
    s->at = s->start;
    s->next = s->have = 0;
    s->sure = true;
    snprintf(info->codec, sizeof(info->codec), "%s", aac_name(s->aac));
    info->rate = c.rate * (s->spf > 1024 ? 2 : 1);
    info->channels = s->channels;
    info->bits = 24;
    info->total_frames = (uint64_t)s->packets * s->spf;
    info->kbps = (int)((uint64_t)s->average * info->rate / s->spf / (256 * 125));
    info->vbr = true;
    return true;
}

static int adts_read(decoder_t *d, int32_t *out, int max)
{
    adts_t *s = d->priv;
    if (s->used == s->have)
    {
        bool direct = (uint32_t)max >= s->spf;
        if (!step(d, direct ? out : s->pcm)) return 0;
        if (direct) return s->used = s->have;
    }
    uint32_t n = s->have - s->used;
    if (n > (uint32_t)max) n = max;
    memcpy(out, s->pcm + s->used * s->channels, n * s->channels * 4);
    s->used += n;
    return n;
}

static uint64_t adts_seek(decoder_t *d, uint64_t frame)
{
    adts_t *s = d->priv;
    uint32_t target = (uint32_t)(frame / s->spf), from = target > WARM ? target - WARM : 0;
    s->have = s->used = 0;
    uint32_t distance = from > s->known ? (uint32_t)((uint64_t)(from - s->known) * s->average >> 8) : 0;
    if (!distance || distance <= NEAR || d->exact_seek)
    {
        uint32_t i = from < s->known ? from / s->step : s->known / s->step;
        s->next = i * s->step;
        s->at = s->mark[i];
        if (from >= s->known) s->next = s->known, s->at = s->known_at;
        s->sure = true;
        for (head_t f; s->next < from && head_at(d, s, s->at, &f); )
        {
            s->at += f.bytes;
            s->next++;
            remember(s, s->next, s->at);
            if (!(s->next & 63) && !decoder_continue()) break;
        }
    }
    else
    {
        // The estimate counts from the last known packet.
        uint32_t at = s->known_at + distance;
        at = at < s->end ? sync(d, s, at, 1 << 16) : NONE;
        s->at = at == NONE ? s->end : at;
        s->next = from;
        s->sure = false;
        d->approximate = true;
    }
    aac_restart(s->aac, s->next);
    while (s->next < target && step(d, s->pcm)) {}
    s->have = s->used = 0;
    if (s->next == target && frame % s->spf && step(d, s->pcm)) s->used = (uint32_t)(frame % s->spf);
    else if (s->next < target) return (uint64_t)s->next * s->spf;
    return frame;
}

const decoder_ops_t adts_ops = {.open = adts_open, .read = adts_read, .seek = adts_seek, .close = adts_close};
