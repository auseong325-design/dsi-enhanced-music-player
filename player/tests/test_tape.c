// Mixtapes: the file goes round unchanged, the player's own list reader sees
// the same songs, sides and sums, edits, hand-written and damaged files.
#include "playlist.h"
#include "studio/tape_list.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char DIR[] = "sd:/Drawer/Mixtapes/";
static unsigned seed = 7, checks;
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
static mem_t written(const tape_t *t) { mem_t m = {0}; assert(tape_write(t, put, &m)); return m; }

static void same(const char *in, const char *want)
{
    tape_t t;
    OK(tape_read(&t, in, strlen(in), NULL));
    OK(!t.changed);
    mem_t m = written(&t);
    if (strcmp(m.p, want)) { printf("want\n%s\ngot\n%s\n", want, m.p); abort(); }
    checks++;
    free(m.p);
    tape_free(&t);
}

// What the player makes of the file.
static music_queue_t player(const tape_t *t)
{
    mem_t m = written(t);
    music_queue_t q = {0};
    assert(playlist_parse(DIR, m.p, m.n, 1, &q));
    free(m.p);
    return q;
}
static void agree(const tape_t *t)
{
    if (!t->count) return;      // the player refuses an empty list
    music_queue_t q = player(t);
    OK(q.count == t->count);
    for (int i = 0; i < t->count; i++)
    {
        song_t s, mine;
        char path[512], full[512], album[TAPE_TITLE];
        song_at(&q, i, &s, path);
        OK(tape_full(DIR, tape_str(t, t->song[i].path), full));
        OK(!strcmp(full, path));
        tape_clip(t, i, &mine, album);
        OK(!strcmp(mine.title, s.title ? s.title : ""));
        OK(!strcmp(mine.artist, s.artist ? s.artist : ""));
        OK(!strcmp(mine.album, s.album ? s.album : ""));
        OK(mine.first == s.first && mine.end == s.end && mine.track == s.track);
    }
    free(q.slots);
}

static void by_hand(void)
{
    static const char full[] =
        "#EXTM3U\n#PLAYLIST:여름밤 산책\n#DSI-TAPE:kind=C90,side=B,color=2,shelf=3,date='07. 8, 비 오는 날\n#EXTENC:UTF-8\n\n"
        "#EXTINF:292 group=\"a\",여름 끝의 버스\n#EXTART:서랍 밴드\n#EXTVLCOPT:x=1\n../../Music/01 여름.mp3\n"
        "#EXTINF:-1,Paper, Boats\n#DSI-CUE:1500,3000\n#DSI-TRACK:4\nfat:/Music/album.flac\n"
        "#DSI-SIDE:B\n#EXTINF:180,둘째\n# 여기부터 밤\n/Music/03.ogg\nplain.mp3\n#끝\n";
    same(full, full);
    tape_t t;
    OK(tape_read(&t, full, strlen(full), NULL));
    OK(t.kind == TAPE_C90 && t.side == 1 && t.color == 2 && t.count == 4 && t.split == 2);
    OK(!strcmp(t.title, "여름밤 산책") && !strcmp(t.date, "'07. 8, 비 오는 날") && !strcmp(t.more, "shelf=3,"));
    int unknown;
    OK(tape_time(&t, 0, &unknown) == 292 && unknown == 1);
    OK(tape_time(&t, 1, &unknown) == 180 && unknown == 1);
    agree(&t);
    // A moved song takes its lines along, the end stays the end.
    OK(tape_other_side(&t, 0) == 3);
    OK(t.split == 1 && t.count == 4);
    mem_t m = written(&t);
    OK(strstr(m.p, "plain.mp3\n#EXTINF:292 group=\"a\",여름 끝의 버스\n#EXTART:서랍 밴드\n#EXTVLCOPT:x=1\n../../Music/01 여름.mp3\n#끝\n"));
    free(m.p);
    agree(&t);
    tape_free(&t);

    // Windows line ends and the mark in front stay.
    same("\xEF\xBB\xBF#EXTM3U\r\n#DSI-TAPE:kind=C60,side=A,color=0\r\na.mp3\r\n", "\xEF\xBB\xBF#EXTM3U\r\n#DSI-TAPE:kind=C60,side=A,color=0\r\na.mp3\r\n");
    // No end of line, blanks, odd numbers, no header at all.
    same("  a.mp3  \n#EXTINF: x\n#EXTINF:99.6,b\nb.mp3", "#EXTM3U\n#DSI-TAPE:kind=C60,side=A,color=0\na.mp3\n#EXTINF:100,b\nb.mp3\n");
    same("#DSI-TAPE:kind=C60,side=A,color=9,kind=zzz\n", "#EXTM3U\n#DSI-TAPE:kind=C60,side=A,color=0\n");
    same("", "#EXTM3U\n#DSI-TAPE:kind=C60,side=A,color=0\n");
    // A disc has one side, whatever the file says.
    static const char disc[] = "#DSI-TAPE:kind=CD80,side=B\na\n#DSI-SIDE:B\nb\n";
    OK(tape_read(&t, disc, strlen(disc), NULL));
    OK(t.kind == TAPE_CD && t.side == 0 && t.split == 2);
    tape_free(&t);
    OK(!tape_read(&t, "a\xff.mp3\n", 7, NULL) && !t.song && !t.text);

    // The label from the first bytes, cut inside a line.
    for (size_t n = 0; n <= strlen(full); n++)
    {
        tape_peek(&t, full, n);
        OK(!t.song && !t.text);
        if (n > 110) OK(t.kind == TAPE_C90 && !strcmp(t.title, "여름밤 산책"));
    }
}

