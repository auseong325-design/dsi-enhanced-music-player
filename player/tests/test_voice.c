// The sound of the voice page: IMA ADPCM against ffmpeg both ways (ffmpeg
// rounds each step once, the reference bit by bit), WAV
// headers cut and damaged at every byte, the rate converter, the effects and
// the wave picture. Usage: test_voice DIR (a folder for the files).
#include "../common/voice_ipc.h"
#include "../studio.twl/adpcm.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *dir;
static char *path(const char *name)
{
    static char p[4][512];
    static int i;
    i = (i + 1) & 3;
    snprintf(p[i], sizeof(p[i]), "%s/%s", dir, name);
    return p[i];
}

static void *load(const char *name, size_t *n)
{
    FILE *f = fopen(path(name), "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    rewind(f);
    uint8_t *p = malloc(*n + 1);
    assert(fread(p, 1, *n, f) == *n);
    fclose(f);
    return p;
}

static void run(const char *command)
{
    if (system(command)) { fprintf(stderr, "failed: %s\n", command); exit(1); }
}

// Something like speech: a gliding buzz with pauses, and noise.
static void speech(int16_t *s, int n)
{
    double phase = 0;
    for (int i = 0; i < n; i++)
    {
        const double t = i / (double)VOICE_RATE, f = 140 + 40 * sin(t * 3);
        phase += f / VOICE_RATE;
        double v = 0;
        for (int h = 1; h < 20; h++) v += sin(2 * M_PI * phase * h) / h * (h % 5 ? 1 : 0.3);
        const double loud = fmax(0, sin(t * 7)) * 9000;
        s[i] = lrint(v * loud + (rand() % 400 - 200) * (sin(t * 5) > 0.8 ? 6 : 1));
    }
}

static double snr(const int16_t *a, const int16_t *b, int n)
{
    double s = 1, e = 1;
    for (int i = 0; i < n; i++) { s += (double)a[i] * a[i]; e += (double)(a[i] - b[i]) * (a[i] - b[i]); }
    return 10 * log10(s / e);
}

static size_t make(const int16_t *s, int n, bool pcm, uint8_t **file)
{
    const size_t size = WAV_HEAD + wav_bytes(pcm, n);
    uint8_t *f = calloc(1, size);
    wav_head(f, pcm, n);
    if (pcm) memcpy(f + WAV_HEAD, s, n * 2);
    else
    {
        ima_t state = {0, 0};
        int16_t block[IMA_FRAMES];
        for (int i = 0, o = WAV_HEAD; i < n; i += IMA_FRAMES, o += IMA_BLOCK)
        {
            for (int k = 0; k < IMA_FRAMES; k++) block[k] = i + k < n ? s[i + k] : 0;
            ima_encode(&state, block, f + o);
        }
    }
    *file = f;
    return size;
}

static int decode(const uint8_t *f, const wav_t *w, int16_t *out)
{
    int made = 0;
    static int16_t block[4096];
    for (uint32_t at = 0; at < w->bytes; at += w->block)
    {
        int bytes = w->bytes - at < (uint32_t)w->block ? (int)(w->bytes - at) : w->block;
        if (bytes < 4) break;
        int n = ima_decode(f + w->start + at, bytes, block);
        if (made + n > (int)w->frames) n = w->frames - made;
        memcpy(out + made, block, n * 2);
        made += n;
    }
    return made;
}

static void files(void)
{
    enum { N = 16000 * 7 + 123 };
    static int16_t s[N + 1024], back[N + 1024];
    char cmd[2048];
    speech(s, N);
    FILE *f = fopen(path("speech.raw"), "wb");
    fwrite(s, 2, N, f);
    fclose(f);
    for (int pcm = 0; pcm < 2; pcm++)
    {
        uint8_t *file;
        const size_t size = make(s, N, pcm, &file);
        f = fopen(path("ours.wav"), "wb");
        fwrite(file, 1, size, f);
        fclose(f);
        wav_t w;
        assert(wav_read(file, WAV_HEAD, size, &w) && w.pcm == pcm && w.frames == N && w.rate == VOICE_RATE && w.start == WAV_HEAD);
        snprintf(cmd, sizeof(cmd), "ffmpeg -v error -y -i %s -f s16le %s", path("ours.wav"), path("ours.raw"));
        run(cmd);
        size_t n;
        int16_t *theirs = load("ours.raw", &n);
        if (pcm) assert(n == N * 2 && !memcmp(theirs, s, n));
        else
        {
            const int m = decode(file, &w, back);
            assert(m == N && n >= N * 2);
            printf("ADPCM as ffmpeg decodes it: %.1f dB beside ours, %.1f dB beside the sound\n", snr(back, theirs, N), snr(s, theirs, N));
            assert(snr(back, theirs, N) > 45);
            assert(snr(s, back, N) > 24);
        }
        free(theirs);
        free(file);
    }
    for (int block = 256; block <= 1024; block *= 2)
    {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v error -y -f s16le -ar 16000 -ac 1 -i %s -c:a adpcm_ima_wav -block_size %d %s"
                 " && ffmpeg -v error -y -i %s -f s16le %s", path("speech.raw"), block, path("theirs.wav"), path("theirs.wav"), path("theirs.raw"));
        run(cmd);
        size_t n, raw;
        uint8_t *file = load("theirs.wav", &n);
        int16_t *want = load("theirs.raw", &raw);
        wav_t w;
        assert(wav_read(file, n < 512 ? n : 512, n, &w) && !w.pcm && w.block == block && w.frames <= N + 1024);
        const int m = decode(file, &w, back);
        assert(m == (int)w.frames && raw >= (size_t)m * 2);
        printf("ffmpeg's ADPCM, block %d: %.1f dB beside its own decoder\n", block, snr(want, back, m));
        assert(snr(want, back, m) > 38);        // the rounding adds up along a block
        free(file);
        free(want);
    }
    // Loud noise: every nibble and the end stops.
    for (int i = 0; i < N; i++) s[i] = i % 3000 < 1500 ? rand() : i % 7 < 3 ? 32767 : -32768;
    uint8_t *file;
    size_t size = make(s, N, false, &file), n;
    wav_t w;
    assert(wav_read(file, WAV_HEAD, size, &w));
    decode(file, &w, back);
    f = fopen(path("ours.wav"), "wb");
    fwrite(file, 1, size, f);
    fclose(f);
    snprintf(cmd, sizeof(cmd), "ffmpeg -v error -y -i %s -f s16le %s", path("ours.wav"), path("ours.raw"));
    run(cmd);
    int16_t *theirs = load("ours.raw", &n);
    assert(snr(theirs, back, N) > 50);
    free(theirs);
    free(file);
}

