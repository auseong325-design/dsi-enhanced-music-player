// Lyrics with times: LRC round trips against the player's own reader, plain
// text, edits, word times, 1,024 lines, damaged files.
#include "lyrics.h"
#include "studio/sync_list.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned seed = 11, checks;
static unsigned rnd(unsigned n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}
#define OK(x) do { assert(x); checks++; } while (0)

typedef struct { char *p; size_t n, cap; } mem_t;
static bool put(void *to, const void *data, size_t n)
{
    mem_t *m = to;
    if (m->n + n + 1 > m->cap) m->p = realloc(m->p, m->cap = (m->n + n + 1) * 2);
    memcpy(m->p + m->n, data, n);
    m->n += n;
    m->p[m->n] = 0;
    return true;
}
static mem_t written(const sync_t *s, const sync_song_t *song)
{
    mem_t m = {0};
    put(&m, "", 0);
    assert(sync_write(s, song, put, &m));
    return m;
}
static void becomes(const char *in, const sync_song_t *song, const char *want)
{
    sync_t s;
    OK(sync_read(&s, in, strlen(in), NULL) == SYNC_OK && !s.changed);
    mem_t m = written(&s, song);
    if (strcmp(m.p, want)) { printf("want\n%s\ngot\n%s\n", want, m.p); abort(); }
    checks++;
    free(m.p);
    sync_free(&s);
}

// The player shows the same lines at the same times.
static void agree(const sync_t *s)
{
    mem_t m = written(s, NULL);
    lyrics_t l;
    char *copy = malloc(m.n + 1);
    memcpy(copy, m.p, m.n + 1);
    const bool there = lyrics_parse(&l, copy, m.n);
    OK(there == (sync_timed(s) > 0));
    if (there)
    {
        OK(l.count == sync_timed(s));
        for (int k = 0; k < 50; k++)
        {
            const uint32_t ms = rnd(400000);
            const int a = lyrics_find(&l, ms), b = sync_at(s, ms);
            OK((a < 0) == (b < 0));
            if (a >= 0) OK(l.lines[a].ms == s->line[b].ms);
        }
        lyrics_free(&l);
    }
    free(m.p);
}

static void files(void)
{
    static const char lrc[] =
        "[ti:여름 끝의 버스]\n[ar:오후네시]\n[by:someone]\n[re:x]\n[00:04.10]첫 줄\n[00:12.00]\n[00:15.255] 셋째 [후렴]\n그냥 글\n[01:02.03]끝\n";
    becomes(lrc, NULL, lrc);
    // Tags that are missing come from the song; those there stay as they are.
    const sync_song_t song = {"다른 제목", "다른 가수", "막차 시간표", 200};
    becomes(lrc, &song, "[al:막차 시간표]\n[ti:여름 끝의 버스]\n[ar:오후네시]\n[by:someone]\n[re:x]\n[length:03:20]\n[00:04.10]첫 줄\n[00:12.00]\n[00:15.255] 셋째 [후렴]\n그냥 글\n[01:02.03]끝\n");
    // Several times in front, any order, offsets, Windows and old line ends, blanks.
    becomes("\xEF\xBB\xBF[offset:+500]\r\n[00:10.00][00:30.00]후렴\r\n\r\n  [00:20:00] 가 \r\n[00:00.20]나", NULL,
            "[00:00.00]나\n[00:09.50]후렴\n[00:19.50] 가\n[00:29.50]후렴\n");
    becomes("[1:2]a\r[123:00.5]b\r", NULL, "[01:02.00]a\n[123:00.50]b\n");
    // Plain text: brackets are words here.
    becomes("[Chorus: Kim]\n\n  la la  \n[1절]\n[12:77]x\n", NULL, "[Chorus: Kim]\nla la\n[1절]\n[12:77]x\n");
    sync_t s;
    OK(sync_read(&s, "\n \r\n", 4, NULL) == SYNC_EMPTY && !s.line && !s.text);
    OK(sync_read(&s, "[ti:x]\n", 7, NULL) == SYNC_EMPTY);
    OK(sync_read(&s, lrc, strlen(lrc), NULL) == SYNC_OK && s.lrc && s.count == 5 && sync_timed(&s) == 4);
    agree(&s);
    OK(sync_at(&s, 4099) == -1 && sync_at(&s, 4100) == 0 && sync_at(&s, 15254) == 1 && sync_at(&s, 999999) == 4);
    sync_free(&s);
}