static void sums(void)
{
    char list[8192] = "#EXTM3U\n";
    for (int i = 0; i < 20; i++) sprintf(list + strlen(list), "#EXTINF:%d,s%d\ns%d.mp3\n", 200 + i, i, i);
    tape_t t;
    OK(tape_read(&t, list, strlen(list), NULL));
    OK(t.kind == TAPE_C90 && !t.changed);           // 4190 s do not fit on 60 minutes
    OK(tape_time(&t, 0, NULL) <= 2700 && tape_time(&t, 0, NULL) + t.song[t.split].sec > 2700);
    OK(tape_time(&t, 0, NULL) + tape_time(&t, 1, NULL) == 4190);
    uint32_t left = 2700 - tape_time(&t, 0, NULL);
    OK(tape_fits(&t, 0, left) && !tape_fits(&t, 0, left + 1));
    tape_set_kind(&t, TAPE_CD);
    OK(t.split == 20 && tape_from(&t, 1) == tape_to(&t, 1) && tape_other_side(&t, 3) == 3);
    tape_set_kind(&t, TAPE_C60);
    OK(tape_time(&t, 0, NULL) <= 1800 && t.split == 8);
    // Over the end: nothing fits.
    OK(tape_time(&t, 1, NULL) > 1800 && !tape_fits(&t, 1, 1));
    agree(&t);
    tape_free(&t);

    tape_new(&t, TAPE_C60);
    song_t s = {.title = "두 줄\n제목", .artist = "가수", .album = "음반", .track = 3};
    OK(tape_add(&t, 1, "b.mp3", &s, 100) == 0 && t.split == 0);
    OK(tape_add(&t, 0, "a.mp3", NULL, 0) == 0 && t.split == 1);
    s.first = 75; s.end = 0;
    OK(tape_add(&t, 0, "../../x.flac", &s, 61) == 1 && t.split == 2);
    OK(!strcmp(tape_str(&t, t.song[1].title), "두 줄 제목"));
    agree(&t);
    tape_move(&t, 0, 2);                            // not over the edge
    OK(!strcmp(tape_str(&t, t.song[0].path), "a.mp3"));
    tape_set_length(&t, 0, 65);
    OK(tape_time(&t, 0, NULL) == 126);
    mem_t m = written(&t);
    tape_t back;
    OK(tape_read(&back, m.p, m.n, NULL));
    mem_t again = written(&back);
    OK(!strcmp(m.p, again.p));
    free(m.p);
    free(again.p);
    tape_free(&back);
    while (t.count) tape_remove(&t, t.count / 2);
    OK(!t.split);
    tape_free(&t);

    // A title of the full length is cut between letters.
    char longer[400] = "#PLAYLIST:";
    for (int i = 0; i < 100; i++) strcat(longer, "가");
    OK(tape_read(&t, longer, strlen(longer), NULL) && strlen(t.title) == 93);
    tape_free(&t);
}

static void paths(void)
{
    char out[512], back[512];
    static const char *const full[] = {"sd:/Music/a.mp3", "sd:/a.mp3", "sd:/Drawer/x.ogg", "sd:/Drawer/Mixtapes/n.wav", "fat:/Music/한글 곡.mp3",
                                       "sd:/Drawer/Mix/a.nsf*3", "sd:/DrawerX/y.mp3"};
    static const char *const want[] = {"../../Music/a.mp3", "../../a.mp3", "../x.ogg", "n.wav", "fat:/Music/한글 곡.mp3", "../Mix/a.nsf*3", "../../DrawerX/y.mp3"};
    for (int i = 0; i < 7; i++)
    {
        OK(tape_relative(DIR, full[i], out));
        OK(!strcmp(out, want[i]));
        OK(tape_full(DIR, out, back) && !strcmp(back, full[i]));
    }
    char deep[600] = "sd:/";
    memset(deep + 4, 'x', 590);
    OK(!tape_relative(DIR, deep, out));
    OK(!tape_full(DIR, "", out) && !tape_full(DIR, "# x", out));
    OK(tape_relative("sd:/", "sd:/Music/a.mp3", out) && !strcmp(out, "Music/a.mp3"));
}

