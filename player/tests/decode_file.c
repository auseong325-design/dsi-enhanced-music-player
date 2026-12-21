// Host tool: decode a file with the player's decoders.
//
//   decode_file info <file>
//   decode_file raw <file> <out.s32le>            native rate, Q31 interleaved
//   decode_file seek <file> <frame> <n> <out>     seek, then decode n frames
//   decode_file resample <file> <out.s16le>       47.605 kHz stereo s16 (TPDF)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"
#include "decoder.h"
#include "resampler.h"

static decoder_t *open_or_die(const char *path, track_info_t *info)
{
    char err[96];
    decoder_t *d = decoder_open(path, info, err, sizeof(err));
    if (d == NULL)
    {
        fprintf(stderr, "open failed: %s\n", err);
        exit(2);
    }
    return d;
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        fprintf(stderr, "usage: see source\n");
        return 1;
    }
    const char *mode = argv[1];
    track_info_t info;
    decoder_t *d = open_or_die(argv[2], &info);
    static int32_t buf[4096 * 2];

    if (!strcmp(mode, "info"))
    {
        printf("codec=%s rate=%d channels=%d bits=%d kbps=%d vbr=%d gapless=%d frames=%llu\n",
               info.codec, info.rate, info.channels, info.bits, info.kbps, info.vbr,
               info.gapless, (unsigned long long)info.total_frames);
        printf("title=%s\nartist=%s\nalbum=%s\n", info.tags.title, info.tags.artist, info.tags.album);
        printf("genre=%s track=%u disc=%u rg=%u,%d,%d,%u,%u\n", info.tags.genre,
               info.tags.track, info.tags.disc, info.tags.rg.flags, info.tags.rg.track_db100,
               info.tags.rg.album_db100, info.tags.rg.track_peak, info.tags.rg.album_peak);
        printf("art=%u,%u\n", (unsigned)info.art_offset, (unsigned)info.art_size);
    }
    else if (!strcmp(mode, "raw") || !strcmp(mode, "seek") || !strcmp(mode, "exact"))
    {
        const char *outp = argv[!strcmp(mode, "raw") ? 3 : 5];
        long limit = -1;
        if (strcmp(mode, "raw"))
        {
            d->exact_seek = !strcmp(mode, "exact");
            uint64_t got = decoder_seek(d, strtoull(argv[3], NULL, 10));
            limit = atol(argv[4]);
            fprintf(stderr, "seek reached %llu\n", (unsigned long long)got);
        }
        FILE *o = fopen(outp, "wb");
        if (!o) return 4;
        long total = 0;
        while (limit < 0 || total < limit)
        {
            int want = 4096;
            if (limit >= 0 && limit - total < want)
                want = (int)(limit - total);
            int n = decoder_read(d, buf, want);
            if (n <= 0)
                break;
            fwrite(buf, sizeof(int32_t) * info.channels, n, o);
            total += n;
        }
        if (ferror(o) || fclose(o)) return 4;
        printf("frames=%ld\n", total);
    }
    else if (!strcmp(mode, "art"))
    {
        // Cover art decoded to 96x96 BGR555, written raw to argv[3].
        static uint16_t px[96 * 96];
        art_src_t src = {0};
        bool found = art_find(argv[2], &info, &src);
        bool ok = found && art_decode(&src, px, 96, 0x8000);
        printf("art found=%d decoded=%d err=%d src=%s@%u+%u\n", found, ok, art_last_error,
               found ? src.path : "",
               (unsigned)src.offset, (unsigned)src.size);
        FILE *o = fopen(argv[3], "wb");
        if (!o) return 4;
        fwrite(px, 2, 96 * 96, o);
        if (ferror(o) || fclose(o)) return 4;
        if (!ok)
            return 3;
    }
    else if (!strcmp(mode, "resample") || !strcmp(mode, "resample16"))
    {
        // resample16: the s16 path the player uses for <= 16-bit sources.
        bool use16 = !strcmp(mode, "resample16") && info.bits <= 16 && decoder_has_read16(d);
        static int16_t buf16[4096 * 2];
        resampler_t *rs = malloc(sizeof(*rs));
        if (!resampler_init(rs, info.rate, info.channels, info.bits, 32768))
        {
            fprintf(stderr, "unsupported rate\n");
            return 2;
        }
        FILE *o = fopen(argv[3], "wb");
        if (!o) return 4;
        static int16_t out[8192 * 2];
        long total = 0;
        bool eof = false;
        int tail = rs->taps / 2;
        while (1)
        {
            int space = resampler_input_space(rs);
            if (space > 4096)
                space = 4096;
            if (!eof)
            {
                int n = use16 ? decoder_read16(d, buf16, space) : decoder_read(d, buf, space);
                if (n <= 0)
                    eof = true;
                else if (use16)
                    resampler_push16(rs, buf16, n);
                else
                    resampler_push(rs, buf, n);
            }
            else if (tail > 0)
            {
                int n = tail < space ? tail : space;
                resampler_push_silence(rs, n);
                tail -= n;
            }
            int m = resampler_pull(rs, out, 8192);
            fwrite(out, 4, m, o);
            total += m;
            if (eof && tail <= 0 && m == 0)
                break;
        }
        if (ferror(o) || fclose(o)) return 4;
        printf("frames=%ld clipped=%u\n", total, rs->clipped);
    }
    decoder_close(d);
    if (decoder_bad_frames)
        fprintf(stderr, "bad_frames=%u\n", (unsigned)decoder_bad_frames);
    return 0;
}
