// The files the console shares with the PC (heard.h): the same cases as
// tools/desktop-tests/sync, damaged text, and the power cut at every step.
//   test_heard CASES        checks everything (in an empty working directory)
//   test_heard make OUT N   random months and what this side makes of them
#define _GNU_SOURCE
#include "../../arm9/source/heard.h"
#include "../../arm9/source/storage.h"
#include "../../studio.twl/notes.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// As in test_notes.c: at the chosen change of the card the power goes.
static jmp_buf power;
static int steps, cut = -1, open_fd = -1;
static bool dead(void)
{
    if (cut < 0 || steps++ != cut) return false;
    cut = -1;
    return true;
}
static void off(void)
{
    if (open_fd >= 0) close(open_fd);
    open_fd = -1;
    longjmp(power, 1);
}
int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
    va_list a;
    va_start(a, flags);
    int mode = flags & O_CREAT ? va_arg(a, int) : 0;
    va_end(a);
    if (flags & O_CREAT) { if (dead()) off(); open_fd = __real_open(path, flags, mode); return open_fd; }
    return __real_open(path, flags, mode);
}
ssize_t __real_write(int fd, const void *p, size_t n);
ssize_t __wrap_write(int fd, const void *p, size_t n)
{
    if (dead()) { assert(__real_write(fd, p, n / 2) >= 0); off(); }
    return __real_write(fd, p, n);
}
int __real_rename(const char *a, const char *b);
int __wrap_rename(const char *a, const char *b)
{
    struct stat st;
    if (!stat(b, &st)) { errno = EEXIST; return -1; }
    if (dead()) off();
    return __real_rename(a, b);
}
int __real_unlink(const char *p);
int __wrap_unlink(const char *p)
{
    struct stat st;
    if (stat(p, &st)) { errno = ENOENT; return -1; }
    if (dead()) off();
    return __real_unlink(p);
}
int __real_close(int fd);
int __wrap_close(int fd) { if (fd == open_fd) open_fd = -1; return __real_close(fd); }

static heard_month_t A, B;
static char out[HEARD_BYTES + 1], text2[HEARD_BYTES + 1];

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "%s\n", path); abort(); }
    char *p = malloc(1 << 20);
    *n = fread(p, 1, (1 << 20) - 1, f);
    p[*n] = 0;
    fclose(f);
    return p;
}

static void put(const char *path, const void *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(p, 1, n, f) == n && !fclose(f));
}

static void same(const char *what, const char *got, size_t n, const char *want, size_t w)
{
    if (n == w && !memcmp(got, want, n)) return;
    fprintf(stderr, "%s\n--- got\n%.*s\n--- want\n%.*s\n", what, (int)n, got, (int)w, want);
    abort();
}

static void header(const char *text, heard_month_t *m)
{
    int y, mo;
    assert(sscanf(text, "#heard 1 %d-%d", &y, &mo) == 2);
    heard_clear(m, y, mo);
}

// "count last days title" of the first five
static size_t tops(const heard_month_t *m, char *to, size_t size)
{
    heard_top_t t[5];
    int k = heard_top(m, t, 5, NULL);
    size_t n = 0;
    for (int i = 0; i < k; i++)
        n += snprintf(to + n, size - n, "%u %u %08x %s | %s\n", t[i].count, t[i].last, t[i].days,
                      heard_str(m, m->row[t[i].row].path), heard_str(m, m->row[t[i].row].title));
    return n;
}

