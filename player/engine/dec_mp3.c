// MP3 decoding through the Helix fixed-point decoder.
//
// Beyond plain frame decoding this handles:
// - ID3v2 (v2.2/2.3/2.4) and ID3v1 tags: skipped for decoding, text read for
//   title/artist/album.
// - Xing/Info and VBRI headers: exact duration, TOC-based seeking, and the
//   header frame itself is not played.
// - LAME/Lavf gapless info: encoder delay + decoder delay (529) are trimmed at
//   the start and padding at the end, matching ffmpeg's semantics, so tracks
//   join without gaps.
// - Resync after corrupt data without stopping playback.

#include <stdlib.h>
#include <string.h>

#include "decoder.h"
#include "player_buffers.h"

#define INBUF_SIZE      (16 * 1024)
#define DECODER_DELAY   529
#define MAX_ERRORS      2000
#define ANCHORS         256
#define PREROLL         24     // Reservoir, IMDCT overlap and synthesis history
#define SEEK_BUDGET     (2 * 1024 * 1024)
#define POINT_STEP      16
#define POINT_COUNT     16

typedef struct {
    uint32_t frame, offset, fingerprint;
} recent_frame_t;

typedef struct {
    int spf;
    bool has_toc, trim_end, xing;
    uint8_t toc[100];
    uint32_t xing_frames, xing_bytes;
    uint64_t skip0, total;
} mp3_meta_t;

typedef struct {
    uint8_t block[16384];
    uint32_t offset[ANCHORS];
    uint32_t stride, frame, pos;
    int percent;
} seek_scan_t;

typedef struct {
    HMP3Decoder h;
    uint8_t inbuf[INBUF_SIZE];
    uint8_t *ptr;
    int avail;
    bool eof;

    int16_t pcm[1152 * 2];
    int pcm_frames;
    int pcm_pos;
    int pcm_chans;

    long audio_first;       // First audio frame (after ID3v2 and Xing frame)
    long audio_end;         // End of audio (before ID3v1)
    int chans;              // Output channel count (from the first frame)
    mp3_meta_t meta;
    uint64_t skip, produced;
    int errors;
    bool request_fast;
    uint32_t frame_no, stride;
    uint32_t file_key;
    bool declared, derived, indexed;
    seek_scan_t *scan;
    uint16_t stream_id, cbr_id;
    uint32_t cbr_num, cbr_den;
    recent_frame_t recent[POINT_COUNT];
    uint32_t offset[ANCHORS]; // Byte offsets + 1. Only known, not estimated positions.
} mp3_priv_t;

// ---------------------------------------------------------------------------
// Tag text helpers

static uint32_t syncsafe(const uint8_t *p)
{
    return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14)
         | ((uint32_t)(p[2] & 0x7F) << 7) | (p[3] & 0x7F);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// APIC (v2.3/2.4) / PIC (v2.2) frame at file offset 'pos': records where the
// image data starts. A front cover (type 3) replaces any earlier picture.
static void id3_picture(decoder_t *d, track_info_t *info, int ver, long pos, uint32_t fsize)
{
    uint8_t b[256];
    uint32_t n = fsize < sizeof(b) ? fsize : sizeof(b);
    dio_seek(d, pos, SEEK_SET);
    if (dio_read(d, b, n) != n)
        return;
    int enc = b[0];
    uint32_t p = 1;
    if (ver == 2)
        p += 3;                             // Image format ("JPG")
    else
    {
        while (p < n && b[p])               // MIME type
            p++;
        p++;
    }
    if (p >= n)
        return;
    int type = b[p++];
    // Description: NUL-terminated, 2-byte NUL for UTF-16 encodings.
    bool wide = enc == 1 || enc == 2;
    while (p + (wide ? 1 : 0) < n && (wide ? (b[p] | b[p + 1]) : b[p]))
        p += wide ? 2 : 1;
    p += wide ? 2 : 1;
    if (p >= n || p >= fsize)
        return;
    if (info->art_size && type != 3)
        return;
    info->art_offset = (uint32_t)(pos + p);
    info->art_size = fsize - p;
}

