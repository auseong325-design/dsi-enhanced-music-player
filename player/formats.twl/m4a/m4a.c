// AAC, Apple Lossless and Opus in MP4 and CAF files, played without the samples that
// encoders add at both ends.
#include <stdlib.h>
#include <string.h>
#include "track.h"
#include "../aac/aac.h"
#include "../alac/alac.h"
#include "../ogg/opus_state.h"

enum { PAD = 16, MOST = 512 << 10, OPUS_MOST = 5760 };

typedef struct {
    track_t track;
    aac_t *aac;
    alac_t *alac;
    opus_state_t *opus;
    unsigned channels, spf, warm;       // warm: packets to decode before the target of a seek
    uint32_t start, end, next;          // First and last frame to play, and next packet
    uint32_t have, used;
    uint64_t pos;
    uint8_t *packet;
    uint32_t room;
    int32_t *pcm;                       // Samples of 16 bits with Opus
} m4a_t;

extern const decoder_ops_t m4a16_ops;

static bool message(decoder_t *d, const char *text)
{
    if (!d->error[0]) snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

static void m4a_close(decoder_t *d)
{
    m4a_t *s = d->priv;
    track_close(&s->track);
    aac_close(s->aac);
    if (s->alac) alac_close(s->alac);
    opus_state_close(s->opus);
    free(s->packet);
    free(s->pcm);
    free(s);
}

// Reads packet s->next. 0 at the end, < 0 without memory.
static int fetch(decoder_t *d)
{
    m4a_t *s = d->priv;
    uint32_t at, n;
    if (!track_find(d, &s->track, s->next, &at, &n) || at >= (uint32_t)d->file_size) return 0;
    if (n > d->file_size - at) n = d->file_size - at;       // Cut off
    if (s->track.coding == AAC && n > AAC_MAX_PACKET) n = AAC_MAX_PACKET;
    if (n > MOST) n = MOST;
    if (n + PAD > s->room)
    {
        uint32_t room = (n + PAD + 1023) & ~1023u;
        free(s->packet);
        s->room = 0;
        if (!(s->packet = malloc(room))) return -1;
        s->room = room;
    }
    if (!n) return 0;
    if (dio_seek(d, at, SEEK_SET) || dio_read(d, s->packet, n) != n) return 0;
    memset(s->packet + n, 0, PAD);
    return n;
}

// Decodes packet s->next. False at the end.
static bool step(decoder_t *d, int32_t *pcm)
{
    m4a_t *s = d->priv;
    s->have = s->used = 0;
    int bytes = fetch(d), n;
    if (bytes <= 0) return false;
    if (s->aac) n = aac_decode(s->aac, s->packet, bytes, pcm);
    else if (s->alac) n = alac_decode(s->alac, s->packet, bytes, pcm);
    else n = opus_state_decode(s->opus, s->packet, bytes, (int16_t *)pcm, OPUS_MOST);
    if (n < 0)
    {
        decoder_bad_frames++;
        if (!s->aac) memset(pcm, 0, s->spf * s->channels * (s->opus ? 2 : 4)), n = s->spf;
    }
    s->have = s->aac ? s->spf : (uint32_t)n;
    s->next++;
    return true;
}

static void go_to(decoder_t *d, uint64_t frame)
{
    m4a_t *s = d->priv;
    uint64_t raw = frame + s->start;
    uint32_t target = raw / s->spf;
    s->next = target > s->warm ? target - s->warm : 0;
    s->have = s->used = 0;
    if (s->aac) aac_restart(s->aac, s->next);
    if (s->opus) opus_state_restart(s->opus);
    while (s->next < target && step(d, s->pcm)) {}
    s->have = s->used = 0;
    if (s->next == target && raw % s->spf && step(d, s->pcm)) s->used = raw % s->spf < s->have ? raw % s->spf : s->have;
    s->pos = frame;
}

// Frames of the last ALAC packet, which can say so itself
static uint32_t last_alac(decoder_t *d)
{
    m4a_t *s = d->priv;
    uint32_t at, n;
    uint8_t h[8];
    if (!track_find(d, &s->track, s->track.packets - 1, &at, &n) || n < 8 || dio_seek(d, at, SEEK_SET) ||
        dio_read(d, h, 8) != 8 || !(h[2] & 16)) return s->spf;
    n = (h[2] & 1u) << 31 | (uint32_t)h[3] << 23 | h[4] << 15 | h[5] << 7 | h[6] >> 1;
    return n && n < s->spf ? n : s->spf;
}

// The part of the decoded samples that is music
static void set_edges(decoder_t *d, track_info_t *info)
{
    m4a_t *s = d->priv;
    const track_t *t = &s->track;
    uint64_t total = (uint64_t)t->packets * s->spf, start = 0, end = total;
    if (total > UINT32_MAX) total = end = UINT32_MAX;
    if (t->exact)
    {
        // Some count the samples before spectral band replication.
        unsigned twice = s->spf == 2048 && t->start + t->length + t->padding <= total / 2 + 1024;
        start = t->start << twice;
        end = start + (t->length << twice);
        info->gapless = true;
    }
    else
    {
        uint32_t rate = info->rate;
        uint64_t time = t->scale ? t->time * rate / t->scale : 0;
        if (time && time < total && total - time < s->spf) end = time;      // The last packet is short
        if (t->coding == OPUS && t->setup_bytes >= 11) start = be16(t->setup + 2);
        if (t->edited && t->scale)
        {
            start = t->start * rate / t->scale;
            uint64_t last = t->length && t->length_scale ? start + t->length * rate / t->length_scale : end;
            uint32_t slack = t->length_scale ? rate / t->length_scale + 2 : 0;
            if (last + slack < end) end = last;
            info->gapless = true;
        }
    }
    if (t->coding == ALAC && total < UINT32_MAX && end > total - s->spf) total -= s->spf - last_alac(d);
    if (end > total) end = total;
    if (start >= end) start = 0, end = total;
    s->start = start;
    s->end = end;
    info->total_frames = end - start;
}

static bool open_aac(decoder_t *d, track_info_t *info)
{
    m4a_t *s = d->priv;
    aac_config_t c;
    if (!aac_config(s->track.setup, s->track.setup_bytes, &c)) return message(d, "Damaged AAC header");
    bool simple = c.object == 2 && c.channels && c.rate <= 96000;
    if (d->probing && simple && (c.sbr || c.rate > 24000))
    {
        s->spf = (c.frame960 ? 960 : 1024) << c.sbr;
        s->channels = c.channels == 1 && !c.sbr ? 1 : 2;
        info->rate = c.rate << c.sbr;
        snprintf(info->codec, sizeof(info->codec), "%s", !c.sbr ? "AAC" : c.ps && c.channels == 1 ? "HE-AAC2" : "HE-AAC");
        return true;
    }
    const char *error;
    if (!(s->aac = aac_open(&c, &error))) return message(d, error);
    if (!(s->pcm = malloc(AAC_MAX_FRAMES * 2 * sizeof(int32_t)))) return message(d, "Out of memory");
    // The first packets tell about SBR and parametric stereo.
    s->spf = AAC_MAX_FRAMES;
    for (unsigned i = 0; i < 4 && step(d, s->pcm); i++) {}
    s->channels = aac_channels(s->aac);
    s->spf = aac_frames(s->aac);
    s->warm = s->spf > 1024 ? 6 : 2;
    info->rate = c.rate * (s->spf > 1024 ? 2 : 1);
    snprintf(info->codec, sizeof(info->codec), "%s", aac_name(s->aac));
    return true;
}

static bool open_alac(decoder_t *d, track_info_t *info)
{
    m4a_t *s = d->priv;
    uint32_t rate;
    unsigned bits;
    if (!(s->alac = alac_open(s->track.setup, s->track.setup_bytes, &rate, &s->channels, &bits, &s->spf)))
        return message(d, "Damaged ALAC header");
    info->rate = rate ? rate : s->track.rate;
    info->bits = bits;
    strcpy(info->codec, "ALAC");
    if (!d->probing && !(s->pcm = malloc(s->spf * s->channels * sizeof(int32_t)))) return message(d, "Out of memory");
    return true;
}

static bool open_opus(decoder_t *d, track_info_t *info)
{
    m4a_t *s = d->priv;
    if (!HAVE_OPUS) return message(d, "Opus in MP4 needs a DSi");
    const uint8_t *h = s->track.setup;
    bool caf = s->track.setup_bytes < 11;
    if (!caf && h[10]) return message(d, "This Opus channel layout is not supported");
    s->channels = (caf ? s->track.channels : h[1]) == 1 ? 1 : 2;
    info->rate = 48000;
    strcpy(info->codec, "Opus");
    s->spf = 960;
    int bytes = fetch(d);
    if (bytes > 0) s->spf = opus_state_frames(s->packet, bytes);
    if (!s->spf) return message(d, "Damaged Opus packet");
    // Like the Ogg reader: the speech coder takes longer to settle than the music one.
    s->warm = ((bytes > 0 && s->packet[0] >= 0x80 ? 9600 : 19200) + s->spf - 1) / s->spf;
    if (d->probing) return true;
    if (!(s->opus = opus_state_open(s->channels)) || !(s->pcm = malloc(OPUS_MOST * s->channels * 2))) return message(d, "Out of memory");
    if (!caf) opus_state_gain(s->opus, (int16_t)be16(h + 8));
    return true;
}

static bool m4a_open(decoder_t *d, track_info_t *info)
{
    m4a_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s || !track_open(d, info, &s->track)) return message(d, "Out of memory");
    info->bits = 24;
    if (!(s->track.coding == AAC ? open_aac : s->track.coding == ALAC ? open_alac : open_opus)(d, info)) return false;
    if (s->opus || s->track.coding == OPUS) info->bits = 16;
    info->channels = s->channels;
    set_edges(d, info);
    uint32_t average = track_average(d, &s->track);
    info->kbps = (uint64_t)average * info->rate / (s->spf * 125u);
    info->vbr = !s->track.fixed;
    if (d->probing) return true;
    if (info->bits <= 16) d->ops = &m4a16_ops;
    go_to(d, 0);
    return true;
}

