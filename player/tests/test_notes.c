// The drawer's files: replacing a file with the power cut at every step, the
// list against month.ini, pins, moved songs and the trash.
#define _GNU_SOURCE
#include "../studio.twl/notes.h"
#include "storage.h"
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

// Every call that changes the card is counted. At the chosen one the power
// goes: a write stops halfway, anything else does not happen.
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
    // FatFs does not replace an existing name.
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

static void put(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, n, f) == n && !fclose(f));
}

static bool same(const char *path, const void *data, size_t n)
{
    size_t size;
    void *p = store_read_file(path, 1 << 20, &size);
    bool ok = p && size == n && !memcmp(p, data, n);
    free(p);
    return ok;
}

static void power_cuts(void)
{
    static uint8_t a[20000], b[30000];
    for (size_t i = 0; i < sizeof(a); i++) a[i] = i * 7;
    for (size_t i = 0; i < sizeof(b); i++) b[i] = i * 13 + 5;
    volatile int tested = 0;
    for (volatile int at = 0;; at++)
    {
        put("file.txt", a, sizeof(a));
        cut = at; steps = 0;
        volatile bool done = false;
        if (!setjmp(power)) { assert(store_replace("file.txt", b, sizeof(b))); done = true; }
        cut = -1;
        if (done) break;
        // Everything the next start does can be cut as well.
        for (volatile int again = 0; again < 4; again++)
        {
            cut = again; steps = 0;
            if (!setjmp(power)) { store_recover("file.txt"); cut = -1; break; }
        }
        cut = -1;
        store_recover("file.txt");
        assert(same("file.txt", a, sizeof(a)) || same("file.txt", b, sizeof(b)));
        assert(access("file.txt.dsnew", F_OK) && access("file.txt.dsold", F_OK));
        tested++;
    }
    assert(same("file.txt", b, sizeof(b)) && access("file.txt.dsold", F_OK));
    assert(tested >= 6);
    // A new name.
    assert(!unlink("file.txt") && store_replace("file.txt", a, 10) && same("file.txt", a, 10));
    // Nobody else's backup is touched.
    put("file.txt.bak", "mine", 4);
    assert(store_replace("file.txt", b, 99) && same("file.txt.bak", "mine", 4));
    printf("replace: power cut at each of %d steps, one complete file every time\n", tested);
}

static void dates(void)
{
    uint32_t last = 0;
    for (int y = 2005; y < 2101; y++)
        for (int m = 1; m <= 12; m++)
            for (int d = 1; d <= notes_days(y, m); d++)
            {
                uint32_t t = notes_minutes(y, m, d, 21, 14);
                int a, b, c, h, n;
                notes_date(t, &a, &b, &c, &h, &n);
                assert(a == y && b == m && c == d && h == 21 && n == 14 && (!last || t == last + 1440));
                last = t;
            }
    assert(notes_weekday(2026, 12, 23) == 3 && notes_weekday(2000, 1, 1) == 6 && notes_weekday(2024, 2, 29) == 4);
    assert(!notes_minutes(2000, 1, 1, 0, 0) && !notes_minutes(2026, 2, 29, 0, 0));
}

static void scan(void) { assert(notes_open("./")); while (notes_scan()) {} assert(notes_ready()); }

static void sorted(void)
{
    for (int i = 1; i < notes_count(); i++)
    {
        const note_rec_t *a = notes_at(i - 1), *b = notes_at(i);
        assert((a->flags & NOTE_TRASHED) <= (b->flags & NOTE_TRASHED));
        if ((a->flags & NOTE_TRASHED) == (b->flags & NOTE_TRASHED)) assert(a->date >= b->date);
    }
}

