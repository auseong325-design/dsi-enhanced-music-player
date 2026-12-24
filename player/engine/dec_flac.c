// FLAC decoding through dr_flac (lossless; output is bit-exact Q31).

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "decoder.h"
#include "flac_config.h"

typedef struct {
    drflac *flac;
    uint32_t mask;
    uint8_t scan[2048];
} flac_priv_t;

static size_t on_read(void *user, void *buf, size_t bytes)
{
    decoder_t *d = user;
    return dio_read(d, buf, bytes);
}

static drflac_bool32 on_seek(void *user, int offset, drflac_seek_origin origin)
{
    decoder_t *d = user;
    int whence = origin == DRFLAC_SEEK_SET ? SEEK_SET
               : origin == DRFLAC_SEEK_END ? SEEK_END : SEEK_CUR;
    return dio_seek(d, offset, whence) == 0;
}

static drflac_bool32 on_tell(void *user, drflac_int64 *cursor)
{
    decoder_t *d = user;
    long pos = dio_tell(d);
    if (pos < 0)
        return DRFLAC_FALSE;
    *cursor = pos;
    return DRFLAC_TRUE;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t be24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t speakers;       // Of the file whose comments were read last

// Walk the length-prefixed comment stream in place. No allocation sized by
// tags and no unchecked addition of vendor, picture or comment lengths.
static void comments(decoder_t *d, track_info_t *info, uint32_t left)
{
    uint8_t word[4];
    static uint8_t field[1024];
    if (left < 8 || dio_read(d, word, 4) != 4) return;
    uint32_t vendor = le32(word);
    if (vendor > left - 8 || dio_seek(d, vendor, SEEK_CUR) < 0 || dio_read(d, word, 4) != 4) return;
    left -= vendor + 8;
    uint32_t count = le32(word);
    for (uint32_t i = 0; i < count && i < 512 && left >= 4; i++)
    {
        if (dio_read(d, word, 4) != 4) return;
        uint32_t length = le32(word);
        left -= 4;
        if (length > left) return;
        uint32_t n = length < sizeof(field) ? length : sizeof(field);
        if (dio_read(d, field, n) != n) return;
        static const char mask[] = "WAVEFORMATEXTENSIBLE_CHANNEL_MASK=0x";
        if (n >= sizeof(mask) && !strncasecmp((char *)field, mask, sizeof(mask) - 1))
        {
            speakers = 0;
            for (uint32_t k = sizeof(mask) - 1; k < n && isxdigit(field[k]); k++)
                speakers = speakers << 4 | (field[k] <= '9' ? field[k] - '0' : (field[k] | 32) - 'a' + 10);
        }
        decoder_parse_tag(info, "", field, n);
        if (dio_seek(d, length - n, SEEK_CUR) < 0) return;
        left -= length;
    }
}

// Reads only the VORBIS_COMMENT block, seeking over everything else. This
// avoids loading embedded cover art (often megabytes) through the slow SD path.
void flac_tags(decoder_t *d, track_info_t *info)
{
    uint8_t hdr[4];
    speakers = 0;
    if (dio_read(d, hdr, 4) != 4 || memcmp(hdr, "fLaC", 4) != 0)
        return;

    for (int blocks = 0; blocks < 64; blocks++)
    {
        if (dio_read(d, hdr, 4) != 4)
            return;
        bool last = hdr[0] & 0x80;
        int type = hdr[0] & 0x7F;
        uint32_t len = be24(hdr + 1);

        long start = dio_tell(d);
        if (len > (uint32_t)(d->file_size - start)) return;
        if (type == 0 && len == 34)
        {
            uint8_t stream[18];
            if (dio_read(d, stream, sizeof(stream)) != sizeof(stream)) return;
            strcpy(info->codec, "FLAC");
            info->rate = (stream[10] << 12) | (stream[11] << 4) | (stream[12] >> 4);
            info->channels = stream[12] >> 1 & 7 ? 2 : 1;       // More are mixed
            info->bits = 1 + ((stream[12] & 1) << 4) + (stream[13] >> 4);
            info->total_frames = ((uint64_t)(stream[13] & 15) << 32) | be32(stream + 14);
            info->gapless = true;
            if (info->total_frames && info->rate)
                info->kbps = (uint64_t)d->file_size * 8 * info->rate / info->total_frames / 1000;
        }
        else if (type == 4)
            comments(d, info, len);
        else if (type == 6 && len >= 32)
        {
            uint8_t b[8];
            if (dio_read(d, b, 8) != 8) return;
            uint32_t ptype = be32(b), mime = be32(b + 4);
            if (mime <= len - 32 && dio_seek(d, mime, SEEK_CUR) == 0 && dio_read(d, b, 4) == 4)
            {
                uint32_t desc = be32(b);
                if (desc <= len - 32 - mime && dio_seek(d, desc + 16, SEEK_CUR) == 0 &&
                    dio_read(d, b, 4) == 4)
                {
                    uint32_t size = be32(b);
                    if (size && size <= len - 32 - mime - desc && (!info->art_size || ptype == 3))
                    {
                        info->art_offset = dio_tell(d);
                        info->art_size = size;
                    }
                }
            }
        }
        if (dio_seek(d, start + len, SEEK_SET) != 0) return;
        if (last)
            return;
    }
}

extern const decoder_ops_t flac_many_ops;

static bool flac_open(decoder_t *d, track_info_t *info)
{
    flac_tags(d, info);
    dio_seek(d, 0, SEEK_SET);

    flac_priv_t *p = calloc(1, sizeof(*p));
    if (p == NULL)
        return false;
    p->flac = drflac_open(on_read, on_seek, on_tell, d, NULL);
    if (p->flac == NULL)
    {
        snprintf(d->error, sizeof(d->error), "Not a valid FLAC file");
        free(p);
        return false;
    }
    d->priv = p;
    p->mask = speakers;
    if (p->flac->channels > 2) d->ops = &flac_many_ops;

    strcpy(info->codec, "FLAC");
    info->rate = p->flac->sampleRate;
    info->channels = p->flac->channels > 1 ? 2 : 1;
    info->bits = p->flac->bitsPerSample;
    info->total_frames = p->flac->totalPCMFrameCount;
    info->gapless = true;   // FLAC stores exact sample counts
    if (info->total_frames > 0 && info->rate > 0)
    {
        uint64_t ms = info->total_frames * 1000 / info->rate;
        if (ms > 0)
            info->kbps = (int)((uint64_t)d->file_size * 8 / ms);
    }
    return true;
}

static int flac_read(decoder_t *d, int32_t *out, int max_frames)
{
    flac_priv_t *p = d->priv;
    // s32 output is the source samples left-justified: exactly Q31.
    return (int)drflac_read_pcm_frames_s32(p->flac, max_frames, (drflac_int32 *)out);
}

// Only for sources of <= 16 bits, where s16 output is exact.
static int flac_read16(decoder_t *d, int16_t *out, int max_frames)
{
    flac_priv_t *p = d->priv;
    return (int)drflac_read_pcm_frames_s16(p->flac, max_frames, (drflac_int16 *)out);
}

// dr_flac's own search gives up on a few seeks in a hundred and then parses the
// file from its start, seconds of work for a long one. Frame headers can be told
// from the data around them: a sync code, fields that agree with the stream, a
// checksum, and a position between two frames that are known.
typedef struct { uint64_t at; uint32_t pos; } flac_spot_t;

static bool frame_header(const drflac *f, const uint8_t *p, uint64_t *at)
{
    static const uint8_t depths[8] = {0, 8, 12, 0, 16, 20, 24, 32};
    unsigned block = p[2] >> 4, rate = p[2] & 15, set = p[3] >> 4, depth = p[3] >> 1 & 7;
    if (p[0] != 0xFF || (p[1] & 0xFE) != 0xF8 || !block || rate == 15 || (p[3] & 1) || depth == 3 ||
        (set < 8 ? set + 1u != f->channels : set > 10 || f->channels != 2) ||
        (depth && depths[depth] != f->bitsPerSample))
        return false;
    unsigned n = 4, more = 0;
    uint64_t number = p[n++];
    if (number >= 0xC0 && number < 0xFF)
    {
        for (more = 1; number & (0x40 >> more); more++) {}
        number &= 0x3F >> more;
    }
    else if (number >= 0x80) return false;
    for (; more; more--, n++)
    {
        if ((p[n] & 0xC0) != 0x80) return false;
        number = number << 6 | (p[n] & 0x3F);
    }
    n += (block == 6 ? 1 : block == 7 ? 2 : 0) + (rate == 12 ? 1 : rate > 12 ? 2 : 0);
    unsigned crc = 0;
    for (unsigned i = 0; i < n; i++)
    {
        crc ^= p[i];
        for (int bit = 0; bit < 8; bit++) crc = crc << 1 ^ (crc & 0x80 ? 0x107 : 0);
    }
    *at = p[1] & 1 ? number : number * f->maxBlockSizeInPCMFrames;
    return crc == p[n];
}

// The first frame that starts in [from, end) and lies between two others
static bool frame_find(decoder_t *d, uint32_t from, uint32_t end, uint64_t above, uint64_t below, flac_spot_t *spot)
{
    enum { HEADER = 16 };
    flac_priv_t *p = d->priv;
    uint8_t *b = p->scan;
    size_t kept = 0;
    if (dio_seek(d, from, SEEK_SET) != 0) return false;
    while (from < end)
    {
        size_t n = dio_read(d, b + kept, sizeof(p->scan) - kept), have = kept + n;
        if (have < sizeof(p->scan)) memset(b + have, 0, sizeof(p->scan) - have);
        for (unsigned i = 0; i <= sizeof(p->scan) - HEADER && from + i < end; i++)
            if (b[i] == 0xFF && (b[i + 1] & 0xFE) == 0xF8 && frame_header(p->flac, b + i, &spot->at) &&
                spot->at > above && spot->at < below)
            {
                spot->pos = from + i;
                return true;
            }
        if (have < sizeof(p->scan)) return false;
        kept = HEADER - 1;
        memmove(b, b + sizeof(p->scan) - kept, kept);
        from += sizeof(p->scan) - kept;
    }
    return false;
}

static bool frame_seek(decoder_t *d, uint64_t target)
{
    drflac *f = ((flac_priv_t *)d->priv)->flac;
    uint32_t block = f->maxBlockSizeInPCMFrames, end = d->file_size, limit = 0;
    flac_spot_t lo = {0, f->firstFLACFramePosInBytes}, found;
    uint64_t below = f->totalPCMFrameCount ? f->totalPCMFrameCount : UINT64_MAX;
    if (!block || target >= below || end <= lo.pos) return false;
    for (unsigned i = 0; i < f->seekpointCount; i++)
    {
        uint64_t at = f->pSeekpoints[i].firstPCMFrame, pos = f->firstFLACFramePosInBytes + f->pSeekpoints[i].flacFrameOffset;
        if (at > target || at < lo.at || pos <= lo.pos || pos >= end) continue;
        limit = pos;
        lo.at = at;
        lo.pos = pos;
    }
    // A table may belong to another edition of the file.
    if (limit && (!frame_find(d, limit, limit + 1, lo.at - 1, lo.at + 1, &found)))
        lo = (flac_spot_t){0, f->firstFLACFramePosInBytes};
    for (unsigned round = 1; target - lo.at >= block && end - lo.pos > 1; round++)
    {
        uint32_t span = end - lo.pos, step = span / 2;
        if (below != UINT64_MAX && round % 4)
        {
            // Where it would be at an even bit rate, less one frame
            uint64_t part = target - lo.at, whole = below - lo.at;
            part = part > block + block / 4 ? part - block - block / 4 : 0;
            step = part * span / whole;
        }
        uint32_t guess = lo.pos + (step ? step : 1);
        if (!frame_find(d, guess, end, lo.at, below, &found)) end = guess;
        else if (found.at > target)
        {
            end = guess;
            below = found.at;
        }
        else lo = found;
    }
    if (dio_seek(d, lo.pos, SEEK_SET) != 0) return false;
    flac_restart(f, lo.at);
    uint64_t skip = target - lo.at;
    if (skip && drflac_read_pcm_frames_s32(f, skip, NULL) != skip) return false;
    if (skip && f->currentFLACFrame.pcmFramesRemaining)
    {
        // Where it really is, should a damaged frame have been dropped
        const drflac_frame_header *h = &f->currentFLACFrame.header;
        f->currentPCMFrame = (h->pcmFrameNumber ? h->pcmFrameNumber : (uint64_t)h->flacFrameNumber * block) +
                             h->blockSizeInPCMFrames - f->currentFLACFrame.pcmFramesRemaining;
    }
    return true;
}

static int flac_read_many(decoder_t *d, int32_t *out, int max_frames)
{
    flac_priv_t *p = d->priv;
    return flac_mixed(p->flac, p->mask, out, max_frames);
}

static uint64_t flac_seek(decoder_t *d, uint64_t frame)
{
    flac_priv_t *p = d->priv;
    if (!frame_seek(d, frame) && !drflac_seek_to_pcm_frame(p->flac, frame))
        drflac_seek_to_pcm_frame(p->flac, 0);
    return p->flac->currentPCMFrame;
}

static void flac_close(decoder_t *d)
{
    flac_priv_t *p = d->priv;
    if (p)
    {
        drflac_close(p->flac);
        free(p);
    }
}

static bool flac_probe(decoder_t *d, track_info_t *info)
{
    flac_tags(d, info);
    return info->rate > 0;
}

const decoder_ops_t flac_ops = {.open = flac_open, .read = flac_read, .seek = flac_seek, .close = flac_close, .read16 = flac_read16, .probe = flac_probe};
const decoder_ops_t flac_many_ops = {.open = flac_open, .read = flac_read_many, .seek = flac_seek, .close = flac_close, .probe = flac_probe};