static void cases(const char *dir)
{
    int merges = 0, resumes = 0, ears = 0;
    for (int i = 1;; i++, merges++)
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/merge-%02d-a.txt", dir, i);
        if (access(path, F_OK)) break;
        size_t a, b, w, t;
        char *ta = slurp(path, &a);
        snprintf(path, sizeof(path), "%s/merge-%02d-b.txt", dir, i);
        char *tb = slurp(path, &b);
        snprintf(path, sizeof(path), "%s/merge-%02d-want.txt", dir, i);
        char *tw = slurp(path, &w);
        snprintf(path, sizeof(path), "%s/merge-%02d-top.txt", dir, i);
        char *tt = slurp(path, &t);
        header(ta, &A);
        assert(heard_merge(&A, ta, a, NULL) && heard_merge(&A, tb, b, NULL));
        same(path, out, heard_text(&A, out, NULL), tw, w);
        // What came out once more, and both again: nothing changes. Of a full
        // month the rows without room come and go again.
        A.changed = false;
        int kept = A.count;
        assert(heard_merge(&A, tw, w, NULL) && !A.changed);
        assert(heard_merge(&A, tb, b, NULL) && heard_merge(&A, ta, a, NULL) && A.changed == (A.count > kept));
        same(path, out, heard_text(&A, out, NULL), tw, w);
        char list[4000];
        same(path, list, tops(&A, list, sizeof(list)), tt, t);
        // The other way round every song has the same numbers.
        header(ta, &B);
        assert(heard_merge(&B, tb, b, NULL) && heard_merge(&B, ta, a, NULL));
        char back[4000];
        size_t n = tops(&B, back, sizeof(back));
        assert(n == t || strchr(tt, '='));
        free(ta); free(tb); free(tw); free(tt);
    }
    for (int i = 1;; i++, resumes++)
    {
        char path[512], made[RESUME_BYTES];
        snprintf(path, sizeof(path), "%s/resume-%02d.txt", dir, i);
        if (access(path, F_OK)) break;
        size_t n, w;
        char *t = slurp(path, &n);
        snprintf(path, sizeof(path), "%s/resume-%02d-want.txt", dir, i);
        char *want = slurp(path, &w);
        resume_t r;
        if (!resume_parse(t, n, &r)) same(path, "refused\n", 8, want, w);
        else same(path, made, resume_text(&r, made), want, w);
        free(t); free(want);
    }
    // One line a second: song position length [counted]
    char path[512];
    snprintf(path, sizeof(path), "%s/listen.txt", dir);
    FILE *f = fopen(path, "r");
    assert(f);
    char line[128];
    heard_ear_t ear = {0};
    while (fgets(line, sizeof(line), f))
    {
        unsigned song, from, to, len, count;
        if (sscanf(line, "%u %u %u %u %u", &song, &from, &to, &len, &count) != 5) continue;
        unsigned got = 0;
        for (unsigned s = from; s < to; s++) got += heard_listen(&ear, song, s * 1000, len * 1000, 1000);
        if (got != count) { fprintf(stderr, "listen: %s got %u\n", line, got); abort(); }
        ears++;
    }
    fclose(f);
    assert(merges >= 11 && resumes >= 5 && ears >= 8);
    printf("cases: %d merges, %d positions, %d stretches of listening\n", merges, resumes, ears);
}

static int rnd(int n) { return rand() % n; }
static const char *const paths[] = {"Music/여름의 주파수.flac", "Music/a.mp3", "music/A.MP3", "Music/Album/01 One.mp3", "Music/live.flac", "", "Music/b.mp3"};
static const char *const titles[] = {"여름의 주파수", "Paper Boats", "paper boats", "Track 01", "", "바다까지 걸어서", "아주아주아주아주아주아주아주아주아주아주아주아주아주아주아주아주 긴 제목"};
static const char *const artists[] = {"오후네시", "The Low Tide", "", "THE LOW TIDE"};

static size_t month(char *t, int rows)
{
    size_t n = sprintf(t, "#heard 1 2026-12\n");
    while (rows--)
    {
        if (!rnd(20)) { n += sprintf(t + n, "gone\t%08x%s\n", ((unsigned[]){0x00000a07, 0x7c000001, 0x00000001, 0xfffffff0})[rnd(4)] + rnd(2), rnd(4) ? "" : "\tmore"); continue; }
        if (!rnd(12)) { n += sprintf(t + n, "%s\n", ((const char *[]){"", "junk", "1\t2\t3", "zz345678\t1\t00000001\t1\t1\t0\ta\tb\tc", "9f3a11c2\t0\t00000001\t1\t1\t0\ta\tb\tc", "9f3a11c2\t70000\t00000001\t1\t1\t0\ta\tb\tc", "9f3a11c2\t1\t00000001\t4294967296\t1\t0\ta\tb\tc", "9f3a11c2\t1\t00000001\t1\t1\t0\ta\xff\tb\tc", "9f3a11c2\t1\t00000001\t1\t1\t0\t\t\tc"})[rnd(9)]); continue; }
        n += sprintf(t + n, rnd(9) ? "%08x\t%d\t%08x\t%d\t%d\t%d\t%s\t%s\t%s\n" : "%08X\t%d\t%08x\t%d\t%d\t%d\t%s\t%s\x07\t%s\tmore\n",
                     ((unsigned[]){0x9f3a11c2, 0x00000a07, 0x7c000001})[rnd(3)], 1 + rnd(30), (unsigned)rand(),
                     14180000 + rnd(3000), rnd(5) ? 200 + rnd(4) : 0, rnd(6) ? 0 : 4500 * rnd(3), paths[rnd(7)], titles[rnd(7)], artists[rnd(4)]);
    }
    if (!rnd(3)) n--;       // without the last line end
    return n;
}