static void heads(void)
{
    static int16_t s[4000];
    speech(s, 4000);
    int read = 0;
    for (int pcm = 0; pcm < 2; pcm++)
    {
        uint8_t *file;
        const size_t size = make(s, 4000, pcm, &file);
        for (size_t cut = 0; cut <= size; cut++)
        {
            uint8_t *part = malloc(cut ? cut : 1);      // exact, for the sanitizer
            memcpy(part, file, cut);
            wav_t w;
            const bool ok = wav_read(part, cut < 512 ? cut : 512, cut, &w);
            if (ok)
            {
                read++;
                assert(w.start + w.bytes <= cut && w.frames <= 4000);
                static int16_t out[8192];
                if (!pcm) assert(decode(part, &w, out) <= 4000);
            }
            else assert(cut < WAV_HEAD);
            free(part);
        }
        for (int i = 0; i < 200000; i++)
        {
            uint8_t head[WAV_HEAD];
            memcpy(head, file, WAV_HEAD);
            for (int k = rand() % 4; k >= 0; k--) head[rand() % 4 ? rand() % 72 : rand() % WAV_HEAD] = rand();
            wav_t w;
            if (!wav_read(head, 1 + rand() % WAV_HEAD, rand() % 3 ? size : (uint32_t)rand(), &w)) continue;
            assert(w.block >= 2 && w.block <= 2048 && w.rate >= 4000 && w.rate <= 48000);
        }
        free(file);
    }
    printf("headers: every cut and 400000 damaged ones, %d cut files readable\n", read);
}

static double level(const int16_t *s, int n)
{
    double e = 0;
    for (int i = 0; i < n; i++) e += (double)s[i] * s[i];
    return 20 * log10(sqrt(e / n) / 23170 + 1e-9);
}

// One tone through the converter. Returns its level at the output.
static double tone(uint32_t from, uint32_t to, double hz, int expect_n)
{
    enum { N = 48000 };
    static int16_t in[N], out[N * 4 + 100];
    static conv_t c;
    const int n = from / 256 / 2;
    for (int i = 0; i < n; i++) in[i] = lrint(23000 * sin(2 * M_PI * hz * 256 * i / from));
    conv_open(&c, from, to);
    int made = 0, at = 0;
    while (at < n)
    {
        int k = 1 + rand() % 300, room = conv_room(&c);
        if (k > room) k = room;
        if (k > n - at) k = n - at;
        conv_put(&c, in + at, k);
        at += k;
        int got;
        while ((got = conv_get(&c, out + made, 1 + rand() % 200)) > 0) made += got;
    }
    conv_flush(&c);
    for (int got; (got = conv_get(&c, out + made, 100)) > 0; ) made += got;
    if (expect_n) assert(abs(made - (int)((uint64_t)n * to / from)) <= 2);
    return level(out + 500, made - 1000) - level(in, n);
}