// Where a save was cut between its two renames only .dsnew and .dsold are
// there. The list finds the file again; a torn short name is not shown.
static void halves(void)
{
    mkdir("Drawer/2026-11", 0777);
    put("Drawer/2026-11/1101-0800.png.dsold", "old", 3);
    put("Drawer/2026-11/1102-0800.txt.dsnew", "new", 3);
    put("Drawer/2026-11/1103-0800.gif", "kept", 4);
    put("Drawer/2026-11/1103-0800.gif.dsnew", "half", 4);
    put("Drawer/2026-11/1104-0~1.PNG", "torn", 4);
    scan();
    assert(notes_find("2026-11/1101-0800.png") >= 0 && same("Drawer/2026-11/1101-0800.png", "old", 3));
    assert(notes_find("2026-11/1102-0800.txt") >= 0 && same("Drawer/2026-11/1102-0800.txt", "new", 3));
    assert(notes_find("2026-11/1103-0800.gif") >= 0 && same("Drawer/2026-11/1103-0800.gif", "kept", 4));
    assert(access("Drawer/2026-11/1103-0800.gif.dsnew", F_OK) && notes_find("2026-11/1104-0~1.PNG") < 0);
    assert(!access("Drawer/2026-11/1104-0~1.PNG", F_OK));
}

// One diary page with its words, on its way to the trash and back, with the
// power cut at every step: afterwards it is in one place, whole, and nothing
// that is known about it is lost.
static bool page_at(const char *file, const char *words)
{
    char path[128];
    note_t n;
    snprintf(path, sizeof(path), "Drawer/%s", file);
    if (!same(path, "P", 1)) return false;
    snprintf(path, sizeof(path), "Drawer/%s", words);
    return same(path, "words", 5) && notes_find(file) >= 0 && notes_find(words) < 0 && notes_info(file, &n) &&
           n.kind == NOTE_DIARY && n.weather == 3 && n.pin == PIN_SONG && !strcmp(n.title, "Paper Boats") && !strcmp(n.song, "Music/a.mp3");
}

static void trash_cuts(uint32_t now)
{
    static const char in[] = "2026-10/1010-0800.png", in2[] = "2026-10/1010-0800.txt", out[] = "Trash/1010-0800.png", out2[] = "Trash/1010-0800.txt";
    volatile int tested = 0;
    mkdir("Drawer/2026-10", 0777);
    put("Drawer/2026-10/1010-0800.png", "P", 1);
    put("Drawer/2026-10/1010-0800.txt", "words", 5);
    note_t d = {.kind = NOTE_DIARY, .pin = PIN_SONG, .weather = 3, .date = now, .at = 1000, .len = 210, .song = "Music/a.mp3", .title = "Paper Boats"};
    strcpy(d.file, in);
    // A text of the same day and one with the same beginning are no part of it.
    put("Drawer/2026-10/1010-0800-2.txt", "other", 5);
    note_t t = {.kind = NOTE_TEXT, .date = now, .at = TIME_UNKNOWN, .file = "2026-10/1010-0800-2.txt"};
    scan();
    assert(notes_put(&d) && notes_put(&t));
    for (volatile int back = 0; back < 2; back++)
        for (volatile int at = 0;; at++)
        {
            scan();
            assert(page_at(back ? out : in, back ? out2 : in2));
            cut = at; steps = 0;
            volatile bool done = false;
            if (!setjmp(power)) { assert(back ? notes_restore(out) : notes_trash(in, now + 1)); done = true; }
            // The cable looks at the drawer without the list.
            if (!done && at & 1) { cut = -1; notes_close(); assert(notes_open("./") && notes_recover("")); }
            // What the next start does can be cut as well.
            else if (!done)
                for (volatile int again = 0; again < 6; again++)
                {
                    cut = again; steps = 0;
                    if (!setjmp(power)) { scan(); break; }
                }
            cut = -1;
            scan();
            const bool there = page_at(in, in2), gone = page_at(out, out2);
            if (there == gone) { fprintf(stderr, "%s cut at step %d: %d %d\n", back ? "restore" : "trash", at, there, gone); abort(); }
            assert(same("Drawer/2026-10/1010-0800-2.txt", "other", 5) && notes_find(t.file) >= 0);
            if (done) { assert(back ? there : gone); break; }
            if (back ? there : gone) assert(back ? notes_trash(in, now + 1) : notes_restore(out));
            tested++;
        }
    assert(tested >= 14 && notes_trash(in, now) && notes_erase(out) && notes_trash(t.file, now) && notes_erase("Trash/1010-0800-2.txt"));
    // Words without a page that somebody wrote in the same minute stay where they are.
    put("Drawer/2026-10/1010-0800.png", "P", 1);
    d.pin = PIN_NONE;
    strcpy(d.file, in);
    assert(notes_put(&d) && notes_trash(in, now));
    put("Drawer/2026-10/1010-0800.txt", "mine", 4);
    strcpy(t.file, in2);
    assert(notes_put(&t));
    scan();
    assert(notes_find(in2) >= 0 && notes_trash(in2, now) && notes_erase(out) && notes_find("Trash/1010-0800~2.txt") >= 0 && notes_erase("Trash/1010-0800~2.txt"));
    printf("trash and back: power cut at each of %d steps, the page whole and in one place\n", tested);
}