static void make(const char *dir, int count)
{
    static char a[200000], b[200000];
    char path[512], list[4000];
    for (int i = 0; i < count; i++)
    {
        srand(i + 1);
        // Some with more than fits: long lines, or many of several sides.
        bool big = i % 25 == 24, many = i % 25 == 12;
        size_t n = month(a, rnd(14)), k = month(b, rnd(14));
        if (big)
            for (int j = 0; j < 260; j++)
                k += sprintf(b + k, "%s9f3a11c2\t%d\t00000400\t%d\t%d\t0\tMusic/%0200d.mp3\tSong %d\tSomebody\n", b[k - 1] == '\n' ? "" : "\n",
                             1 + rnd(4), 14180000 + rnd(3000), 100 + j, j, j);
        if (many)
            for (int j = 0; j < 900; j++)
            {
                char *t = j < 450 ? a : b;
                size_t *at = j < 450 ? &n : &k;
                *at += sprintf(t + *at, "%s%08x\t%d\t00000400\t%d\t%d\t0\tMusic/%d.mp3\tSong %d\tSomebody\n", t[*at - 1] == '\n' ? "" : "\n",
                               ((unsigned[]){0x9f3a11c2, 0x00000a07, 0x7c000001})[rnd(1 + i / 25 % 3)], 1 + rnd(4), 14180000 + rnd(50), 100 + j, rnd(800), j);
            }
        snprintf(path, sizeof(path), "%s/%04d-a", dir, i); put(path, a, n);
        snprintf(path, sizeof(path), "%s/%04d-b", dir, i); put(path, b, k);
        heard_clear(&A, 2026, 12);
        assert(heard_merge(&A, a, n, NULL) && heard_merge(&A, b, k, NULL) && !A.full);
        size_t t = tops(&A, list, sizeof(list));
        n = heard_text(&A, out, NULL);
        assert(n <= HEARD_BYTES);
        snprintf(path, sizeof(path), "%s/%04d-want", dir, i); put(path, out, n);
        snprintf(path, sizeof(path), "%s/%04d-top", dir, i); put(path, list, t);
    }
    printf("made %d\n", count);
}

static void noise(void)
{
    static char t[200000];
    for (int i = 0; i < 20000; i++)
    {
        srand(i);
        size_t n = month(t, rnd(6));
        for (int k = rnd(9); k--;) t[rnd(n)] = rand();
        // In a block of its own size, for the address checks.
        char *p = malloc(n);
        memcpy(p, t, n);
        heard_clear(&A, 2026, 12);
        heard_merge(&A, p, n, NULL);
        size_t k = heard_text(&A, out, NULL);
        heard_clear(&B, 2026, 12);
        assert(heard_merge(&B, out, k, NULL) && heard_text(&B, text2, NULL) == k && !memcmp(out, text2, k));
        resume_t r;
        resume_parse(p, n, &r);
        free(p);
    }
    puts("noise: 20000 damaged files read, what is written reads back the same");
}