static void times(void)
{
    sync_t s;
    static const char text[] = "하나\n둘\n셋\n넷\n";
    OK(sync_read(&s, text, strlen(text), NULL) == SYNC_OK && !s.lrc && s.count == 4 && !sync_timed(&s));
    agree(&s);
    sync_set(&s, 0, 1234);
    OK(s.line[0].ms == 1230 && s.changed);
    sync_set(&s, 0, 1235);
    OK(s.line[0].ms == 1240);
    sync_set(&s, 1, 5000);
    sync_set(&s, 3, 9996);
    OK(s.line[3].ms == 10000 && sync_timed(&s) == 3 && !sync_early_count(&s));
    agree(&s);
    sync_set(&s, 3, 4000);
    OK(sync_early(&s, 3) && !sync_early(&s, 1) && !sync_early(&s, 2) && sync_early_count(&s) == 1);
    agree(&s);
    sync_sort(&s);
    mem_t m = written(&s, NULL);
    OK(!strcmp(m.p, "[00:01.24]하나\n[00:04.00]넷\n[00:05.00]둘\n셋\n"));
    free(m.p);
    sync_shift(&s, -4500);
    OK(s.line[0].ms == 0 && s.line[1].ms == 0 && s.line[2].ms == 500 && s.line[3].ms == SYNC_NONE);
    sync_shift(&s, 100);
    OK(s.line[2].ms == 600);
    OK(sync_edit(&s, 3, "셋이서\n더") && !sync_edit(&s, 4, "x"));
    char out[64];
    sync_show(&s, 3, out, sizeof(out));
    OK(!strcmp(out, "셋이서"));
    sync_show(&s, 3, out, 6);
    OK(!strcmp(out, "셋"));
    sync_clear(&s);
    OK(!sync_timed(&s));
    sync_free(&s);
}

static void word_times(void)
{
    static const char a2[] = "[00:10.00]<00:10.00>여름 <00:10.55>끝의 <00:11.20>버스\n[00:20.00]가[00:20.50]나 <3> [x]\n";
    becomes(a2, NULL, a2);
    sync_t s;
    char out[64];
    OK(sync_read(&s, a2, strlen(a2), NULL) == SYNC_OK && s.words);
    sync_show(&s, 0, out, sizeof(out));
    OK(!strcmp(out, "여름 끝의 버스"));
    sync_show(&s, 1, out, sizeof(out));
    OK(!strcmp(out, "가나 <3> [x]"));
    // The words of a line move with it, there and back.
    sync_set(&s, 0, 12340);
    sync_set(&s, 0, 9900);
    mem_t m = written(&s, NULL);
    OK(!strcmp(m.p, "[00:09.90]<00:09.90>여름 <00:10.45>끝의 <00:11.10>버스\n[00:20.00]가[00:20.50]나 <3> [x]\n"));
    free(m.p);
    sync_set(&s, 0, 10000);
    m = written(&s, NULL);
    OK(!strcmp(m.p, a2));
    free(m.p);
    sync_drop_words(&s);
    m = written(&s, NULL);
    OK(!s.words && !strcmp(m.p, "[00:10.00]여름 끝의 버스\n[00:20.00]가나 <3> [x]\n"));
    free(m.p);
    sync_free(&s);
    // The whole file's offset moves them, too.
    becomes("[offset:-1000]\n[00:10.00]<00:10.00>a <00:10.50>b\n", NULL, "[00:11.00]<00:11.00>a <00:11.50>b\n");
}