// What a sync does: a whole month written once, files put away while the list
// is open, and more of them than the trash keeps.
static void sync_calls(uint32_t now)
{
    note_t n = {.kind = NOTE_TEXT, .date = now, .at = TIME_UNKNOWN}, back;
    char path[128];
    mkdir("Drawer/2026-09", 0777);
    scan();
    const int had = notes_count();
    assert(notes_begin("2026-09"));
    for (int i = 0; i < 100; i++)
    {
        snprintf(n.file, sizeof(n.file), "2026-09/09%02d-%02d00.txt", 1 + i % 25, i / 25);
        snprintf(path, sizeof(path), "Drawer/%s", n.file);
        put(path, n.file, strlen(n.file));
        n.color = i % 8;
        assert(notes_save(&n));
    }
    assert(access("Drawer/2026-09/month.ini", F_OK));
    note_t other = {.file = "2026-10/1010-0800.png"};
    assert(!notes_save(&other) && !notes_begin("2026-10"));
    assert(notes_end(true) && notes_begin("2026-09") && notes_save(&n) && !notes_end(false));
    assert(notes_info("2026-09/0901-0100.txt", &back) && back.color == 25 % 8 && back.date == now);
    // Only on the card: the list stays as it is until the next look.
    scan();
    assert(notes_count() == had + 100);
    for (int i = 0; i < 60; i++)
    {
        snprintf(n.file, sizeof(n.file), "2026-09/09%02d-%02d00.txt", 1 + i % 25, i / 25);
        assert(notes_put_away(n.file, now + i));
    }
    assert(notes_count() == had + 100);
    put("Drawer/Todo.txt", "todo", 4);
    assert(notes_put_away("/Drawer/Todo.txt", now + 70) && !notes_put_away("/Drawer/Todo.txt", now) && !notes_put_away("2026-09/0901-0000.txt", now));
    scan();
    int trash = 0, before = 0;
    for (int i = 0; i < notes_count(); i++) before += notes_at(i)->flags & NOTE_TRASHED;
    assert(notes_count() == had + 101 && before >= 61);
    assert(notes_restore("Trash/Todo.txt") && same("Drawer/Todo.txt", "todo", 4) && notes_info("Trash/0901-0000.txt", &back) && back.date == now);
    // Deleting goes on as ever, and makes room bit by bit.
    for (int i = 60; i < 100; i++)
    {
        snprintf(n.file, sizeof(n.file), "2026-09/09%02d-%02d00.txt", 1 + i % 25, i / 25);
        assert(notes_trash(n.file, now + 1000 + i));
        trash = 0;
        for (int k = 0; k < notes_count(); k++) trash += notes_at(k)->flags & NOTE_TRASHED;
        if (i == 60) assert(trash == before - 1 + 1 - 8);
    }
    assert(trash == NOTES_TRASH);
    scan();
    trash = 0;
    for (int k = 0; k < notes_count(); k++) trash += notes_at(k)->flags & NOTE_TRASHED;
    assert(trash == NOTES_TRASH && notes_find("Trash/0925-0300.txt") >= 0);
    // The lists beside the months.
    put("Drawer/Days.txt.dsnew", "new", 3);
    put("Drawer/Days.txt.dsold", "old", 3);
    assert(notes_recover("") && same("Drawer/Days.txt", "new", 3) && access("Drawer/Days.txt.dsold", F_OK));
    assert(!notes_recover("2019-01") && !unlink("Drawer/Days.txt") && !unlink("Drawer/Todo.txt"));
    puts("sync: a month written at once, files put away beside an open list");
}

