// Host tool for tools/desktop-tests/drawer: lets the console's own notes.c
// work on a drawer and writes down what it did, for the PC code to repeat.
//   notes_tool OUT SEED   makes OUT/start, OUT/ops.txt, OUT/end, OUT/list.txt
//   notes_tool list DIR   prints what the console reads in DIR/Drawer
#define _GNU_SOURCE
#include "../../../player/studio.twl/notes.h"
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, n, f) == n && !fclose(f));
}

static void scan(void) { notes_open("./"); while (notes_scan()) {} }

static void list(FILE *out)
{
    scan();
    for (int i = 0; i < notes_count(); i++)
    {
        note_t n;
        const char *file = notes_name(notes_at(i));
        notes_info(file, &n);   // false: a file without an entry, known by its name
        fprintf(out, "%s|%d|%d|%d|%d|%u|%u|%u|%u|%s|%s|%s|%s\n", file, n.kind, n.pin, n.color, n.weather,
                (unsigned)n.date, (unsigned)n.gone, (unsigned)n.at, (unsigned)n.len, n.song, n.title, n.artist, n.from);
    }
}

static int rnd(int n) { return rand() % n; }

static const char *const songs[] = {"Music/여름의 주파수.flac", "Music/a.mp3", "/Music/Album/01 One.mp3", "", "Music/긴 이름/아주 아주 긴 제목의 노래.mp3"};
static const char *const titles[] = {"여름의\n주파수", "a = b", "[One]", "", "아주 아주 아주 긴 제목의 노래 하나"};
static const char *const names[] = {"장보기 목록", "Shopping list", "아주아주아주아주아주 긴 이름의 메모", "a.b", "1224-0900"};
static const char *const ends[] = {"txt", "txt", "png", "png", "gif", "wav", "png", "txt"};

static void junk(const char *month)
{
    char path[64], text[4000];
    size_t n = 0;
    if (rnd(2)) n += sprintf(text, "\xef\xbb\xbf; made by hand\r\n[nothing.txt]\r\nkind = memo\r\nmood=good\r\n\r\n");
    for (int k = rnd(120); k--;) text[n++] = "[]=\n\r;# abc.txt\xea\xb0\x80\xff\t"[rnd(21)];
    if (rnd(2)) text[n++] = '\n';
    snprintf(path, sizeof(path), "Drawer/%s/month.ini", month);
    put(path, text, n);
}

static void make(void)
{
    mkdir("Drawer", 0777);
    if (rnd(3) == 0) { mkdir("Drawer/2026-12", 0777); junk("2026-12"); }
    if (rnd(3) == 0) { mkdir("Drawer/undated", 0777); junk("undated"); }
    if (rnd(4) == 0) { mkdir("Drawer/Trash", 0777); junk("Trash"); }
    const uint32_t base = notes_minutes(2026, 12, 23, 21, 14);
    notes_open("./");
    for (int i = 4 + rnd(14); i--;)
    {
        note_t n = {0};
        char path[128];
        n.kind = rnd(NOTE_KINDS);
        n.date = rnd(8) ? base - rnd(60) * 1440 - rnd(3) : 0;
        assert(notes_name_new(n.date, ends[n.kind], n.file));
        if (rnd(4) == 0) snprintf(strchr(n.file, '/') + 1, 72, "%s.%s", names[rnd(5)], ends[n.kind]);
        snprintf(path, sizeof(path), "Drawer/%s", n.file);
        if (!access(path, F_OK)) continue;
        put(path, n.file, 1 + rnd(9));
        if (n.kind == NOTE_DIARY || (n.kind == NOTE_FLIP && rnd(2)))
        {
            strcpy(strrchr(path, '.'), n.kind == NOTE_DIARY ? ".txt" : ".wav");
            if (access(path, F_OK)) put(path, "second", 6);
        }
        // The photo of a memo
        if (n.kind == NOTE_TEXT && rnd(2))
        {
            strcpy(strrchr(path, '.'), "-p.jpg");
            if (access(path, F_OK)) put(path, "photo", 5);
        }
        n.pin = rnd(PIN_KINDS); n.color = rnd(8); n.weather = rnd(8);
        n.at = rnd(3) ? (uint32_t)rnd(400000) : TIME_UNKNOWN; n.len = rnd(500);
        strcpy(n.song, songs[rnd(5)]); strcpy(n.title, titles[rnd(5)]); strcpy(n.artist, titles[rnd(5)]);
        // Some files have no entry: copied there by hand.
        if (rnd(6)) assert(notes_put(&n));
    }
    mkdir("Drawer/Mixtapes", 0777);
    put("Drawer/Mixtapes/여름밤.m3u8", "#EXTM3U\n#PLAYLIST:여름밤\n../../Music/a.mp3\n", 46);
    mkdir("Drawer/Stickers", 0777);
    put("Drawer/Stickers/stamp-001.png", "stamp", 5);
}

int main(int argc, char **argv)
{
    char command[600];
    if (argc == 3 && !strcmp(argv[1], "list")) { assert(!chdir(argv[2])); list(stdout); notes_close(); return 0; }
    if (argc != 3) return 2;
    srand(atoi(argv[2]));
    snprintf(command, sizeof(command), "mkdir -p '%s/start' '%s/end'", argv[1], argv[1]);
    assert(!system(command) && !chdir(argv[1]) && !chdir("start"));
    make();
    assert(!chdir(".."));
    assert(!system("cp -a start/. end/") && !chdir("end"));
    FILE *ops = fopen("../ops.txt", "w");
    assert(ops);
    uint32_t now = notes_minutes(2026, 12, 24, 8, 0);
    for (int i = 0; i < 24; i++)
    {
        scan();
        if (!notes_count()) break;
        char file[NOTE_PATH + 16];
        const note_rec_t *r = notes_at(rnd(notes_count()));
        const bool gone = r->flags & NOTE_TRASHED;
        const bool other = !gone && rnd(12) == 0;
        snprintf(file, sizeof(file), "%s", other ? rnd(2) ? "Mixtapes/여름밤.m3u8" : "Stickers/stamp-001.png" : notes_name(r));
        char path[128];
        snprintf(path, sizeof(path), "Drawer/%s", file);
        if (other && access(path, F_OK)) continue;
        now += rnd(100);
        const bool ok = gone ? notes_restore(file) : other ? notes_trash_file(path, now) : notes_trash(file, now);
        fprintf(ops, "%s|%s|%u|%d\n", gone ? "restore" : "throw", file, (unsigned)now, ok);
    }
    fclose(ops);
    FILE *f = fopen("../list.txt", "w");
    assert(f);
    list(f);
    fclose(f);
    notes_close();
    return 0;
}
