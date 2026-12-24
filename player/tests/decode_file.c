// Host tool: decode a file with the player's decoders.
//
//   decode_file info <file>
//   decode_file raw <file> <out.s32le>            native rate, Q31 interleaved
//   decode_file seek <file> <frame> <n> <out>     seek, then decode n frames
//   decode_file resample <file> <out.s16le>       47.605 kHz stereo s16 (TPDF)
//   decode_file probe <file>                      metadata as the library reads it
//   decode_file stress <file> [seconds]           odd sizes and random seeks against
//                                                 a linear decode, prints the worst error
//   decode_file survive <file>                    any result is fine, but no crash
//
// IN_PARTS=1: the file is read into memory first and decoded from there, as a
// track of the cartridge is while USB holds the slot.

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

static void show(const track_info_t *info)
{
    printf("codec=%s rate=%d channels=%d bits=%d kbps=%d vbr=%d gapless=%d frames=%llu\n",
           info->codec, info->rate, info->channels, info->bits, info->kbps, info->vbr,
           info->gapless, (unsigned long long)info->total_frames);
    printf("title=%s\nartist=%s\nalbum=%s\n", info->tags.title, info->tags.artist, info->tags.album);
    printf("genre=%s track=%u disc=%u rg=%u,%d,%d,%u,%u\n", info->tags.genre,
           info->tags.track, info->tags.disc, info->tags.rg.flags, info->tags.rg.track_db100,
           info->tags.rg.album_db100, info->tags.rg.track_peak, info->tags.rg.album_peak);
    printf("art=%u,%u\n", (unsigned)info->art_offset, (unsigned)info->art_size);
}

static uint32_t next_random(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    return *s ^= *s << 5;
}

// Damaged files: open, read and seek must return, whatever they return.
static int survive(const char *path)
{
    track_info_t info;
    char err[96];
    decoder_probe(path, &info);
    decoder_t *d = decoder_open(path, &info, err, sizeof(err));
    if (!d) return 0;
    int32_t *buf = malloc(4096 * 8);
    uint32_t seed = 1;
    for (int round = 0; round < 6; round++)
    {
        for (int k = 0; k < 24; k++)
        {
            int want = 1 + next_random(&seed) % 4096;
            bool narrow = info.bits <= 16 && decoder_has_read16(d) && k & 1;
            int n = narrow ? decoder_read16(d, (int16_t *)buf, want) : decoder_read(d, buf, want);
            if (n > want) abort();
            if (n <= 0) break;
        }
        uint64_t end = info.total_frames ? info.total_frames : info.rate * 100;
        decoder_seek(d, next_random(&seed) % (end + 100));
    }
    free(buf);
    decoder_close(d);
    return 0;
}

static int stress(const char *path, int seconds)
{
    track_info_t info;
    decoder_t *d = open_or_die(path, &info);
    int ch = info.channels;
    long cap = (long)info.rate * seconds, n = 0;
    int32_t *ref = calloc(cap + 5000, 4 * ch), *part = malloc(5000 * 4 * ch);
    uint32_t seed = 7;
    while (n < cap)
    {
        int want = next_random(&seed) % 3 ? 1 + next_random(&seed) % 4999 : 1 + next_random(&seed) % 40;
        int got = decoder_read(d, ref + n * ch, want);
        if (got > want) { printf("FAIL overrun\n"); return 5; }
        if (got <= 0) break;
        n += got;
    }
    double worst = 0, noise = 0, power = 1;
    long moved = 0, compared = 0;
    for (int k = 0; k < 24 && n > 10; k++)
    {
        long at = k == 0 ? 0 : k == 1 ? n - 5 : next_random(&seed) % n, got = 0;
        long reached = decoder_seek(d, at);
        if (reached != at) moved++;
        while (got < 5000)
        {
            int r = decoder_read(d, part + got * ch, 5000 - got > 777 ? 777 : 5000 - got);
            if (r <= 0) break;
            got += r;
        }
        if (reached + got > n) got = n - reached;
        for (long i = 0; i < got * ch; i++)
        {
            double a = ref[reached * ch + i] / 2147483648.0, e = part[i] / 2147483648.0 - a;
            if (e < 0 ? -e > worst : e > worst) worst = e < 0 ? -e : e;
            noise += e * e;
            power += a * a;
        }
        compared += got;
    }
    printf("frames=%ld moved=%ld compared=%ld worst=%.8f ratio=%.1e\n", n, moved, compared, worst, noise / power);
    free(ref);
    free(part);
    decoder_close(d);
    return 0;
}

// Random seeks: what they read from the file, by the kernel's count
static int seeks(const char *path, int count)
{
    track_info_t info;
    decoder_t *d = open_or_die(path, &info);
    unsigned long long sum = 0, worst = 0, before = 0, now;
    unsigned lost = 0;
    srand(5);
    for (int i = 0; i <= count; i++)
    {
        FILE *f = fopen("/proc/self/io", "r");
        if (!f || fscanf(f, "rchar: %llu", &now) != 1) return 4;
        fclose(f);
        if (i > 1)
        {
            sum += now - before;
            if (now - before > worst) worst = now - before;
        }
        before = now;
        uint64_t to = (uint64_t)((double)rand() / RAND_MAX * (info.total_frames - 1));
        if (i < count && decoder_seek(d, to) != to) lost++;
    }
    printf("mean=%llu worst=%llu lost=%u\n", sum / count, worst, lost);
    decoder_close(d);
    return 0;
}

static void hold(const char *path)
{
    static uint8_t *parts[1024];
    FILE *f = fopen(path, "rb");
    long size = 0;
    for (unsigned i = 0; f && i < 1024; i++)
    {
        // Exactly as long as the data, so that a read beyond it is noticed.
        uint8_t *all = malloc(DECODER_PART);
        size_t n = fread(all, 1, DECODER_PART, f);
        parts[i] = realloc(all, n ? n : 1);
        size += n;
        if (n < DECODER_PART) break;
    }
    if (f) fclose(f);
    decoder_cache_only(path, parts, size);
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
    if (getenv("IN_PARTS")) hold(argv[2]);
    if (!strcmp(mode, "probe"))
    {
        if (!decoder_probe(argv[2], &info)) { fprintf(stderr, "probe failed\n"); return 2; }
        show(&info);
        printf("songs=%u\n", decoder_songs(argv[2]));
        return 0;
    }
    if (!strcmp(mode, "survive")) return survive(argv[2]);
    if (!strcmp(mode, "seeks")) return seeks(argv[2], argc > 3 ? atoi(argv[3]) : 500);
    if (!strcmp(mode, "stress")) return stress(argv[2], argc > 3 ? atoi(argv[3]) : 20);
    decoder_t *d = open_or_die(argv[2], &info);
    static int32_t buf[4096 * 2];

    if (!strcmp(mode, "info"))
    {
        show(&info);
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