// Any edits in any order, and the file always says the same.
static void shuffle(void)
{
    tape_t t;
    tape_new(&t, TAPE_C60);
    for (int step = 0; step < 6000; step++)
    {
        const int n = t.count;
        switch (rnd(8))
        {
        case 0: case 1: case 2:
        {
            char path[40], title[40];
            sprintf(path, "../../Music/%u 곡.mp3", rnd(1000));
            sprintf(title, "곡 %u", rnd(1000));
            song_t s = {.title = rnd(4) ? title : NULL, .artist = rnd(2) ? "가수" : NULL, .track = rnd(9)};
            if (n < 300) OK(tape_add(&t, t.kind == TAPE_CD ? 0 : rnd(2), path, &s, rnd(400)) >= 0);
            break;
        }
        case 3: tape_remove(&t, rnd(n + 2) - 1); break;
        case 4: if (n) tape_move(&t, rnd(n), rnd(n)); break;
        case 5: if (n) tape_other_side(&t, rnd(n)); break;
        case 6: if (!rnd(20)) tape_set_kind(&t, rnd(TAPE_KINDS)); break;
        case 7: if (n) tape_set_length(&t, rnd(n), rnd(400)); break;
        }
        assert(t.split >= 0 && t.split <= t.count && (t.kind != TAPE_CD || t.split == t.count));
        if (step % 50) continue;
        mem_t m = written(&t);
        tape_t back;
        OK(tape_read(&back, m.p, m.n, NULL));
        OK(back.count == t.count && back.split == t.split && back.kind == t.kind);
        OK(tape_time(&back, 0, NULL) == tape_time(&t, 0, NULL) && tape_time(&back, 1, NULL) == tape_time(&t, 1, NULL));
        mem_t again = written(&back);
        OK(!strcmp(m.p, again.p));
        agree(&back);
        free(m.p);
        free(again.p);
        tape_free(&back);
    }
    tape_free(&t);
}

static void damage(void)
{
    static const char seedling[] = "#EXTM3U\n#PLAYLIST:밤\n#DSI-TAPE:kind=C90,side=B,color=1,date=x\n#EXTINF:10,a\n#EXTART:b\n#EXTALB:c\n#DSI-CUE:1,2\na.mp3\n"
                                   "#DSI-SIDE:B\n#EXTALB:c\n#EXTINF:20,b\n#EXTART:z\n#x\nb.mp3\n#end\n";
    char copy[sizeof(seedling)];
    unsigned read = 0;
    for (int i = 0; i < 40000; i++)
    {
        size_t n = i % 4 ? sizeof(seedling) - 1 : rnd(sizeof(seedling));
        memcpy(copy, seedling, sizeof(copy));
        for (int k = rnd(5); k >= 0 && n; k--) copy[rnd(n)] = rnd(3) ? "#\n\r:,=-9 "[rnd(9)] : rnd(256);
        char *exact = malloc(n ? n : 1);
        memcpy(exact, copy, n);
        tape_t t;
        if (tape_read(&t, exact, n, NULL))
        {
            read++;
            mem_t a = written(&t);
            tape_t u;
            OK(tape_read(&u, a.p, a.n, NULL));
            mem_t b = written(&u);
            if (strcmp(a.p, b.p)) { printf("from\n%.*s\nfirst\n%s\nthen\n%s\n", (int)n, exact, a.p, b.p); abort(); }
            free(a.p);
            free(b.p);
            tape_free(&u);
        }
        tape_free(&t);
        tape_peek(&t, exact, n);
        free(exact);
    }
    OK(read > 20000);
}

static void many(void)
{
    mem_t m = {0};
    char line[80];
    for (int i = 0; i < 20000; i++) put(&m, line, sprintf(line, "#EXTINF:%d,s\n%d.mp3\n", i % 300, i));
    tape_t t;
    OK(tape_read(&t, m.p, m.n, NULL) && t.count == 20000);
    agree(&t);
    tape_free(&t);
    m.n = 0;
    while (m.n <= TAPE_BYTES) put(&m, "a.mp3\n", 6);
    OK(!tape_read(&t, m.p, m.n, NULL));
    m.n = 0;
    for (int i = 0; i <= TAPE_SONGS; i++) put(&m, "a\n", 2);
    OK(!tape_read(&t, m.p, m.n, NULL));
    OK(tape_read(&t, m.p, m.n - 2, NULL) && t.count == TAPE_SONGS && tape_add(&t, 0, "b", NULL, 1) < 0);
    tape_free(&t);
    free(m.p);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    by_hand();
    sums();
    paths();
    shuffle();
    damage();
    many();
    printf("tape: %u checks passed\n", checks);
}