static void power_cuts(void)
{
    const char *root = "";
    mkdir("_dsimusic", 0777);
    const uint32_t now = notes_minutes(2026, 12, 23, 21, 14);
    heard_song_t s = {.path = "Music/a.mp3", .title = "Paper Boats", .artist = "The Low Tide", .len = 210};
    int tested = 0;
    for (int which = 0; which < 3; which++)
        for (volatile int at = 0;; at++)
        {
            // One complete state on the card, then a second one over it.
            resume_t r = {.song = "Music/a.mp3", .title = "Paper Boats", .at = 1000, .when = now}, q = r;
            heard_switch_t w = {.me = 0x9f3a11c2}, v;
            heard_clear(&A, 2026, 12);
            heard_add(&A, w.me, &s, now);
            assert(resume_save(root, &r) && heard_save(root, &A, NULL) && heard_switch_save(root, &w));
            q.at = 2000;
            v = w; v.on = true;
            heard_add(&A, w.me, &s, now + 1);
            cut = at; steps = 0;
            volatile bool done = false;
            if (!setjmp(power))
            {
                assert(which == 0 ? resume_save(root, &q) : which == 1 ? heard_save(root, &A, NULL) : heard_switch_save(root, &v));
                done = true;
            }
            cut = -1;
            assert(resume_load(root, &r) && (r.at == 1000 || (which == 0 && r.at == 2000)));
            assert(heard_load(root, &B, 2026, 12, NULL) == HEARD_OK && B.count == 1 &&
                   (B.row[0].count == 1 || (which == 1 && B.row[0].count == 2)));
            assert(heard_switch_load(root, &w) && w.me == 0x9f3a11c2);
            if (done)
            {
                assert(which != 0 || r.at == 2000);
                assert(which != 1 || B.row[0].count == 2);
                assert(which != 2 || w.on);
                break;
            }
            tested++;
        }
    assert(tested >= 12);
    // A later version is not ours to change.
    assert(store_save("_dsimusic/heard/2026-11.dat", "#heard 2 2026-11\nnew\n", 21));
    assert(heard_load(root, &B, 2026, 11, NULL) == HEARD_FOREIGN && heard_load(root, &B, 2026, 10, NULL) == HEARD_NONE);
    printf("power cut at each of %d steps: the old or the new file, always complete\n", tested);
}

// A side deletes its history: its rows go here at once, and from a file that
// was written before with the next merge. What the others counted stays.
static void deleting(void)
{
    const uint32_t now = notes_minutes(2026, 12, 23, 21, 14);
    heard_song_t s = {.path = "Music/a.mp3", .title = "Paper Boats", .artist = "The Low Tide", .len = 210};
    heard_clear(&A, 2026, 12);
    for (int i = 0; i < 9; i++) heard_add(&A, i % 3 + 5, &s, now + i);
    size_t before = heard_text(&A, text2, NULL);
    heard_clear(&B, 2026, 12);
    assert(heard_merge(&B, text2, before, NULL) && B.count == 3);
    B.changed = false;
    heard_forget(&B, 6);
    assert(B.changed && B.count == 2 && B.row[0].me == 5 && B.row[1].me == 7 && heard_gone(&B, 6) && !heard_gone(&B, 5));
    // The old file does not bring them back, and the mark takes them there.
    B.changed = false;
    assert(heard_merge(&B, text2, before, NULL) && !B.changed && B.count == 2);
    size_t n = heard_text(&B, out, NULL);
    A.changed = false;
    assert(heard_merge(&A, out, n, NULL) && A.changed && A.count == 2 && heard_text(&A, text2, NULL) == n && !memcmp(out, text2, n));
    // Nothing counts under the old name. Under a new one it does.
    A.changed = false;
    heard_add(&A, 6, &s, now);
    heard_forget(&A, 6);
    heard_forget(&A, 0);
    assert(!A.changed && A.count == 2);
    heard_add(&A, 8, &s, now);
    assert(A.count == 3 && A.row[2].count == 1);
    // A month without rows keeps the mark, and a full file has room for it.
    heard_clear(&B, 2026, 12);
    heard_forget(&B, 6);
    assert(heard_text(&B, out, NULL) == 31 && !strcmp(out, "#heard 1 2026-12\ngone\t00000006\n"));
    static char name[200];
    s = (heard_song_t){.path = name, .title = "", .artist = "", .len = 100};
    for (int i = 0; i < 600; i++) { sprintf(name, "Music/%0150d.mp3", i); heard_add(&B, 5, &s, now + i); }
    for (int i = 0; i < 300; i++) heard_forget(&B, 1000 - i);
    n = heard_text(&B, out, NULL);
    assert(B.gones == HEARD_GONE && B.gone[0] == 6 && B.gone[1] == 701 && B.gone[199] == 899 && n <= HEARD_BYTES && n > HEARD_BYTES - 300);
    heard_clear(&A, 2026, 12);
    assert(heard_merge(&A, out, n, NULL) && heard_text(&A, text2, NULL) == n && !memcmp(out, text2, n));
    puts("deleting: the rows of one side go, from an older file as well, and stay away");
}