// Returns the size of the ID3v2 tag at a file offset (0 if none) and extracts
// the text frames we display.
long id3v2_tags(decoder_t *d, track_info_t *info, long base)
{
    uint8_t h[10];
    dio_seek(d, base, SEEK_SET);
    if (dio_read(d, h, 10) != 10 || memcmp(h, "ID3", 3) != 0)
        return 0;
    int ver = h[3];
    uint32_t size = syncsafe(h + 6);
    long total = 10 + size + ((h[5] & 0x10) ? 10 : 0);
    long end = base + 10 + size;
    long pos = base + 10;
    if (ver < 2 || ver > 4 || total > d->file_size - base || size > 64u * 1024 * 1024)
        return 0;

    if ((h[5] & 0x40) && ver >= 3)   // extended header
    {
        uint8_t e[4];
        if (dio_read(d, e, 4) != 4)
            return total;
        uint32_t extra = ver == 4 ? syncsafe(e) : be32(e);
        if (extra > size || (ver == 4 && extra < 4))
            return total;
        pos += extra + (ver == 4 ? 0 : 4);
    }

    for (unsigned frame = 0; frame < 512 && pos + (ver == 2 ? 6 : 10) <= end; frame++)
    {
        uint8_t fh[10];
        dio_seek(d, pos, SEEK_SET);
        uint32_t fsize;
        char id[5] = { 0 };
        if (ver == 2)
        {
            if (dio_read(d, fh, 6) != 6)
                break;
            memcpy(id, fh, 3);
            fsize = (fh[3] << 16) | (fh[4] << 8) | fh[5];
            pos += 6;
        }
        else
        {
            if (dio_read(d, fh, 10) != 10)
                break;
            memcpy(id, fh, 4);
            fsize = ver == 4 ? syncsafe(fh + 4) : be32(fh + 4);
            pos += 10;
        }
        if (id[0] == 0 || fsize == 0 || fsize > (uint32_t)(end - pos))
            break;

        bool plain = !(h[5] & 0x80) && (ver == 2 || (fh[9] & (ver == 4 ? 0x4F : 0xE0)) == 0);
        if (plain && id[0] == 'T' && fsize <= 4096)
        {
            // One synchronous tag reader on ARM9. Keep large scratch off DTCM.
            static uint8_t buf[1024];
            size_t n = fsize < sizeof(buf) ? fsize : sizeof(buf);
            if (dio_read(d, buf, n) == n)
                decoder_parse_tag(info, id, buf, n);
        }
        if (plain && (!strcmp(id, "APIC") || !strcmp(id, "PIC")) && fsize > 16)
            id3_picture(d, info, ver, pos, fsize);
        pos += fsize;
    }
    return total;
}

void id3v1_tags(decoder_t *d, track_info_t *info, long *audio_end)
{
    if (d->file_size < 128)
        return;
    uint8_t t[128];
    dio_seek(d, d->file_size - 128, SEEK_SET);
    if (dio_read(d, t, 128) != 128 || memcmp(t, "TAG", 3) != 0)
        return;
    *audio_end = d->file_size - 128;

    static const char *ids[] = { "TIT2", "TPE1", "TALB" };
    for (int i = 0; i < 3; i++)
    {
        uint8_t tmp[31] = {0};
        memcpy(tmp + 1, t + 3 + i * 30, 30);
        int n = 30;
        while (n > 0 && (tmp[n] == ' ' || tmp[n] == 0))
            n--;
        decoder_parse_tag(info, ids[i], tmp, n + 1);
    }
}

long mp3_tags(decoder_t *d, track_info_t *info, long *audio_end)
{
    long start = id3v2_tags(d, info, 0);
    *audio_end = d->file_size;
    id3v1_tags(d, info, audio_end);
    return start;
}

// ---------------------------------------------------------------------------
// Stream buffer

static void refill(decoder_t *d, mp3_priv_t *p)
{
    if (p->eof)
        return;
    if (p->avail > 0 && p->ptr != p->inbuf)
        memmove(p->inbuf, p->ptr, p->avail);
    p->ptr = p->inbuf;
    long pos = dio_tell(d);
    long want = INBUF_SIZE - p->avail;
    if (want > p->audio_end - pos)
        want = p->audio_end - pos;
    size_t got = want > 0 ? dio_read(d, p->inbuf + p->avail, want) : 0;
    p->avail += got;
    if (got < (size_t)want || want <= 0 || pos + (long)got >= p->audio_end)
        p->eof = true;
}

static void seek_bytes(decoder_t *d, mp3_priv_t *p, long pos)
{
    dio_seek(d, pos, SEEK_SET);
    p->ptr = p->inbuf;
    p->avail = 0;
    p->eof = false;
    p->pcm_frames = 0;
    p->pcm_pos = 0;
    refill(d, p);
}

static int frame_info(const uint8_t *h, track_info_t *info)
{
    static const int br[2][16] = {
        { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },
        { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 },
    };
    static const int sr[3] = { 44100, 48000, 32000 };
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0)
        return 0;
    int ver = (h[1] >> 3) & 3;        // 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
    int layer = (h[1] >> 1) & 3;      // 1 = layer III
    int bri = h[2] >> 4, sri = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
    if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3)
        return 0;
    int rate = sr[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
    int kbps = br[ver == 3 ? 0 : 1][bri];
    if (info && kbps)
    {
        info->rate = rate;
        info->kbps = kbps;
        info->channels = (h[3] >> 6) == 3 ? 1 : 2;
        info->bits = 16;
        strcpy(info->codec, "MP3");
    }
    return (ver == 3 ? 144 : 72) * kbps * 1000 / rate + pad;
}