// A memo with a photo that got its name on a PC, as long as a name can be.
static void named_photos(uint32_t now)
{
    char name[NOTE_PATH + 40], path[256];
    note_t n = {.kind = NOTE_TEXT, .date = now, .at = TIME_UNKNOWN, .file = "2026-08/shopping.txt"}, back;
    mkdir("Drawer/2026-08", 0777);
    put("Drawer/2026-08/shopping.txt", "memo", 4);
    put("Drawer/2026-08/shopping-p.jpg", "photo", 5);
    put("Drawer/2026-08/holiday-p.jpg", "alone", 5);
    snprintf(name, sizeof(name), "2026-08/%065d.txt", 7);       // with the photo's ending just what fits
    snprintf(path, sizeof(path), "Drawer/%s", name);
    put(path, "long", 4);
    strcpy(path + strlen(path) - 4, "-p.jpg");
    put(path, "photo", 5);
    scan();
    assert(notes_put(&n) && notes_find("2026-08/shopping-p.jpg") < 0 && notes_find("2026-08/holiday-p.jpg") >= 0);
    assert(notes_trash(n.file, now) && same("Drawer/Trash/shopping-p.jpg", "photo", 5));
    const int had = notes_count();
    scan();
    assert(notes_count() == had && notes_restore("Trash/shopping.txt") && same("Drawer/2026-08/shopping-p.jpg", "photo", 5));
    // The name in the trash gets a number and still has room for the ending of the photo.
    snprintf(path, sizeof(path), "Drawer/Trash/%065d.txt", 7);
    put(path, "x", 1);
    assert(notes_trash(name, now + 5));
    int found = -1;
    for (int i = 0; i < notes_count(); i++) if (notes_info(notes_name(notes_at(i)), &back) && !strcmp(back.from, name)) found = i;
    assert(found >= 0);
    snprintf(path, sizeof(path), "Drawer/%s", notes_name(notes_at(found)));
    assert(same(path, "long", 4));
    strcpy(path + strlen(path) - 4, "-p.jpg");
    assert(same(path, "photo", 5) && notes_erase(notes_name(notes_at(found))) && access(path, F_OK));
    snprintf(path, sizeof(path), "Drawer/Trash/%065d.txt", 7);
    assert(!unlink(path));
    assert(notes_trash(n.file, now) && notes_erase("Trash/shopping.txt") && !unlink("Drawer/2026-08/holiday-p.jpg"));
}