// A month with no more room, all of it heard twice or more.
static void full(void)
{
    static char name[32];
    const uint32_t now = notes_minutes(2026, 12, 1, 8, 0);
    heard_song_t s = {.path = name, .title = "", .artist = "", .len = 100}, new = {.path = "Music/new.mp3", .title = "New", .artist = "", .len = 90};
    heard_clear(&A, 2026, 12);
    for (int i = 0; i < 1000; i++) { sprintf(name, "Music/%d.mp3", i % 500); heard_add(&A, 5, &s, now + i); }
    // As the player does it: read, one more, written. On 20 days a new song and one of the others.
    size_t n = heard_text(&A, out, NULL);
    for (int day = 0; day < 20; day++)
    {
        heard_clear(&B, 2026, 12);
        assert(heard_merge(&B, out, n, NULL));
        heard_add(&B, 5, &new, now + 1000 + 1440 * day);
        sprintf(name, "Music/%d.mp3", 40 + day);
        heard_add(&B, 5, &s, now + 1100 + 1440 * day);
        n = heard_text(&B, out, NULL);
    }
    heard_top_t top;
    assert(B.count == HEARD_ROWS && heard_top(&B, &top, 1, NULL) == 1 && top.count == 20 && top.days == 0xfffff << 1);
    assert(!strcmp(heard_str(&B, B.row[top.row].path), new.path));
    // 200 new ones of another side: they come in, and both have their share whichever comes first.
    for (int side = 0; side < 2; side++)
    {
        heard_clear(&A, 2026, 12);
        for (int i = 0; i < 300; i++) { sprintf(name, "pc/%d.mp3", i); heard_add(&A, side ? 4 : 6, &s, now + i); }
        size_t k = heard_text(&A, text2, NULL);
        heard_clear(&A, 2026, 12);
        assert(heard_merge(&A, side ? out : text2, side ? n : k, NULL) && heard_merge(&A, side ? text2 : out, side ? k : n, NULL));
        heard_text(&A, text2, NULL);
        int ours = 0;
        for (int i = 0; i < A.count; i++) ours += A.row[i].me == 5;
        assert(A.count == HEARD_ROWS && ours == 250 && heard_top(&A, &top, 1, NULL) == 1 && top.count == 20);
    }
    puts("full: a new song is counted on every day, two sides have half of it each");
}

static void adding(void)
{
    const uint32_t now = notes_minutes(2026, 12, 23, 21, 14);
    heard_song_t s = {.path = "Music/a.mp3", .title = "Paper\tBoats\n", .artist = "The Low Tide", .len = 210};
    heard_clear(&A, 2026, 12);
    for (int i = 0; i < 3; i++) heard_add(&A, 5, &s, now + 1440 * i);
    assert(A.count == 1 && A.row[0].count == 3 && A.row[0].days == 7u << 22 && !strcmp(heard_str(&A, A.row[0].title), "Paper Boats "));
    s.path = "Music/moved/a.mp3";
    heard_add(&A, 5, &s, now + 9000);
    assert(A.count == 1 && A.row[0].count == 4 && !strcmp(heard_str(&A, A.row[0].path), s.path));
    // Parts of one file are songs of their own.
    s.title = "Second"; s.cue = 4500;
    heard_add(&A, 5, &s, now);
    assert(A.count == 2);
    // Far more songs than there is room for: the one heard most and the last ones stay.
    static char name[32];
    s = (heard_song_t){.path = name, .title = "", .artist = "", .len = 100};
    for (int i = 0; i < 2000; i++) { sprintf(name, "Music/%d.mp3", i); heard_add(&A, 5, &s, now + i); }
    size_t n = heard_text(&A, out, NULL);
    assert(n <= HEARD_BYTES && A.count == HEARD_ROWS && A.row[0].count == 4);
    assert(!strcmp(heard_str(&A, A.row[A.count - 1].path), "Music/1999.mp3"));
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "make")) { make(argv[2], atoi(argv[3])); return 0; }
    assert(argc == 2);
    cases(argv[1]);
    adding();
    full();
    deleting();
    noise();
    power_cuts();
    return 0;
}
