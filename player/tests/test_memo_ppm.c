// Animated memos: against the references of make_memo.py in every order,
// and with damaged copies. usage: test_memo_ppm [-r rounds] FILE.ppm ...
// A file without a .ref is only opened, played and damaged.
#include "memo_ppm.h"
#include "view_stream.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned seed = 1, pumps;
static unsigned rnd(unsigned n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}
static void pump(void) { pumps++; }

static uint8_t *load(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    rewind(f);
    uint8_t *p = malloc(*n + 1);
    assert(p && fread(p, 1, *n, f) == (size_t)*n && !fclose(f));
    return p;
}

static void same_frame(const uint8_t *ref, unsigned i)
{
    const uint8_t *want = ref + 8 + i * (4 + 2 * PPM_LAYER);
    ppm_frame_t f;
    assert(ppm_frame(i, &f));
    static const uint16_t pens[2][4] = {{0xFFFF, 0xFFFF, 0x94BF, 0xFCE1}, {0x8421, 0x8421, 0x94BF, 0xFCE1}};
    assert(f.paper == (want[0] ? 0xFFFF : 0x8421));
    assert(f.pen[0] == pens[want[0]][want[1]] && f.pen[1] == pens[want[0]][want[2]]);
    assert(!memcmp(f.layer[0], want + 4, PPM_LAYER) && !memcmp(f.layer[1], want + 4 + PPM_LAYER, PPM_LAYER));
}

static void compare(const uint8_t *ref, long bytes)
{
    const ppm_info_t *info = ppm_info();
    unsigned count = view_u32(ref);
    assert(info->frames == count && info->speed == view_u32(ref + 4) && !info->damaged);
    for (unsigned i = 0; i < count; i++) same_frame(ref, i);
    for (unsigned i = 0; i < 100; i++) same_frame(ref, rnd(count));
    for (int i = count; i-- > (int)count - 30 && i >= 0;) same_frame(ref, i);

    const uint8_t *at = ref + 8 + count * (4 + 2 * PPM_LAYER);
    int total = view_u32(at);
    const int16_t *want = (const int16_t *)(at + 4);
    assert(at + 4 + total * 2 == ref + bytes);
    int16_t *out = malloc(total * 2 + 16);
    int done = 0;
    for (int n; (n = ppm_audio(out + done, 1 + rnd(700)));) done += n;
    assert(done == total && !memcmp(out, want, total * 2) && (int)ppm_audio_position() == total);
    // Any frame sounds as it does when the memo runs up to it.
    for (int i = 0; i < 40; i++)
    {
        unsigned frame = rnd(count);
        ppm_audio_seek(frame);
        int from = ppm_audio_position(), n = ppm_audio(out, 1 + rnd(6000));
        assert(from == (int)(frame * 819200ull / info->speed));
        assert(!memcmp(out, want + from, n * 2));
        assert(ppm_frame_at(from) == frame && (!frame || ppm_frame_at(from - 1) == frame - 1));
    }
    assert(ppm_frame_at(total + 5) == count - 1);
    ppm_audio_seek(count + 7);
    assert(!ppm_audio(out, 10) && !ppm_audio(out, 0) && !ppm_audio(out, -1));
    free(out);
}

// Everything a viewer does, on a file that may be damaged.
static void use(const char *path)
{
    static int16_t pcm[700];
    static uint16_t small[64 * 48];
    if (!ppm_open(path, pump)) return;
    const ppm_info_t *info = ppm_info();
    assert(info->frames && info->speed && strlen(info->author) < 32 && ppm_thumbnail(small));
    ppm_frame_t f;
    for (unsigned i = 0; i < info->frames && i < 40; i++) assert(ppm_frame(i, &f));
    for (unsigned i = 0; i < 4; i++) assert(ppm_frame(rnd(info->frames), &f));
    assert(!ppm_frame(info->frames, &f));
    for (int i = 0; i < 6; i++)
    {
        for (int k = 0; k < 4; k++) ppm_audio(pcm, 700);
        ppm_audio_seek(rnd(info->frames));
    }
}

static void damage(const uint8_t *data, long n, int rounds)
{
    char path[] = "damaged-XXXXXX.ppm";
    int fd = mkstemps(path, 4);
    assert(fd >= 0 && !close(fd));
    uint8_t *copy = malloc(n);
    for (int i = 0; i < rounds; i++)
    {
        long size = i % 4 ? n : (long)rnd(n);
        memcpy(copy, data, n);
        for (unsigned k = rnd(12) + 1; k-- && size;)
        {
            // The headers decide more than the pictures.
            long at = i & 1 ? 4 + rnd(12) : rnd(3) ? 0x6A0 + rnd(200) : rnd(size);
            if (i % 8 == 6) at = n - 1 - rnd(n < 4000 ? n : 4000);
            if (at < size) copy[at] = rnd(2) ? rnd(256) : (uint8_t)(copy[at] ^ 1u << rnd(8));
        }
        FILE *f = fopen(path, "wb");
        assert(f && fwrite(copy, 1, size, f) == (size_t)size && !fclose(f));
        use(path);
    }
    ppm_close();
    remove(path);
    free(copy);
}

int main(int argc, char **argv)
{
    int rounds = 300, files = 0;
    assert(!ppm_open("no such file.ppm", pump) && !ppm_info()->frames && !ppm_audio((int16_t[2]){0}, 2));
    assert(!ppm_is_memo((const uint8_t *)"P6\n256 192\n255\n...."));
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "-r")) { rounds = atoi(argv[++i]); continue; }
        long n, bytes = 0;
        uint8_t *data = load(argv[i], &n);
        assert(data && ppm_is_memo(data));
        char name[512];
        snprintf(name, sizeof(name), "%.*sref", (int)strlen(argv[i]) - 3, argv[i]);
        uint8_t *ref = load(name, &bytes);
        assert(ppm_open(argv[i], pump));
        const ppm_info_t *p = ppm_info();
        printf("%s: %u frames, %u.%02u fps, \"%s\" (\"%s\")%s%s%s%s\n", argv[i], p->frames, p->speed / 100,
               p->speed % 100, p->author, p->original, p->loop ? ", loop" : "", p->locked ? ", locked" : "",
               p->sound ? ", sound" : "", ref ? "" : ", no reference");
        if (ref) compare(ref, bytes);
        view_set_cancelled(true);
        assert(!ppm_open(argv[i], pump));
        view_set_cancelled(false);
        damage(data, n, rounds);
        free(data);
        free(ref);
        files++;
    }
    ppm_close();
    assert(files && pumps);
    printf("%d animated memos and %d damaged copies of each PASS\n", files, rounds);
}
