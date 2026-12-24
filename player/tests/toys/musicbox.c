// The music box: its files whatever is in them, and its movement whatever the hand does.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phys_musicbox.c"
#include "gen/musicbox.h"

static void whole(const mb_tune_t *t)
{
    assert(t->steps >= MB_LEAST && t->steps <= MB_STEPS && t->tempo >= 30 && t->tempo <= 900);
    assert(t->beat >= 1 && t->beat <= 12 && t->bar >= 1 && t->bar <= 12);
    assert(strlen(t->title) < MB_NAME && strlen(t->by) < MB_NAME);
    for (int i = 0; i < MB_STEPS; i++) assert(!(t->pin[i] >> MB_NOTES));
}

// The buffer is exactly as long as the text, so that the sanitizer sees a byte too many.
static bool read(mb_tune_t *t, const char *s, size_t n)
{
    char *b = malloc(n ? n : 1);
    memcpy(b, s, n);
    const bool ok = mb_read(t, b, n);
    free(b);
    whole(t);
    return ok;
}

static void same(const mb_tune_t *a, const mb_tune_t *b)
{
    assert(a->steps == b->steps && a->tempo == b->tempo && a->beat == b->beat && a->bar == b->bar);
    assert(!memcmp(a->pin, b->pin, sizeof(a->pin)) && !strcmp(a->title, b->title) && !strcmp(a->by, b->by));
}

static float rnd(void) { return rand() / (float)RAND_MAX; }

