// FLAC decoding through dr_flac (lossless; output is bit-exact Q31).

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "decoder.h"
#include "flac_config.h"

typedef struct {
    drflac *flac;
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
            info->channels = 1 + ((stream[12] >> 1) & 7);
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
    if (p->flac->channels > 2)
    {
        snprintf(d->error, sizeof(d->error), "%u-channel FLAC not supported",
                 (unsigned)p->flac->channels);
        drflac_close(p->flac);
        free(p);
        return false;
    }
    d->priv = p;

    strcpy(info->codec, "FLAC");
    info->rate = p->flac->sampleRate;
    info->channels = p->flac->channels;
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

static uint64_t flac_seek(decoder_t *d, uint64_t frame)
{
    flac_priv_t *p = d->priv;
    if (!drflac_seek_to_pcm_frame(p->flac, frame))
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

const decoder_ops_t flac_ops = { flac_open, flac_read, flac_seek, flac_close, flac_read16 };
