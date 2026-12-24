// Test container for the ALAC packet decoder, made by test_alac.py: "ALP1",
// cookie bytes, packets, cookie, the size of each packet, the packets.
// With ALAC_OPS: a decoder for the ARM harness and the benchmark. Else a tool:
// alac_packets raw FILE OUT, or alac_packets fuzz FILE ROUNDS.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "alac.h"

static inline uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

#ifdef ALAC_OPS
#include "decoder.h"

typedef struct {
    alac_t *alac;
    int32_t *pcm;
    uint8_t *packet;
    uint32_t *at, count, next, length, taken, held;
    unsigned channels;
} test_t;

static bool test_open(decoder_t *d, track_info_t *info)
{
    uint8_t head[12], cookie[256], p[4];
    if (dio_read(d, head, 12) != 12 || memcmp(head, "ALP1", 4) || u32(head + 4) > sizeof(cookie)) return false;
    test_t *t = d->priv = calloc(1, sizeof(*t));
    unsigned bits, length;
    dio_read(d, cookie, u32(head + 4));
    t->count = u32(head + 8);
    uint32_t rate, most = 0, at = 12 + u32(head + 4) + t->count * 4;
    t->alac = alac_open(cookie, u32(head + 4), &rate, &t->channels, &bits, &length);
    t->at = malloc((t->count + 1) * 4);
    for (uint32_t i = 0; i < t->count; i++)
    {
        dio_read(d, p, 4);
        t->at[i] = at;
        at += u32(p);
        if (u32(p) > most) most = u32(p);
    }
    t->at[t->count] = at;
    t->length = length;
    t->pcm = malloc(length * t->channels * 4);
    t->packet = malloc(most + 8);
    memcpy(info->codec, "ALAC", 5);
    info->rate = rate;
    info->channels = t->channels;
    info->bits = bits;
    info->total_frames = (t->count - 1) * length;     // The last one can be shorter
    return true;
}

static int test_read(decoder_t *d, int32_t *out, int max)
{
    test_t *t = d->priv;
    if (t->taken == t->held)
    {
        if (t->next == t->count) return 0;
        uint32_t size = t->at[t->next + 1] - t->at[t->next];
        dio_seek(d, t->at[t->next++], SEEK_SET);
        dio_read(d, t->packet, size);
        int n = alac_decode(t->alac, t->packet, size, t->pcm);
        if (n < 0) decoder_bad_frames++, memset(t->pcm, 0, (n = t->length) * t->channels * 4);
        t->held = n;
        t->taken = 0;
    }
    int n = t->held - t->taken;
    if (n > max) n = max;
    memcpy(out, t->pcm + t->taken * t->channels, n * t->channels * 4);
    t->taken += n;
    return n;
}

static uint64_t test_seek(decoder_t *d, uint64_t frame)
{
    test_t *t = d->priv;
    int32_t trash[2];
    t->next = frame / t->length;
    t->held = t->taken = 0;
    if (frame % t->length && test_read(d, trash, 1) > 0) t->taken = frame % t->length;
    return frame;
}

static void test_close(decoder_t *d)
{
    test_t *t = d->priv;
    if (t) alac_close(t->alac), free(t->at), free(t->pcm), free(t->packet), free(t);
    d->priv = NULL;
}

const decoder_ops_t ALAC_OPS = { test_open, test_read, test_seek, test_close, NULL, NULL };
#else

static uint32_t seed = 47605;
static uint32_t dice(uint32_t n) { seed = seed * 1664525 + 1013904223; return (uint64_t)seed * n >> 32; }

int main(int argc, char **argv)
{
    if (argc != 4) return 1;
    FILE *f = fopen(argv[2], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    uint8_t *data = malloc(size);
    if (fread(data, 1, size, f) != (size_t)size) return 1;
    fclose(f);
    int rounds = strcmp(argv[1], "fuzz") ? 0 : atoi(argv[3]);
    uint32_t cookie = u32(data + 4), count = u32(data + 8), good = 0, bad = 0;
    for (int round = 0; round <= rounds; round++)
    {
        uint32_t rate;
        unsigned channels, bits, length;
        uint8_t *setup = malloc(cookie);
        memcpy(setup, data + 12, cookie);
        if (round > rounds / 2) setup[dice(cookie)] = dice(256);
        alac_t *a = alac_open(setup, cookie, &rate, &channels, &bits, &length);
        free(setup);
        if (!a) { if (!rounds) return 2; continue; }
        const uint8_t *sizes = data + 12 + cookie, *at = sizes + count * 4;
        int32_t *pcm = malloc((size_t)length * channels * 4);
        FILE *out = rounds ? NULL : fopen(argv[3], "wb");
        for (uint32_t i = 0; i < count; at += u32(sizes + i++ * 4))
        {
            uint32_t n = u32(sizes + i * 4), cut = n;
            if (rounds && dice(4) == 0) cut = dice(n + 1);
            // Exactly what the interface promises, for the address sanitizer.
            uint8_t *packet = malloc(cut + 8);
            memcpy(packet, at, cut);
            memset(packet + cut, dice(256), 8);
            if (rounds) for (int k = 1 << dice(6); k > 1 && cut; k--) packet[dice(dice(2) ? cut : cut < 40 ? cut : 40)] = dice(256);
            int got = alac_decode(a, packet, cut, pcm);
            if (got < 0) bad++; else good++;
            if (got > (int)length) return 3;
            if (out)
            {
                if (got < 0) { fprintf(stderr, "packet %u\n", i); return 4; }
                fwrite(pcm, 4 * channels, got, out);
            }
            free(packet);
        }
        if (out) fclose(out);
        if (!rounds) printf("rate=%u channels=%u bits=%u length=%u\n", rate, channels, bits, length);
        alac_close(a);
        free(pcm);
    }
    if (rounds) printf("%u decoded, %u refused\n", good, bad);
    free(data);
    return 0;
}
#endif