// Frames ready at s->used, at most max
static uint32_t ready(decoder_t *d, int max)
{
    m4a_t *s = d->priv;
    uint32_t left = s->end - s->start - s->pos;
    if (left < (uint32_t)max) max = left;
    if (max <= 0) return 0;
    while (s->used == s->have) if (!step(d, s->pcm)) return 0;
    uint32_t n = s->have - s->used;
    if (n > (uint32_t)max) n = max;
    s->used += n;
    s->pos += n;
    return n;
}

static int m4a_read(decoder_t *d, int32_t *out, int max)
{
    m4a_t *s = d->priv;
    if (s->aac && s->used == s->have && (uint32_t)max >= s->spf && s->end - s->start - s->pos >= s->spf)
    {
        if (!step(d, out)) return 0;
        s->pos += s->have;
        return s->used = s->have;
    }
    uint32_t n = ready(d, max), from = (s->used - n) * s->channels, count = n * s->channels;
    if (!s->opus) memcpy(out, s->pcm + from, count * 4);
    else for (uint32_t i = 0; i < count; i++) out[i] = (uint32_t)((int16_t *)s->pcm)[from + i] << 16;
    return n;
}

static int m4a_read16(decoder_t *d, int16_t *out, int max)
{
    m4a_t *s = d->priv;
    uint32_t n = ready(d, max), from = (s->used - n) * s->channels, count = n * s->channels;
    if (s->opus) memcpy(out, (int16_t *)s->pcm + from, count * 2);
    else for (uint32_t i = 0; i < count; i++) out[i] = s->pcm[from + i] >> 16;
    return n;
}

static uint64_t m4a_seek(decoder_t *d, uint64_t frame)
{
    m4a_t *s = d->priv;
    if (frame > s->end - s->start) frame = s->end - s->start;
    go_to(d, frame);
    return frame;
}

const decoder_ops_t m4a_ops = {.open = m4a_open, .read = m4a_read, .seek = m4a_seek, .close = m4a_close, .probe = m4a_open};
const decoder_ops_t m4a16_ops = {.open = m4a_open, .read = m4a_read, .seek = m4a_seek, .close = m4a_close, .read16 = m4a_read16, .probe = m4a_open};