static int frame_bytes(const uint8_t *h) { return frame_info(h, NULL); }

int mp3_packet_size(const uint8_t *h, unsigned rate, unsigned channels)
{
    // The AVI demuxer supplies at least four bytes of a single Layer III packet.
    static const unsigned hz[] = {44100, 48000, 32000};
    int bytes = frame_bytes(h);
    if (!bytes || ((h[3] >> 6) == 3 ? 1u : 2u) != channels) return 0;
    unsigned ver = (h[1] >> 3) & 3;
    return rate == (hz[(h[2] >> 2) & 3] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2)) ? bytes : 0;
}

// Finds a frame header that is followed by another valid header.
static bool find_frame(decoder_t *d, mp3_priv_t *p)
{
    for (int tries = 0; tries < 256; tries++)
    {
        if (p->avail < 4096)
            refill(d, p);
        int off = MP3FindSyncWord(p->ptr, p->avail);
        if (off < 0)
        {
            if (p->eof)
                return false;
            p->ptr += p->avail > 3 ? p->avail - 3 : 0;
            p->avail = p->avail > 3 ? 3 : p->avail;
            continue;
        }
        p->ptr += off;
        p->avail -= off;
        if (p->avail < 4)
        {
            if (p->eof) return false;
            continue;
        }
        int fb = frame_bytes(p->ptr);
        // A resync may land in the last bytes of the input buffer. Preserve
        // this candidate while reading its payload and the following header.
        if (fb > 0 && fb + 4 > p->avail && !p->eof)
        {
            refill(d, p);
            continue;
        }
        if (fb > 0 && fb <= p->avail && (fb + 4 > p->avail ? p->eof : frame_bytes(p->ptr + fb) > 0))
            return true;
        p->ptr++;
        p->avail--;
    }
    return false;
}