static void many(void)
{
    mem_t m = {0};
    char line[64];
    for (int i = 0; i < SYNC_LINES; i++) put(&m, line, sprintf(line, "줄 %d\n", i));
    sync_t s;
    OK(sync_read(&s, m.p, m.n, NULL) == SYNC_OK && s.count == SYNC_LINES);
    for (int i = 0; i < SYNC_LINES; i++) sync_set(&s, i, i * 330);
    agree(&s);
    mem_t w = written(&s, NULL);
    sync_t back;
    OK(sync_read(&back, w.p, w.n, NULL) == SYNC_OK && back.count == SYNC_LINES && sync_timed(&back) == SYNC_LINES);
    for (int i = 0; i < SYNC_LINES; i++) OK(back.line[i].ms == s.line[i].ms);
    sync_free(&back);
    sync_free(&s);
    // One more is refused, not cut.
    put(&m, "x\n", 2);
    OK(sync_read(&s, m.p, m.n, NULL) == SYNC_MANY && !s.line);
    free(w.p);
    free(m.p);
}

static void any_order(void)
{
    for (int round = 0; round < 300; round++)
    {
        mem_t m = {0};
        char line[96];
        const int n = 1 + rnd(40);
        for (int i = 0; i < n; i++)
        {
            int k = 0;
            for (int j = rnd(3); j > 0; j--) k += sprintf(line + k, "[%02u:%02u.%02u]", rnd(6), rnd(60), rnd(100));
            k += sprintf(line + k, "줄 %d\n", i);
            put(&m, line, k);
        }
        sync_t s;
        OK(sync_read(&s, m.p, m.n, NULL) == SYNC_OK);
        OK(!sync_early_count(&s));
        agree(&s);
        for (int k = 0; k < 20; k++)
        {
            const int i = rnd(s.count);
            if (rnd(4)) sync_set(&s, i, rnd(400000));
            else if (rnd(2)) sync_set(&s, i, SYNC_NONE);
            else sync_shift(&s, (int)rnd(4000) - 2000);
        }
        agree(&s);
        const int timed = sync_timed(&s);
        sync_sort(&s);
        OK(!sync_early_count(&s) && sync_timed(&s) == timed);
        agree(&s);
        sync_free(&s);
        free(m.p);
    }
}

static void damage(void)
{
    static const char seedling[] = "[ti:x]\n[offset:250]\n[00:10.00][00:12.5]<00:10.00>여름 <00:10.55>끝\n[00:20.00]b\n글\n";
    char copy[sizeof(seedling)];
    unsigned read = 0;
    for (int i = 0; i < 60000; i++)
    {
        size_t n = i % 4 ? sizeof(seedling) - 1 : rnd(sizeof(seedling));
        memcpy(copy, seedling, sizeof(copy));
        for (int k = rnd(5); k >= 0 && n; k--) copy[rnd(n)] = rnd(3) ? "[]<>:.0159\n\r "[rnd(13)] : 1 + rnd(255);
        char *exact = malloc(n ? n : 1);
        memcpy(exact, copy, n);
        sync_t s;
        if (sync_read(&s, exact, n, NULL) == SYNC_OK)
        {
            read++;
            char out[24];
            for (int k = 0; k < s.count; k++) sync_show(&s, k, out, sizeof(out));
            sync_set(&s, rnd(s.count), rnd(100000));
            sync_sort(&s);
            mem_t a = written(&s, NULL);
            sync_t u;
            OK(sync_read(&u, a.p, a.n, NULL) == SYNC_OK);
            // A stray sign can turn a line into a tag once a time is there; the count of times stays.
            OK(sync_timed(&u) >= sync_timed(&s));
            sync_free(&u);
            free(a.p);
            sync_drop_words(&s);
        }
        sync_free(&s);
        free(exact);
    }
    OK(read > 30000);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    files();
    times();
    word_times();
    many();
    any_order();
    damage();
    printf("sync: %u checks passed\n", checks);
}