int main(void)
{
    char path0[128];
    power_cuts();
    dates();
    assert(!notes_open("./") && notes_ready() && !notes_scan() && !notes_count());
    uint32_t now = notes_minutes(2026, 12, 23, 21, 14);
    note_t n = {0}, back;
    assert(notes_name_new(now, "txt", n.file) && !strcmp(n.file, "2026-12/1223-2114.txt"));
    put("Drawer/2026-12/1223-2114.txt", "a", 1);
    n.kind = NOTE_STICKY; n.pin = PIN_SONG; n.color = 3; n.date = now; n.at = 72000; n.len = 136;
    strcpy(n.song, "Music/여름의 주파수.flac"); strcpy(n.title, "여름의\n주파수"); strcpy(n.artist, "DSi Music");
    assert(notes_put(&n));
    assert(notes_name_new(now, "txt", back.file) && !strcmp(back.file, "2026-12/1223-2114-2.txt"));
    assert(notes_info(n.file, &back) && back.kind == NOTE_STICKY && back.pin == PIN_SONG && back.at == 72000 &&
           back.color == 3 && back.len == 136 && back.date == now && !strcmp(back.song, n.song) &&
           !strcmp(back.title, "여름의 주파수"));
    int hit[8];
    uint32_t tag = notes_tag("여름의 주파수", "DSi Music", 136);
    assert(notes_pinned(notes_hash("music/여름의 주파수.FLAC"), 0, hit, 8) == 1);
    scan();
    assert(notes_count() == 1 && notes_pinned(notes_hash("Music/여름의 주파수.flac"), 0, hit, 8) == 1);
    assert(notes_pinned(notes_hash("Moved/new.flac"), tag, hit, 8) == 1 && !notes_pinned(notes_hash("x"), tag + 1, hit, 8));
    // Edited on a PC: BOM, CRLF, spaces, an unknown key, a section without a file.
    const char pc[] = "\xef\xbb\xbf; list\r\n[1223-2114.txt]\r\nkind = sticky\r\npin=song\r\nsong=Music/a.mp3\r\nmood=good\r\n"
                      "\r\n[gone.txt]\r\nkind=memo\r\n\r\n[picture.png]\r\ndate=2026-12-01 08:00\r\nkind=diary\r\nweather=2\r\n";
    put("Drawer/2026-12/month.ini", pc, sizeof(pc) - 1);
    put("Drawer/2026-12/picture.png", "p", 1);
    put("Drawer/2026-12/1224-0900.gif", "g", 1);
    scan();
    assert(notes_count() == 3 && !strcmp(notes_name(notes_at(0)), "2026-12/1224-0900.gif"));
    assert(notes_at(2)->kind == NOTE_DIARY && notes_at(2)->date == notes_minutes(2026, 12, 1, 8, 0));
    assert(notes_info("2026-12/1223-2114.txt", &back));
    back.color = 1;
    assert(notes_put(&back));
    size_t size;
    char *ini = store_read_file("Drawer/2026-12/month.ini", 65536, &size);
    assert(ini && strstr(ini, "[picture.png]") && strstr(ini, "[gone.txt]") && strstr(ini, "; list") && strstr(ini, "color=1"));
    char *first = strstr(ini, "[1223-2114.txt]");
    assert(first && !strstr(first + 1, "[1223-2114.txt]"));
    free(ini);
    // Trash and back.
    assert(notes_trash("2026-12/1223-2114.txt", now) && notes_count() == 3 && (notes_at(2)->flags & NOTE_TRASHED));
    assert(!notes_pinned(notes_hash("Music/a.mp3"), 0, hit, 8));
    scan();
    sorted();
    assert(notes_restore("Trash/1223-2114.txt") && notes_pinned(notes_hash("Music/a.mp3"), 0, hit, 8) == 1);
    assert(same("Drawer/2026-12/1223-2114.txt", "a", 1));
    mkdir("Music", 0777);
    put("Music/old.mp3", "song", 4);
    assert(notes_trash_file("Music/old.mp3", now) && access("Music/old.mp3", F_OK));
    put("Music/old.mp3", "new", 3);
    assert(!notes_restore("Trash/old.mp3") && same("Music/old.mp3", "new", 3));
    assert(!unlink("Music/old.mp3") && notes_restore("Trash/old.mp3") && same("Music/old.mp3", "song", 4));
    // The latest thirty stay.
    for (int i = 0; i < 40; i++)
    {
        note_t t = {0};
        assert(notes_name_new(now - 100000 + i, "txt", t.file));
        char path[128];
        snprintf(path, sizeof(path), "Drawer/%s", t.file);
        put(path, "x", 1);
        t.date = now - 100000 + i;
        t.at = TIME_UNKNOWN;
        assert(notes_put(&t) && notes_trash(t.file, now + i));
    }
    int trash = 0;
    for (int i = 0; i < notes_count(); i++) trash += notes_at(i)->flags & NOTE_TRASHED;
    assert(trash == NOTES_TRASH);
    // A diary page and its words are one thing; so are a flipbook and its sound.
    const uint32_t day = now + 60;
    note_t d = {0};
    assert(notes_name_new(day, "png", d.file) && !strcmp(d.file, "2026-12/1223-2214.png"));
    put("Drawer/2026-12/1223-2214.png", "P", 1);
    put("Drawer/2026-12/1223-2214.txt", "words", 5);
    d.kind = NOTE_DIARY; d.date = day; d.at = TIME_UNKNOWN; d.weather = 3;
    strcpy(d.song, "Music/a.mp3");
    const int had = notes_count();
    assert(notes_put(&d) && notes_count() == had + 1 && notes_find("2026-12/1223-2214.txt") < 0);
    scan();
    assert(notes_count() == had + 1 && notes_find("2026-12/1223-2214.png") >= 0 && notes_find("2026-12/1223-2214.txt") < 0);
    assert(notes_name_new(day, "txt", back.file) && !strcmp(back.file, "2026-12/1223-2214-2.txt"));
    assert(notes_trash(d.file, day + 1) && same("Drawer/Trash/1223-2214.txt", "words", 5) && access("Drawer/2026-12/1223-2214.txt", F_OK));
    assert(notes_restore("Trash/1223-2214.png") && same("Drawer/2026-12/1223-2214.txt", "words", 5));
    assert(notes_info(d.file, &back) && back.kind == NOTE_DIARY && back.weather == 3);
    assert(notes_trash(d.file, day + 1) && notes_erase("Trash/1223-2214.png") && access("Drawer/Trash/1223-2214.txt", F_OK));
    // The photo of a memo lies beside it, goes where it goes and is no page of its own.
    note_t m = {.kind = NOTE_TEXT, .date = day, .at = TIME_UNKNOWN};
    const int texts = notes_count();
    assert(notes_name_new(day, "txt", m.file) && !strcmp(m.file, "2026-12/1223-2214.txt"));
    put("Drawer/2026-12/1223-2214.txt", "memo", 4);
    put("Drawer/2026-12/1223-2214-p.jpg", "photo", 5);
    assert(notes_put(&m) && notes_count() == texts + 1);
    scan();
    assert(notes_count() == texts + 1 && notes_find("2026-12/1223-2214-p.jpg") < 0 && notes_find(m.file) >= 0);
    assert(notes_trash(m.file, day + 1) && same("Drawer/Trash/1223-2214-p.jpg", "photo", 5) && access("Drawer/2026-12/1223-2214-p.jpg", F_OK));
    assert(notes_restore("Trash/1223-2214.txt") && same("Drawer/2026-12/1223-2214-p.jpg", "photo", 5));
    assert(notes_trash(m.file, day + 1) && notes_erase("Trash/1223-2214.txt") && access("Drawer/Trash/1223-2214-p.jpg", F_OK));
    assert(notes_count() == texts);
    // Covers: the song's own first, a moved song by its tags, then the folder's.
    note_t c = {.kind = NOTE_PAINT, .pin = PIN_COVER, .date = day, .at = TIME_UNKNOWN};
    strcpy(c.song, "Music/Album/"); strcpy(c.title, "Album");
    assert(notes_name_new(day, "png", c.file)); snprintf(path0, sizeof(path0), "Drawer/%s", c.file); put(path0, "f", 1);
    assert(notes_put(&c));
    const uint32_t folder = notes_hash("music/album/"), own = notes_hash("Music/Album/1.mp3"), ctag = notes_tag("One", "Who", 60);
    int at = notes_cover(own, ctag, folder);
    assert(at >= 0 && !strcmp(notes_name(notes_at(at)), c.file) && notes_cover(own, ctag, notes_hash("Other/")) < 0);
    note_t o = c;
    strcpy(o.song, "Music/Album/1.mp3"); strcpy(o.title, "One"); strcpy(o.artist, "Who"); o.len = 60;
    assert(notes_name_new(day, "png", o.file)); snprintf(path0, sizeof(path0), "Drawer/%s", o.file); put(path0, "o", 1);
    assert(notes_put(&o));
    at = notes_cover(own, 0, folder);
    assert(at >= 0 && !strcmp(notes_name(notes_at(at)), o.file));
    at = notes_cover(notes_hash("Moved/1.mp3"), ctag, 0);
    assert(at >= 0 && !strcmp(notes_name(notes_at(at)), o.file) && !notes_pinned(own, 0, hit, 8));
    assert(notes_trash(o.file, day) && notes_trash(c.file, day) && notes_cover(own, ctag, folder) < 0);
    trash_cuts(day);
    sync_calls(day);
    named_photos(day);
    scan();
    // Clock not set.
    assert(notes_name_new(0, "txt", n.file) && !strcmp(n.file, "undated/0001.txt"));
    put("Drawer/undated/0001.txt", "u", 1);
    n.date = 0;
    assert(notes_put(&n));
    // Many notes, some hundred a month, and a list written by any other hand.
    char path[128], *text = malloc(200000);
    for (int m = 1; m <= 8; m++)
    {
        size_t at = 0;
        snprintf(path, sizeof(path), "Drawer/2025-%02d", m);
        mkdir(path, 0777);
        for (int i = 0; i < 250; i++)
        {
            snprintf(path, sizeof(path), "Drawer/2025-%02d/%02d%02d-%02d%02d.txt", m, m, 1 + i % 28, i / 28, i % 60);
            put(path, "n", 1);
            at += sprintf(text + at, "[%s]\nkind=sticky\npin=song\nsong=Music/%d.mp3\ntitle=노래 %d\nlen=%d\n\n",
                          path + 15, i, i, 100 + i);
        }
        snprintf(path, sizeof(path), "Drawer/2025-%02d/month.ini", m);
        put(path, text, at);
    }
    scan();
    sorted();
    printf("list: %d notes, pinned to one song: %d\n", notes_count(), notes_pinned(notes_hash("Music/7.mp3"), 0, hit, 8));
    assert(notes_count() == NOTES_MAX && notes_pinned(notes_hash("Music/7.mp3"), 0, hit, 8) == 8);
    srand(1);
    for (int i = 0; i < 400; i++)
    {
        size_t len = 0;
        for (int k = rand() % 300; k--;) text[len++] = "[]=\n\r;# abc.txt\xea\xb0\x80\xff"[rand() % 20];
        put("Drawer/2025-01/month.ini", text, len);
        note_t t;
        notes_info("2025-01/0101-0000.txt", &t);
        t.color = 2;
        notes_put(&t);
        assert(notes_info("2025-01/0101-0000.txt", &t) && t.color == 2);
    }
    // Power cuts while the list is written: the old or the new one is read.
    for (volatile int at = 0; at < 12; at++)
    {
        assert(notes_info("2025-02/0201-0000.txt", &n));
        const int was = n.color;
        n.color = (was + 1) % 5;
        cut = at; steps = 0;
        if (!setjmp(power)) { notes_put(&n); }
        cut = -1;
        assert(notes_info("2025-02/0201-0000.txt", &back) && (back.color == was || back.color == (was + 1) % 5));
        assert(notes_info("2025-02/0202-0001.txt", &back) && !strcmp(back.song, "Music/1.mp3"));
    }
    free(text);
    // Room for them in the list first.
    for (int m = 1; m <= 2; m++)
    {
        snprintf(path0, sizeof(path0), "mv Drawer/2025-%02d gone-%d", m, m);
        assert(!system(path0));
    }
    halves();
    notes_close();
    puts("notes ok");
}