// Parses Xing/Info/LAME or VBRI in the frame at p->ptr. Returns true if that
// frame is a metadata frame (not to be decoded).
static bool parse_vbr_header(const uint8_t *f, mp3_meta_t *p, track_info_t *info)
{
    int fb = frame_bytes(f);
    int ver = (f[1] >> 3) & 3;
    bool mono = ((f[3] >> 6) & 3) == 3;
    int side = ver == 3 ? (mono ? 17 : 32) : (mono ? 9 : 17);
    if (fb < 4 + side) return false;
    const uint8_t *x = f + 4 + side;

    if (4 + side + 120 <= fb && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4)))
    {
        p->xing = true;
        info->vbr = !memcmp(x, "Xing", 4);
        uint32_t flags = be32(x + 4);
        const uint8_t *q = x + 8;
        if (flags & 1) { p->xing_frames = be32(q); q += 4; }
        if (flags & 2) { p->xing_bytes = be32(q); q += 4; }
        if (flags & 4)
        {
            memcpy(p->toc, q, 100);
            p->has_toc = p->toc[0] == 0;
            for (unsigned i = 1; i < 100; ++i)
                if (p->toc[i] < p->toc[i-1]) p->has_toc = false;
        }

        const uint8_t *lame = x + 120;
        if (4 + side + 120 + 24 <= fb &&
            (!memcmp(lame, "LAME", 4) || !memcmp(lame, "Lavf", 4) || !memcmp(lame, "Lavc", 4)))
        {
            int delay = (lame[21] << 4) | (lame[22] >> 4);
            int padding = ((lame[22] & 0x0F) << 8) | lame[23];
            if (p->xing_frames && (uint64_t)p->xing_frames * p->spf > delay + padding)
            {
                p->skip0 = delay + DECODER_DELAY;
                p->total = (uint64_t)p->xing_frames * p->spf - delay - padding;
                p->trim_end = true;
                info->gapless = true;
            }
        }
        return true;
    }

    if (fb < 4 + 32 + 26) return false;
    const uint8_t *v = f + 4 + 32;
    if (4 + 32 + 26 <= fb && !memcmp(v, "VBRI", 4))
    {
        info->vbr = true;
        p->xing_bytes = be32(v + 10);
        p->xing_frames = be32(v + 14);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------

// File browser / library: validate the first frame without allocating a
// Helix decoder, reservoir, PCM workspace or seek table.
bool mp3_probe(decoder_t *d, track_info_t *info)
{
    static uint8_t scan[4096];
    long end, first = mp3_tags(d, info, &end);
    if (first >= end || dio_seek(d, first, SEEK_SET)) return false;
    int n = dio_read(d, scan, end - first < (long)sizeof(scan) ? (size_t)(end - first) : sizeof(scan));
    for (int i = 0; i + 4 <= n; i++)
    {
        if (scan[i] != 0xff) continue;
        int fb = frame_info(scan + i, info);
        if (!fb || fb > n - i || (i + fb + 4 <= n && !frame_bytes(scan + i + fb))) continue;
        mp3_meta_t meta = {.spf = ((scan[i+1] >> 3) & 3) == 3 ? 1152 : 576};
        long bytes = end - first - i;
        if (parse_vbr_header(scan + i, &meta, info)) bytes -= fb;
        if (bytes <= 0 || meta.xing_frames > (uint32_t)bytes / 24 + 1) return false;
        info->total_frames = meta.total ? meta.total : meta.xing_frames ? (uint64_t)meta.xing_frames * meta.spf :
                             (uint64_t)bytes * 8 * info->rate / (info->kbps * 1000);
        if (info->vbr && info->total_frames && meta.xing_bytes)
            info->kbps = (int)((uint64_t)meta.xing_bytes * 8 * info->rate / info->total_frames / 1000);
        return true;
    }
    return false;
}

// Lightweight stale-file check. This only selects a resume hint. Bounds,
// format, frame and preroll checks still apply independently.
static uint32_t frame_key(uint32_t key, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        key = (key ^ p[i]) * 16777619u;
    return key;
}

static uint32_t point_key(const mp3_point_t *hint, uint32_t frame)
{
    uint32_t words[] = { (uint32_t)hint->sample, (uint32_t)(hint->sample >> 32),
                         hint->ordinal, hint->offset, hint->estimated };
    return frame_key(frame, (const uint8_t *)words, sizeof(words));
}

static bool mp3_open(decoder_t *d, track_info_t *info)
{
    mp3_priv_t *p = calloc(1, sizeof(*p));
    if (p == NULL)
        return false;
    d->priv = p;
    p->request_fast = true;
    p->h = MP3InitDecoder();
    if (p->h == NULL)
    {
        snprintf(d->error, sizeof(d->error), "Out of memory");
        return false;
    }

    long start = mp3_tags(d, info, &p->audio_end);

    seek_bytes(d, p, start);
    if (!find_frame(d, p))
    {
        snprintf(d->error, sizeof(d->error), "No MP3 frames found");
        return false;
    }

    MP3FrameInfo fi;
    if (MP3GetNextFrameInfo(p->h, &fi, p->ptr) != ERR_MP3_NONE)
    {
        snprintf(d->error, sizeof(d->error), "Bad MP3 frame header");
        return false;
    }
    p->meta.spf = fi.outputSamps / fi.nChans;
    p->chans = fi.nChans;

    long first = dio_tell(d) - p->avail;
    // This also covers the encoder tag, duration and TOC when present.
    long header_pos = first;
    p->stream_id = (p->ptr[1] & 0x1E) << 8 | (p->ptr[2] & 0x0C);
    p->file_key = frame_key(2166136261u ^ (uint32_t)d->file_size, p->ptr,
                            p->avail < 256 ? (size_t)p->avail : 256);
    if (parse_vbr_header(p->ptr, &p->meta, info))
    {
        int fb = frame_bytes(p->ptr);
        first += fb;
        p->ptr += fb;
        p->avail -= fb;
    }
    if (first >= p->audio_end || p->meta.spf <= 0)
        return false;
    p->audio_first = first;
    p->file_key = (p->file_key ^ (uint32_t)first) * 16777619u;
    if (p->meta.xing_frames > (uint32_t)(p->audio_end - first) / 24 + 1)
    {
        p->meta.xing_frames = 0;
        p->meta.total = p->meta.skip0 = 0;
        p->meta.trim_end = info->gapless = false;
    }
    p->skip = p->meta.skip0;

    strcpy(info->codec, "MP3");
    info->rate = fi.samprate;
    info->channels = fi.nChans;
    info->bits = 16;

    long audio_bytes = p->audio_end - p->audio_first;
    p->declared = p->meta.xing && p->meta.xing_frames &&
                  p->meta.xing_bytes == (uint32_t)(p->audio_end - header_pos);
    if (p->declared && !info->vbr && p->avail >= 4 && fi.bitrate > 0)
    {
        // Info declares fixed bitrate. Check the rational frame length over
        // the entire payload before trusting the padding schedule locally.
        uint32_t num = (uint32_t)fi.bitrate * (p->meta.spf == 1152 ? 144u : 72u);
        uint32_t den = fi.samprate;
        uint64_t expected = (uint64_t)num * p->meta.xing_frames / den;
        if (expected <= (uint64_t)audio_bytes + 1 && expected + 1 >= (uint64_t)audio_bytes &&
            frame_bytes(p->ptr) == (int)(num / den + ((p->ptr[2] >> 1) & 1)))
        {
            p->cbr_num = num;
            p->cbr_den = den;
            p->cbr_id = (p->ptr[1] << 8) | (p->ptr[2] & 0xFC);
        }
    }
    if (p->meta.total == 0 && p->meta.xing_frames)
        p->meta.total = (uint64_t)p->meta.xing_frames * p->meta.spf;
    if (p->meta.total == 0 && fi.bitrate > 0)
        p->meta.total = (uint64_t)audio_bytes * 8 * fi.samprate / fi.bitrate;
    info->total_frames = p->meta.total;
    p->stride = 32;
    while ((uint64_t)p->stride * ANCHORS * p->meta.spf < p->meta.total)
        p->stride *= 2;
    p->offset[0] = first + 1;
    if (info->vbr && p->meta.total && p->meta.xing_bytes)
        info->kbps = (int)((uint64_t)p->meta.xing_bytes * 8 * fi.samprate / p->meta.total / 1000);
    else
        info->kbps = fi.bitrate / 1000;
    return true;
}

static void remember(decoder_t *d, mp3_priv_t *p)
{
    // Keep a short history behind the decoder. The sound device, FIFO
    // and the Layer III preroll all lag behind this compressed frame.
    if (!(p->frame_no % POINT_STEP) && p->avail >= 24)
    {
        recent_frame_t *r = &p->recent[(p->frame_no / POINT_STEP) % POINT_COUNT];
        r->frame = p->frame_no;
        r->offset = (uint32_t)(dio_tell(d) - p->avail);
        r->fingerprint = frame_key(p->file_key, p->ptr, 24);
    }
    if (p->indexed || p->derived || d->approximate || (p->frame_no & (p->stride - 1))) return;
    uint32_t k = p->frame_no / p->stride;
    if (k < ANCHORS) p->offset[k] = (uint32_t)(dio_tell(d) - p->avail) + 1;
}

// Decodes the next frame into p->pcm. Returns false at end of stream.
static bool decode_frame(decoder_t *d, mp3_priv_t *p)
{
    while (1)
    {
        if (!find_frame(d, p))
            return false;
        int fb = frame_bytes(p->ptr);
        if (fb > p->avail && !p->eof)
        {
            refill(d, p);
            continue;
        }

        remember(d, p);
        uint8_t *before = p->ptr;
        int avail_before = p->avail;
        int left = p->avail;
        int err = MP3Decode(p->h, &p->ptr, &left, p->pcm, 0);
        if (err == ERR_MP3_NONE)
        {
            p->avail = left;
            p->frame_no++;
            MP3FrameInfo fi;
            MP3GetLastFrameInfo(p->h, &fi);
            p->pcm_chans = fi.nChans;
            p->pcm_frames = fi.outputSamps / fi.nChans;
            p->pcm_pos = 0;
            return true;
        }
        if (err == ERR_MP3_INDATA_UNDERFLOW)
        {
            p->ptr = before;
            if (p->eof)
                return false;
            refill(d, p);
            continue;
        }
        if (err == ERR_MP3_MAINDATA_UNDERFLOW)
        {
            // Bit reservoir not filled yet (just after a seek): the frame is
            // consumed without output.
            p->avail = left;
            p->frame_no++;
            p->skip -= p->skip < (uint64_t)p->meta.spf ? p->skip : (uint64_t)p->meta.spf;
            continue;
        }
        // Corrupt frame: step past this sync word and resync.
        decoder_bad_frames++;
        p->ptr = before + 1;
        p->avail = avail_before - 1;
        if (++p->errors > MAX_ERRORS)
            return false;
    }
}

// Shared by mp3_read (Q31) and mp3_read16 (s16): exactly one of out32 and
// out16 is set. The s16 values are the Q31 ones shifted right by 16.
static int mp3_read_any(decoder_t *d, int32_t *out32, int16_t *out16, int max_frames)
{
    mp3_priv_t *p = d->priv;
    // A candidate may have primed one frame before the outgoing MP3
    // relinquished its DTCM synthesis workspace.
    if (p->request_fast)
    {
        MP3UseFastBuffer(p->h);
        // A one-frame prime can run while the outgoing decoder is alive.
        if (max_frames > 1) p->request_fast = false;
    }
    int n = 0;
    while (n < max_frames)
    {
        if (p->meta.trim_end && p->produced >= p->meta.total)
            break;
        if (p->pcm_pos >= p->pcm_frames)
        {
            if (!decode_frame(d, p))
                break;
            continue;
        }

        int avail = p->pcm_frames - p->pcm_pos;
        if (p->skip)
        {
            int s = p->skip < (uint64_t)avail ? (int)p->skip : avail;
            p->pcm_pos += s;
            p->skip -= s;
            continue;
        }
        int take = avail < max_frames - n ? avail : max_frames - n;
        if (p->meta.trim_end && p->produced + take > p->meta.total)
            take = (int)(p->meta.total - p->produced);

        const int16_t *s = p->pcm + p->pcm_pos * p->pcm_chans;
        if (out16)
        {
            int16_t *o = out16 + n * p->chans;
            if (p->pcm_chans == p->chans)
                memcpy(o, s, take * p->chans * sizeof(int16_t));
            else if (p->chans == 2)  // mono frame in a stereo stream
            {
                for (int i = 0; i < take; i++)
                    o[2 * i] = o[2 * i + 1] = s[i];
            }
            else                      // stereo frame in a mono stream
            {
                for (int i = 0; i < take; i++)
                    o[i] = (int16_t)(((int32_t)s[2 * i] + s[2 * i + 1]) >> 1);
            }
        }
        else
        {
            int32_t *o = out32 + n * p->chans;
            if (p->pcm_chans == p->chans)
            {
                for (int i = 0; i < take * p->chans; i++)
                    o[i] = (int32_t)s[i] << 16;
            }
            else if (p->chans == 2)  // mono frame in a stereo stream
            {
                for (int i = 0; i < take; i++)
                    o[2 * i] = o[2 * i + 1] = (int32_t)s[i] << 16;
            }
            else                      // stereo frame in a mono stream
            {
                for (int i = 0; i < take; i++)
                    o[i] = ((int32_t)s[2 * i] + s[2 * i + 1]) << 15;
            }
        }
        p->pcm_pos += take;
        p->produced += take;
        n += take;
    }
    return n;
}

static int mp3_read(decoder_t *d, int32_t *out, int max_frames)
{
    return mp3_read_any(d, out, NULL, max_frames);
}

static int mp3_read16(decoder_t *d, int16_t *out, int max_frames)
{
    return mp3_read_any(d, NULL, out, max_frames);
}

int mp3_index_status(const decoder_t *d)
{
    if (!d || d->ops != &mp3_ops || !d->priv || d->io_failed) return SEEK_SCAN_UNAVAILABLE;
    const mp3_priv_t *p = d->priv;
    if (p->indexed) return SEEK_SCAN_DONE;
    return p->scan ? p->scan->percent : SEEK_SCAN_IDLE;
}

bool mp3_index_begin(decoder_t *d)
{
    if (mp3_index_status(d) != SEEK_SCAN_IDLE) return false;
    mp3_priv_t *p = d->priv;
    p->scan = aligned_alloc(32, (sizeof(seek_scan_t) + 31u) & ~(size_t)31u);
    if (!p->scan) return false;
    memset(p->scan->offset, 0, sizeof(p->scan->offset));
    p->scan->pos = p->audio_first;
    p->scan->stride = p->stride;
    p->scan->frame = p->scan->percent = 0;
    return true;
}

void mp3_index_cancel(decoder_t *d)
{
    if (!d || d->ops != &mp3_ops || !d->priv) return;
    mp3_priv_t *p = d->priv;
    free(p->scan);
    p->scan = NULL;
}

int mp3_index_step(decoder_t *d)
{
    int status = mp3_index_status(d);
    if (status < 0 || status == SEEK_SCAN_DONE) return status;
    mp3_priv_t *p = d->priv;
    seek_scan_t *w = p->scan;
    // One aligned read per step. At a split header the next read starts
    // at the sector containing it. No frame data is decoded here.
    uint32_t base = w->pos & ~511u;
    long got = dio_scan(d, base, w->block, sizeof(w->block));
    if (got < 4 || (uint32_t)got < w->pos - base + 4) goto fail;
    while (w->pos < (uint32_t)p->audio_end && w->pos - base + 4 <= (uint32_t)got)
    {
        const uint8_t *f = w->block + (w->pos - base);
        int bytes = frame_bytes(f);
        uint16_t id = ((f[1] & 0x1E) << 8) | (f[2] & 0x0C);
        if (!bytes || id != p->stream_id || (uint32_t)bytes > (uint32_t)p->audio_end - w->pos)
            goto fail;
        if (!(w->frame & (w->stride - 1)))
        {
            // Untagged variable bitrate files may have underestimated total.
            if (w->frame / w->stride == ANCHORS)
            {
                for (int i = 0; i < ANCHORS / 2; ++i) w->offset[i] = w->offset[i * 2];
                memset(w->offset + ANCHORS / 2, 0, sizeof(w->offset) / 2);
                w->stride *= 2;
            }
            w->offset[w->frame / w->stride] = w->pos + 1;
        }
        ++w->frame;
        w->pos += bytes;
    }
    if (w->pos == (uint32_t)p->audio_end)
    {
        if (!w->frame || (p->declared && w->frame != p->meta.xing_frames)) goto fail;
        // Install only a complete walk. Estimates can never update this table.
        memcpy(p->offset, w->offset, sizeof(p->offset));
        p->stride = w->stride;
        p->indexed = true;
        mp3_index_cancel(d);
        return SEEK_SCAN_DONE;
    }
    w->percent = (int)(((uint64_t)(w->pos - p->audio_first) * 100) / (p->audio_end - p->audio_first));
    return w->percent;
fail:
    mp3_index_cancel(d);
    return SEEK_SCAN_FAILED;
}

bool mp3_capture(const decoder_t *d, uint64_t sample, mp3_point_t *point)
{
    if (!point) return false;
    *point = (mp3_point_t){0};
    if (!d || d->ops != &mp3_ops || !d->priv || d->io_failed) return false;
    const mp3_priv_t *p = d->priv;
    if (sample >= p->meta.total || sample > p->produced) return false;
    uint64_t target = (sample + p->meta.skip0) / p->meta.spf;
    if (target <= PREROLL || target > UINT32_MAX) return false;
    uint32_t ordinal = (uint32_t)(target - PREROLL) & ~(POINT_STEP - 1u);
    const recent_frame_t *r = &p->recent[(ordinal / POINT_STEP) % POINT_COUNT];
    if (r->frame != ordinal || !ordinal) return false;
    point->sample = sample;
    point->ordinal = ordinal;
    point->offset = r->offset;
    point->estimated = d->approximate;
    point->guard = point_key(point, r->fingerprint);
    return true;
}

bool mp3_restore(decoder_t *d, const mp3_point_t *point)
{
    if (!d || d->ops != &mp3_ops || !d->priv || d->io_failed || !point) return false;
    mp3_priv_t *p = d->priv;
    if (!point->ordinal || point->ordinal % POINT_STEP || point->estimated > 1 ||
        (point->estimated && d->exact_seek) || point->sample >= p->meta.total ||
        point->offset < (uint32_t)p->audio_first || point->offset > (uint32_t)p->audio_end ||
        (uint32_t)p->audio_end - point->offset < 24) return false;
    uint64_t raw = point->sample + p->meta.skip0;
    uint64_t target = raw / p->meta.spf;
    if (target < PREROLL || ((target - PREROLL) & ~(uint64_t)(POINT_STEP - 1)) != point->ordinal)
        return false;

    // Read through the same sector-aligned cache. A stale point must leave
    // the codec and its input buffer untouched for normal seeking.
    uint8_t b[24];
    long old = dio_tell(d);
    if (dio_seek(d, point->offset, SEEK_SET)) return false;
    size_t got = dio_read(d, b, sizeof(b));
    if (dio_seek(d, old, SEEK_SET) || got != sizeof(b) || !frame_bytes(b) ||
        point_key(point, frame_key(p->file_key, b, sizeof(b))) != point->guard) return false;

    MP3UseFastBuffer(p->h);
    MP3ResetDecoder(p->h);
    memset(p->recent, 0, sizeof(p->recent));
    p->errors = 0;
    p->frame_no = point->ordinal;
    p->skip = raw - (uint64_t)p->frame_no * p->meta.spf;
    p->produced = point->sample;
    p->derived = true;
    d->approximate = point->estimated;
    d->primed = 0;
    seek_bytes(d, p, point->offset);
    return !d->io_failed;
}

// A verified Info header permits a direct jump. Require six consecutive
// headers with the same version, bitrate and sample rate, within one byte
// of the expected padding schedule. Never feed derived anchors back into
// the verified sparse index used by CUE and A-B.
static bool fixed_start(decoder_t *d, mp3_priv_t *p, uint32_t begin, long anchor)
{
    if (!p->cbr_den || !begin) return false;
    uint64_t numerator = (uint64_t)begin * p->cbr_num;
    uint64_t want = p->audio_first + numerator / p->cbr_den;
    if (want >= (uint64_t)p->audio_end || want < (uint64_t)anchor + 131072) return false;
    long base = (long)want - 1;
    seek_bytes(d, p, base);
    for (int off = 0; off <= 2; ++off)
    {
        int pos = off;
        for (int i = 0; i < 6; ++i)
        {
            if (pos + 4 > p->avail) break;
            const uint8_t *f = p->ptr + pos;
            int bytes = frame_bytes(f);
            if (!bytes || ((f[1] << 8) | (f[2] & 0xFC)) != p->cbr_id) break;
            uint64_t at = p->audio_first + (numerator + (uint64_t)i * p->cbr_num) / p->cbr_den;
            if (at + 1 < (uint64_t)base + pos || at > (uint64_t)base + pos + 1) break;
            if (i == 5)
            {
                p->ptr += off;
                p->avail -= off;
                p->frame_no = begin;
                p->derived = true;
                return true;
            }
            pos += bytes;
        }
    }
    return false;
}

// Close to EOF, use the declared frame count and a chain that runs to
// the exact audio end. Works even when the Xing TOC is coarse or missing.
// 1441 is the largest supported padded Layer III frame. No new buffers.
static bool tail_start(decoder_t *d, mp3_priv_t *p, uint32_t begin, long anchor)
{
    uint32_t n = p->meta.xing_frames;
    if (!p->declared || begin >= n || n - begin > 352) return false;
    long span = (long)(n - begin + 2) * 1441;
    if (p->audio_end - anchor <= span * 2) return false;
    seek_bytes(d, p, p->audio_end - span);
    if (!find_frame(d, p)) return false;
    long first = dio_tell(d) - p->avail, pos = first;
    uint32_t count = 0;
    while (pos < p->audio_end)
    {
        if (p->avail < 2048) refill(d, p);
        if (p->avail < 4) return false;
        int bytes = frame_bytes(p->ptr);
        uint16_t id = ((p->ptr[1] & 0x1E) << 8) | (p->ptr[2] & 0x0C);
        if (!bytes || bytes > p->avail || id != p->stream_id || ++count > n) return false;
        p->ptr += bytes;
        p->avail -= bytes;
        pos += bytes;
    }
    if (d->io_failed || pos != p->audio_end || n - count > begin) return false;
    p->frame_no = n - count;
    p->derived = true;
    seek_bytes(d, p, first);
    return !d->io_failed;
}

static long approximate_start(const mp3_priv_t *p, uint32_t begin)
{
    uint64_t total = p->meta.xing_frames ? (uint64_t)p->meta.xing_frames * p->meta.spf :
                     p->meta.total + p->meta.skip0;
    if (!total) return p->audio_first;
    uint32_t fraction = (uint32_t)((uint64_t)begin * p->meta.spf * 65536 / total);
    if (p->meta.has_toc && fraction < 65536)
    {
        uint32_t pct = fraction * 100, i = pct >> 16;
        uint32_t lo = p->meta.toc[i], hi = i == 99 ? 256 : p->meta.toc[i + 1];
        fraction = lo * 256 + ((hi - lo) * (pct & 65535) >> 8);
    }
    uint64_t pos = p->audio_first + ((uint64_t)(p->audio_end - p->audio_first) * fraction >> 16);
    return pos < (uint64_t)p->audio_end ? (long)pos : p->audio_end - 1;
}

static uint64_t mp3_seek(decoder_t *d, uint64_t frame)
{
    mp3_priv_t *p = d->priv;

    MP3UseFastBuffer(p->h);
    MP3ResetDecoder(p->h);

    memset(p->recent, 0, sizeof(p->recent));
    if (!p->meta.total) frame = 0;
    else if (frame >= p->meta.total) frame = p->meta.total - 1;
    uint64_t raw = frame + p->meta.skip0;
    uint32_t target = (uint32_t)(raw / p->meta.spf);
    uint32_t begin = target > PREROLL ? (target - PREROLL) & ~(POINT_STEP - 1u) : 0;
    uint32_t k = begin / p->stride;
    if (k >= ANCHORS) k = ANCHORS - 1;
    while (k && !p->offset[k]) k--;
    p->frame_no = k * p->stride;
    long anchor = p->offset[k] - 1;
    p->errors = 0;
    p->derived = d->approximate = false;
    d->io_failed = false;
    bool fast = !d->exact_seek && !p->indexed;
    bool direct = fast && begin > p->frame_no &&
                  (fixed_start(d, p, begin, anchor) || tail_start(d, p, begin, anchor));
    if (!direct)
    {
        long pos = anchor;
        if (fast && p->declared && p->meta.has_toc && begin > p->frame_no)
        {
            // Avoid scanning two MiB just to throw that position away. Near
            // or already indexed requests still use the exact walk below.
            long estimate = approximate_start(p, begin);
            if (estimate - anchor >= SEEK_BUDGET)
            {
                pos = estimate;
                p->frame_no = begin;
                d->approximate = true;
            }
        }
        seek_bytes(d, p, pos);
    }

    // Header-only walk from the last known anchor, decoding just the final
    // frames needed for the Layer III reservoir and overlap history.
    while (p->frame_no < begin)
    {
        if (!direct && fast && dio_tell(d) - p->avail - anchor >= SEEK_BUDGET)
        {
            // Bound a first jump across a very long unindexed file. Don't
            // poison the exact seek table with estimates from the Xing TOC.
            seek_bytes(d, p, approximate_start(p, begin));
            d->approximate = true;
            p->frame_no = begin;
            break;
        }
        if (!find_frame(d, p))
        {
            // If a damaged file or inaccurate duration defeated the scan,
            // start from a known boundary instead of reporting a false seek.
            seek_bytes(d, p, anchor);
            p->frame_no = k * p->stride;
            raw = (uint64_t)p->frame_no * p->meta.spf;
            if (raw < p->meta.skip0) raw = p->meta.skip0;
            frame = raw - p->meta.skip0;
            break;
        }
        remember(d, p);
        int bytes = frame_bytes(p->ptr);
        p->ptr += bytes;
        p->avail -= bytes;
        p->frame_no++;
    }
    p->skip = raw - (uint64_t)p->frame_no * p->meta.spf;
    p->produced = frame;
    return frame;
}

static void mp3_close(decoder_t *d)
{
    mp3_priv_t *p = d->priv;
    if (p)
    {
        mp3_index_cancel(d);
        if (p->h)
            MP3FreeDecoder(p->h);
        free(p);
    }
}

const decoder_ops_t mp3_ops = {.open = mp3_open, .read = mp3_read, .seek = mp3_seek, .close = mp3_close, .read16 = mp3_read16, .probe = mp3_probe};