static void rates(void)
{
    // Loud sound that ends its eight words with the mark itself does not stop the reader; what has not come does.
    {
        static uint32_t ring[MIC_WORDS];
        for (int at = 0; at < MIC_WORDS; at += MIC_WORDS / 16)
        {
            for (int i = 0; i < MIC_WORDS; i++) ring[i] = MIC_MARK;
            assert(!mic_ring_come(ring, at));
            for (int i = 0; i < 7; i++) { ring[at + i] = 0x00010002; assert(!mic_ring_come(ring, at)); }
            ring[(at + 8) & (MIC_WORDS - 1)] = 5;       // the seventh really is the mark
            assert(mic_ring_come(ring, at) && !mic_ring_come(ring, (at + 8) & (MIC_WORDS - 1)));
            ring[(at + 8) & (MIC_WORDS - 1)] = MIC_MARK;
            ring[at + 7] = 5;
            assert(mic_ring_come(ring, at));
        }
    }
    const uint32_t mic = 12186903, voice = VOICE_RATE * 256;
    printf("microphone to file:");
    for (double hz = 200; hz < 22000; hz *= 1.5)
    {
        const double g = tone(mic, voice, hz, hz == 200);
        printf(" %.0f:%.1f", hz, g);
        if (hz < 5500) assert(fabs(g) < 0.6);
        if (hz > 9500) assert(g < -50);
    }
    printf("\nfile to output:");
    for (double hz = 200; hz < 7900; hz *= 1.5)
    {
        const double g = tone(voice, mic, hz, hz == 200);
        printf(" %.0f:%.1f", hz, g);
        if (hz < 5500) assert(fabs(g) < 0.6);
    }
    printf("\nfast copy:");
    for (double hz = 200; hz < 7900; hz *= 1.5)
    {
        const double g = tone(voice * 3 / 2, voice, hz * 1.5, 0);
        printf(" %.0f:%.1f", hz, g);
        if (hz > 6300) assert(g < -40);
    }
    // Full scale steps must not wrap.
    static conv_t c;
    static int16_t in[2000], out[4000];
    for (int i = 0; i < 2000; i++) in[i] = i % 200 < 100 ? 32767 : -32768;
    conv_open(&c, voice, mic);
    int made = 0;
    for (int at = 0; at < 1000; at += 100) { conv_put(&c, in + at, 100); made += conv_get(&c, out + made, 400); }
    for (int i = 60; i < made; i++)
    {
        const int phase = (int)((int64_t)i * voice / mic) % 200;
        if (phase > 12 && phase < 88) assert(out[i] > 30000);
        if (phase > 112 && phase < 188) assert(out[i] < -30000);
    }
    printf("\n");
}

static void effects(void)
{
    static int16_t s[16000], t[16000];
    robot_t r;
    robot_open(&r);
    int top = 0;
    for (int pass = 0; pass < 3; pass++)
    {
        speech(s, 16000);
        if (pass == 1) for (int i = 0; i < 16000; i++) s[i] = i / 64 % 2 ? 32767 : -32768;
        if (pass == 2) for (int i = 0; i < 16000; i++) s[i] = 32767;
        memcpy(t, s, sizeof(t));
        robot_run(&r, t, 16000);
        for (int i = 1; i < 16000; i++) { if (abs(t[i]) > top) top = abs(t[i]); if (pass == 2 && i > 2000) assert(t[i] > 0); }
        printf("robot %d: %.1f dB in, %.1f dB out\n", pass, level(s, 16000), level(t, 16000));
        assert(level(t, 16000) > level(s, 16000) - 9);
    }
    assert(voice_gain(0) == 256 && voice_gain(32767) == 256 && voice_gain(100) == 1536 && voice_gain(13000) == 512);
    for (int i = 0; i < 16000; i++) s[i] = i * 4 - 32000;
    memcpy(t, s, sizeof(t));
    voice_scale(t, 16000, 600);
    for (int i = 1; i < 16000; i++) assert(t[i] >= t[i - 1]);
    hum_t h = {0};
    for (int i = 0; i < 16000; i++) s[i] = 5000 + (i & 1 ? 1000 : -1000);
    hum_run(&h, s, 16000);
    int mean = 0;
    for (int i = 8000; i < 16000; i++) mean += s[i];
    assert(abs(mean / 8000) < 10 && abs(s[15999] - 1000) < 40);
    for (int i = 0; i < 16000; i++) s[i] = i % 400 < 200 ? 32767 : -32768;
    h.low = -32768 * 256;
    hum_run(&h, s, 16000);
}

static void picture(void)
{
    static int16_t s[1000];
    static peaks_t p;
    for (int per = 1; per < 300; per += 97)
        for (int total = 0; total < 700000; total += 1 + total * 2)
        {
            peaks_open(&p, per);
            for (int at = 0; at < total; )
            {
                int n = 1 + rand() % 1000;
                if (n > total - at) n = total - at;
                for (int i = 0; i < n; i++) s[i] = at + i == total / 2 ? -32768 : (at + i) % 100;
                peaks_run(&p, s, n);
                at += n;
            }
            assert(p.count <= PEAKS && p.count == (int)(total / p.per));
            assert(p.count * p.per + (p.per - p.left) == (uint32_t)total);
            if (!total) continue;
            assert(peaks_all(&p) == 127);
            const int at = total / 2 / p.per;
            for (int i = 0; i < p.count; i++) assert((p.top[i] == 127) == (i == at));
        }
    puts("wave picture: columns and lengths agree");
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : ".";
    srand(7);
    setvbuf(stdout, NULL, _IOLBF, 0);
    files();
    heads();
    rates();
    effects();
    picture();
    puts("voice PASS");
}