int main(int argc, char **argv)
{
    static mb_tune_t t, u, tune[MUSICBOX_TUNES];
    static char out[MB_TEXT], text[70000];
    // ---- small files by hand
    assert(!read(&t, "", 0));
    assert(!read(&t, "# only a comment\n\n", 18));
    assert(!read(&t, "hello\nworld", 11));
    const char *a = "\xEF\xBB\xBFtitle: \t Test |  x \r\nTempo:  99999\r\nbeat:0\r\nC5 e5\tg5,f#6;H9 c55 \r\n-\r\n\r\n.\r\ng4";
    assert(read(&t, a, strlen(a)));
    assert(t.steps == MB_LEAST && t.tempo == 900 && t.beat == 1 && t.pin[0] == (1u << 3 | 1u << 5 | 1u << 7 | 1u << 16) && !t.pin[1] && !t.pin[2] && t.pin[3] == 1);
    assert(!strcmp(t.title, "Test |  x"));
    assert(!read(&t, "c5\0\nd5\n", 7));
    size_t n = 0;
    for (int i = 0; i < 5000; i++) n += sprintf(text + n, "c5 d5\n");
    assert(read(&t, text, n) && t.steps == MB_STEPS);
    memset(text, 'g', 60000);
    memcpy(text, "title: ", 7);
    assert(!read(&t, text, 60000) && strlen(t.title) == MB_NAME - 1);
    n = sprintf(text, "title: x");
    for (int i = 0; i < 40; i++) n += sprintf(text + n, "가");
    n += sprintf(text + n, "\n-\n");
    assert(read(&t, text, n) && (strlen(t.title) - 1) % 3 == 0);            // not cut through a letter
    char w[8];
    mb_word(w, sizeof(w), "가나다라|abcdefghijk", false); assert(!strcmp(w, "가나"));
    mb_word(w, sizeof(w), "가나다라|abcdefghijk", true); assert(!strcmp(w, "abcdefg"));
    mb_word(w, sizeof(w), "one", true); assert(!strcmp(w, "one"));
    // ---- the fullest tune there can be fits
    mb_clear(&t, MB_STEPS);
    for (int i = 0; i < MB_STEPS; i++) t.pin[i] = (1u << MB_NOTES) - 1;
    memset(t.title, 'T', MB_NAME - 1);
    memset(t.by, 'B', MB_NAME - 1);
    t.beat = t.bar = 1;
    n = mb_write(&t, out, sizeof(out));
    printf("fullest file %u bytes of %u\n", (unsigned)n, MB_TEXT);
    assert(n && read(&u, out, n));
    same(&t, &u);
    assert(!mb_write(&t, out, 500));
    // ---- the built-in ones: read, write, read
    FILE *f = fopen(argc > 1 ? argv[1] : "../assets/toys/musicbox.toy", "rb");
    if (!f) f = fopen("assets/toys/musicbox.toy", "rb");
    assert(f);
    uint32_t head[4 + 4 * 6];
    assert(fread(head, 4, 4 + 4 * 6, f) == 4 + 4 * 6 && head[1] == MUSICBOX_MAKE);
    const uint32_t at = head[4 + 4 * 5], size = head[4 + 4 * 5 + 1];        // PACK_DATA
    static char data[65536];
    assert(size <= sizeof(data) && !fseek(f, at, SEEK_SET) && fread(data, 1, size, f) == size);
    fclose(f);
    for (int i = 0; i < MUSICBOX_TUNES; i++)
    {
        assert(read(&tune[i], data + MUSICBOX_TUNE_AT + musicbox_tune[i], musicbox_tune[i + 1] - musicbox_tune[i]));
        n = mb_write(&tune[i], out, sizeof(out));
        assert(n && read(&u, out, n));
        same(&tune[i], &u);
        int pins = 0;
        for (int s = 0; s < tune[i].steps; s++) pins += __builtin_popcount(tune[i].pin[s]);
        printf("%-60s %3d steps %3d pins, %u bytes\n", tune[i].title, tune[i].steps, pins, (unsigned)n);
        assert(pins > 30);
    }
    // ---- damaged files
    srand(5);
    for (int k = 0; k < 60000; k++)
    {
        n = mb_write(&tune[k % MUSICBOX_TUNES], out, sizeof(out));
        for (int i = rand() % 60; i >= 0; i--) out[rand() % n] = rand() % 3 ? "\n#: -|abcdefg456789\0\r\t"[rand() % 22] : (char)rand();
        const size_t from = rand() % 4 ? 0 : rand() % n;
        read(&t, out + from, rand() % (n - from + 1));
    }
    // ---- one turn forwards plucks every pin once, one backwards only clatters; at any speed
    for (int i = 0; i < MUSICBOX_TUNES; i++)
        for (float w0 = 1.5f; w0 < 28; w0 *= 1.7f)
            for (int dir = 1; dir >= -1; dir -= 2)
            {
                mb_move_t m = {.at = tune[i].steps - .9f};
                static int seen[MB_STEPS];
                memset(seen, 0, sizeof(seen));
                int kinds[3] = {0};
                float gone = 0, turned = 0;
                while (gone < tune[i].steps - .01f)
                {
                    mb_hit_t h[8];
                    const float before = m.at;
                    const int c = mb_step(&m, &tune[i], w0 * dir, h, 8, 1 / 240.f);
                    assert(c <= 6);
                    for (int q = 0; q < c; q++) { kinds[h[q].what]++; if (h[q].what != MB_TOUCH) { seen[h[q].step]++; assert(tune[i].pin[h[q].step]); } }
                    float d = m.at - before;
                    if (d > tune[i].steps / 2) d -= tune[i].steps;
                    if (d < -tune[i].steps / 2) d += tune[i].steps;
                    gone += fabsf(d);
                    turned += fabsf(m.crank_w) / 240;
                }
                assert(dir > 0 ? !kinds[MB_CLACK] : !kinds[MB_PLUCK] && !kinds[MB_TOUCH]);
                for (int s = 0; s < tune[i].steps; s++) if (tune[i].pin[s] && seen[s] != 1) { printf("tune %d step %d heard %d times\n", i, s, seen[s]); return 1; }
                assert(fabsf(turned / 6.2832f - MB_WORM) < .3f);
            }
    // ---- a hand that never knows what it wants, ten minutes
    mb_move_t m = {0};
    float goal = 0;
    for (int s = 0; s < 240 * 600; s++)
    {
        if (rand() % 100 == 0) goal = (rnd() - .4f) * 60;
        if (rand() % 3000 == 0) { m.runs = !m.runs; m.spring = rnd() * MB_WOUND; }
        if (rand() % 20000 == 0) { t = tune[rand() % MUSICBOX_TUNES]; m.at = fmodf(m.at, t.steps); }
        if (!s) t = tune[0];
        mb_hit_t h[8];
        mb_step(&m, &t, goal, h, 8, 1 / 240.f);
        assert(isfinite(m.at) && m.at >= 0 && m.at < t.steps && isfinite(m.speed) && fabsf(m.speed) < 60 && m.crank >= 0 && m.crank < 6.2832f && isfinite(m.fan) && m.spring >= 0);
    }
    // ---- the spring: how long, how it ends
    for (int i = 0; i < MUSICBOX_TUNES; i += 3)
    {
        m = (mb_move_t){.runs = true, .spring = MB_WOUND};
        float s = 0, tenth = 0, last = 0;
        while (m.runs)
        {
            mb_hit_t h[8];
            const int c = mb_step(&m, &tune[i], 0, h, 8, 1 / 240.f);
            for (int q = 0; q < c; q++) if (h[q].what == MB_PLUCK) last = s;
            s += 1 / 240.f;
            if (fabsf(s - 10) < .003f) tenth = m.speed * 60;
            assert(s < 400);
        }
        printf("spring: %.0f s, %.0f steps a minute of %d, last note at %.1f s\n", s, tenth, tune[i].tempo, last);
        assert(s > MB_WOUND && fabsf(tenth - tune[i].tempo) < 6);
        // and the hand can take over from there
        m = (mb_move_t){.at = m.at, .speed = m.speed};
        for (int q = 0; q < 240; q++) { mb_hit_t h[8]; mb_step(&m, &tune[i], 0, h, 8, 1 / 240.f); }
        assert(m.speed == 0);
    }
    puts("musicbox ok");
    return 0;
}
