// Host checks for the storage side of the DS (NTR) player core, built with
// ASan/UBSan/LSan by host.sh and run in an empty directory, where "fat:" is
// an ordinary folder that stands in for the card:
// - util.c: UTF-8 safe copies, scroll strip positions, favourite paths.
// - settings.c: two-copy record, torn and foreign files, old one-copy files;
//   resume points up to the longest path the player opens (split and joined
//   form), records of the earlier build, damaged and crafted records.
// - library.c: favourites round trip (names with ".."), every interruption
//   and failure point of the save, recovery from the leftover copies; folder
//   lists, progress reports, favourite marks, memory shortage, a card that
//   fails in the middle of a folder, the list of a resume point.
// rename(), remove() and malloc() of the tested files go through wrappers
// (-Wl,--wrap) that follow FAT rules and can fail or "cut the power";
// readdir() is replaced here and can fail at any entry.
#define _GNU_SOURCE             // RTLD_NEXT
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "formats.h"
#include "lang.h"
#include "library.h"
#include "settings.h"
#include "util.h"

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); \
                              printf(__VA_ARGS__); printf("\n"); } } while (0)

// --- What the console build links from elsewhere ---------------------------------
bool decoder_supported(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && (!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".flac"));
}
const decoder_ops_t mp3_ops, flac_ops;
const music_format_t *format_find(const char *path)
{
    static const music_format_t formats[2] = {{.ops = &mp3_ops}, {.ops = &flac_ops}};
    return decoder_supported(path) ? formats + !strcasecmp(strrchr(path, '.'), ".flac") : NULL;
}

int skin_palette_count(void) { return 4; }

static int by_name(const void *a, const void *b)
{
    return strcmp(((const entry_t *)a)->name, ((const entry_t *)b)->name);
}

int music_sort_entries(entry_t *e, size_t n, void (*tick)(void))
{
    for (int i = 0; i < 3 && tick; i++)
        tick();
    qsort(e, n, sizeof(*e), by_name);
    return 1;
}

// --- Wrapped calls -------------------------------------------------------------
int __real_rename(const char *from, const char *to);
int __real_remove(const char *path);
void *__real_malloc(size_t size);

static jmp_buf power_cut;
static int op_count, op_cut, op_fail;       // 1-based operation to cut / fail, 0 = none
static size_t big_fail_from, big_fail_count, big_seen;   // large allocations to refuse

static bool present(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static int file_op(void)
{
    op_count++;
    if (op_count == op_cut)
        longjmp(power_cut, 1);
    return op_count == op_fail;
}

int __wrap_rename(const char *from, const char *to)
{
    if (file_op())
        return errno = EIO, -1;
    if (present(to))
        return errno = EEXIST, -1;      // FAT never replaces an existing file
    return __real_rename(from, to);
}

int __wrap_remove(const char *path)
{
    if (file_op())
        return errno = EIO, -1;
    return __real_remove(path);
}

void *__wrap_malloc(size_t size)
{
    if (size >= LIB_HEAP_RESERVE && ++big_seen >= big_fail_from && big_fail_count)
    {
        big_fail_count--;
        return NULL;
    }
    return __real_malloc(size);
}

// readdir() of the tested files: the real call, except that call number
// 'dir_fail_at' (from 1; 0 = never) finds no entry and leaves 'dir_fail_errno'
// in errno - a failed read (EIO), or the way some FAT drivers report the
// plain end of a folder (ENOENT).
static int dir_calls, dir_fail_at, dir_fail_errno;

struct dirent *readdir(DIR *d)
{
    static struct dirent *(*real)(DIR *);
    if (!real)
        real = (struct dirent *(*)(DIR *))dlsym(RTLD_NEXT, "readdir");
    if (++dir_calls == dir_fail_at)
    {
        errno = dir_fail_errno;
        return NULL;
    }
    return real(d);
}

// --- Helpers -------------------------------------------------------------------
static void put(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(data, 1, n, f) == n, "write %s", path);
    if (f) fclose(f);
}

static size_t get(const char *path, void *data, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    size_t n = fread(data, 1, max, f);
    fclose(f);
    return n;
}

static void touch(const char *path)
{
    put(path, "", 0);
}

static void wipe_settings_dir(void)
{
    __real_remove(SETTINGS_FILE);
    __real_remove(FAVORITES_FILE);
    __real_remove(SETTINGS_DIR "/favorites.new");
    __real_remove(SETTINGS_DIR "/favorites.bak");
    rmdir(SETTINGS_DIR);
}

// --- util.c ------------------------------------------------------------------------
static uint32_t rng = 2463534242u;
static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// Independent strict decoder: bytes of one well-formed character at p, or 0.
static int well_formed(const unsigned char *p, size_t left)
{
    if (p[0] < 0x80) return 1;
    uint32_t cp;
    int n;
    if ((p[0] & 0xE0) == 0xC0) { n = 2; cp = p[0] & 0x1F; }
    else if ((p[0] & 0xF0) == 0xE0) { n = 3; cp = p[0] & 0x0F; }
    else if ((p[0] & 0xF8) == 0xF0) { n = 4; cp = p[0] & 0x07; }
    else return 0;
    if ((size_t)n > left) return 0;
    for (int i = 1; i < n; i++)
    {
        if ((p[i] & 0xC0) != 0x80) return 0;
        cp = cp << 6 | (p[i] & 0x3F);
    }
    static const uint32_t least[] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (cp < least[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return n;
}

static bool valid_utf8(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t left = strlen(s);
    while (left)
    {
        int n = well_formed(p, left);
        if (!n) return false;
        p += n;
        left -= n;
    }
    return true;
}

static void utf8(void)
{
    static const char korean[] = "fat:/음악/가나다라 마바사/한글 제목이 들어 있는 긴 파일 이름.mp3";
    for (size_t size = 0; size <= sizeof(korean) + 2; size++)
    {
        char out[sizeof(korean) + 8];
        memset(out, 0x55, sizeof(out));
        size_t n = utf8_copy(out, size, korean, SIZE_MAX);
        if (!size)
        {
            CHECK(n == 0 && out[0] == 0x55, "size 0 writes nothing");
            continue;
        }
        CHECK(n < size && out[n] == 0 && out[size] == 0x55, "bounds at size %zu", size);
        CHECK(valid_utf8(out) && !strncmp(out, korean, n), "prefix at size %zu", size);
        // The longest prefix that fits: the next character would not.
        int next = korean[n] ? well_formed((const unsigned char *)korean + n, strlen(korean + n)) : 0;
        CHECK(!korean[n] || n + next >= size, "size %zu stops early at %zu", size, n);
    }
    char out[64];
    CHECK(utf8_copy(out, sizeof(out), "abc.mp3", 3) == 3 && !strcmp(out, "abc"), "length limit");
    CHECK(utf8_copy(out, sizeof(out), "가나다", 4) == 4 && !strcmp(out, "가?"), "cut source ends in '?'");
    CHECK(utf8_copy(out, sizeof(out), "\xED\xA0\x80|\xC0\xAF|\xF4\x90\x80\x80|\xE0\x80\x80", SIZE_MAX) &&
          valid_utf8(out) && !strchr(out, (char)0xED), "surrogates, overlong forms and > U+10FFFF");
    CHECK(utf8_copy(out, sizeof(out), "\xF0\x9F\x8E\xB5 ok", SIZE_MAX) == 7, "four-byte character kept");
    for (int i = 0; i < 20000; i++)
    {
        unsigned char in[80];
        size_t len = rnd() % (sizeof(in) - 1);
        for (size_t k = 0; k < len; k++)
            in[k] = rnd() % 3 ? (unsigned char)(rnd() | 1) : (unsigned char)(0xE0 | (rnd() & 0x1F));
        in[len] = 0;
        size_t size = 1 + rnd() % (sizeof(out) - 1);
        char *exact = malloc(size);     // exact size: ASan sees any overrun
        size_t n = utf8_copy(exact, size, (const char *)in, rnd() & 1 ? SIZE_MAX : rnd() % 90);
        CHECK(n < size && exact[n] == 0 && strlen(exact) == n && valid_utf8(exact), "fuzz %d", i);
        free(exact);
    }
}

static void scroll(void)
{
    // The reported case: 4096 rows, last page at y 149 (or 148).
    CHECK(scroll_top_at(149, 4096) == 4090 && scroll_top_at(148, 4096) == 4090, "4096 rows: %d %d",
          scroll_top_at(149, 4096), scroll_top_at(148, 4096));
    for (int total = 0; total <= 5000; total += total < 300 ? 1 : 37)
    {
        int max = total > UI_ROWS ? total - UI_ROWS : 0, last = 0;
        bool seen[300] = { false };
        for (int y = -40; y < 260; y++)
        {
            int top = scroll_top_at(y, total);
            CHECK(top >= 0 && top <= max && top >= last, "total %d y %d: %d", total, y, top);
            last = top;
            if (top < 300) seen[top] = true;
        }
        // A margin of at least four pixels at both ends of the strip.
        for (int m = 0; m < 4; m++)
            CHECK(scroll_top_at(UI_LIST_Y + m, total) == 0 &&
                  scroll_top_at(UI_LIST_Y + UI_LIST_H - 1 - m, total) == max, "total %d margin %d", total, m);
        // Short lists: every position can be reached.
        for (int top = 0; total <= 60 && top <= max; top++)
            CHECK(seen[top], "total %d: top %d unreachable", total, top);
    }
    CHECK(scroll_top_at(87, 630) == 312, "middle of 630 rows: %d", scroll_top_at(87, 630));
}

static void fav_paths(void)
{
    static const char *const good[] = { "a.mp3", "Music/Album/01 A..B.mp3", "..a/b.mp3", "a../b..mp3",
                                        "Music/.../x.flac", "한글 폴더/노래..제목.mp3", "a.b.c/d.e.f.mp3" };
    static const char *const bad[] = { "", "/a.mp3", "a//b.mp3", "../a.mp3", "a/../b.mp3", "a/./b.mp3",
                                       "a/..", "..", ".", "a/", "a\\b.mp3", "a:b.mp3", "a\tb.mp3",
                                       "a?.mp3", "a*b.mp3", "a|b.mp3", "a<b>.mp3", "\"a\".mp3", "a\x7f.mp3" };
    for (unsigned i = 0; i < sizeof(good) / sizeof(good[0]); i++)
        CHECK(fav_path_ok(good[i]), "rejected: %s", good[i]);
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(!fav_path_ok(bad[i]), "accepted: %s", bad[i]);
}

// --- settings.c ----------------------------------------------------------------------
static uint32_t fnv(const settings_t *s)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(settings_t, check); i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void settings_file(void)
{
    uint8_t raw[4096];
    wipe_settings_dir();
    settings_load();
    CHECK(settings.volume == 24 && settings.resume == RESUME_PAUSED && !settings_dirty(), "defaults");
    CHECK(settings_save() && !present(SETTINGS_FILE), "nothing to write");

    settings.volume = 25;
    settings.palette = 1;
    settings.english = 1;
    CHECK(settings_dirty() && settings_save() && !settings_dirty(), "first save");
    CHECK(get(SETTINGS_FILE, raw, sizeof(raw)) == sizeof(settings_t) && !memcmp(raw, "NDSM", 4), "one copy");
    settings_t first = settings;
    strcpy(settings.resume_dir, "fat:/Music/Album/");
    strcpy(settings.resume_name, "01 A..B.mp3");
    settings.resume_ms = 123456;
    CHECK(settings_save(), "second save");
    CHECK(get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t), "two copies");
    CHECK(!memcmp(raw, &first, sizeof(first)), "the first copy is untouched by the second save");
    settings_t second = settings;
    settings_load();
    CHECK(!memcmp(&settings, &second, sizeof(second)) && settings.resume_ms == 123456, "newest copy loads");

    // Saves alternate; the file never grows again.
    for (int i = 0; i < 9; i++)
    {
        settings.volume = (uint8_t)(i % 31);
        CHECK(settings_save(), "save %d", i);
        settings_t now = settings;
        settings_load();
        CHECK(!memcmp(&settings, &now, sizeof(now)), "reload %d", i);
    }
    CHECK(get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t), "size stays");

    // A write cut short damages only the copy being written.
    settings_t keep = settings;         // newest, complete
    settings.volume = 30;
    CHECK(settings_save(), "save before the cut");
    settings_t lost = settings;
    size_t n = get(SETTINGS_FILE, raw, sizeof(raw));
    size_t at = memcmp(raw, &lost, sizeof(lost)) ? 1024 : 0;
    CHECK(!memcmp(raw + at, &lost, sizeof(lost)), "newest copy located");
    memset(raw + at + 200, 0xFF, 300);  // torn sector
    put(SETTINGS_FILE, raw, n);
    settings_load();
    CHECK(!memcmp(&settings, &keep, sizeof(keep)), "torn newest copy: the previous record loads");
    settings.volume = 7;
    CHECK(settings_save(), "save over the torn copy");
    settings_load();
    CHECK(settings.volume == 7 && !strcmp(settings.resume_name, "01 A..B.mp3"), "record after repair by rewrite");

    // The counter wraps.
    settings_t a = settings, b = settings;
    a.sequence = 65535;
    a.volume = 3;
    a.check = fnv(&a);
    b.sequence = 0;
    b.volume = 4;
    b.check = fnv(&b);
    memset(raw, 0, sizeof(raw));
    memcpy(raw, &a, sizeof(a));
    memcpy(raw + 1024, &b, sizeof(b));
    put(SETTINGS_FILE, raw, 1024 + sizeof(b));
    settings_load();
    CHECK(settings.volume == 4, "sequence 0 follows 65535");
    settings.volume = 5;
    CHECK(settings_save(), "save after the wrap");
    CHECK(get(SETTINGS_FILE, raw, sizeof(raw)) && raw[8] == 5 && raw[1024 + 8] == 4, "older copy replaced");

    // One-copy file (first save only) and a file cut inside the second copy.
    put(SETTINGS_FILE, &first, sizeof(first));
    settings_load();
    CHECK(!memcmp(&settings, &first, sizeof(first)), "one-copy file loads");
    settings.volume = 9;
    CHECK(settings_save() && get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t), "grows once");
    put(SETTINGS_FILE, raw, 1024 + 100);
    settings_load();
    CHECK(!memcmp(&settings, &first, sizeof(first)), "short second copy ignored");

    // Foreign or damaged files are ignored and replaced by the next save.
    memset(raw, 0xA5, sizeof(raw));
    put(SETTINGS_FILE, raw, 3000);
    settings_load();
    CHECK(settings.volume == 24 && settings.sequence == 0, "foreign file: defaults");
    settings.volume = 11;
    CHECK(settings_save(), "save over a foreign file");
    settings_load();
    CHECK(settings.volume == 11, "record in a foreign file");
    put(SETTINGS_FILE, "", 0);
    settings_load();
    CHECK(settings.volume == 24, "empty file: defaults");
    settings_t bad = first;
    bad.volume = 99;
    bad.check = fnv(&bad);
    put(SETTINGS_FILE, &bad, sizeof(bad));
    settings_load();
    CHECK(settings.volume == 24, "out-of-range value with a matching checksum: defaults");

    if (geteuid())
    {
        // Read-only folder: the save fails, the record stays dirty.
        wipe_settings_dir();
        settings_load();
        mkdir(SETTINGS_DIR, 0555);
        settings.volume = 2;
        CHECK(!settings_save() && settings_dirty(), "unwritable folder");
        chmod(SETTINGS_DIR, 0777);
        CHECK(settings_save() && !settings_dirty(), "writable again");
    }
}

// --- library.c: favourites ----------------------------------------------------------
#define NEW SETTINGS_DIR "/favorites.new"
#define OLD SETTINGS_DIR "/favorites.bak"
static const char F1[] = LIB_ROOT "Music/Album/01 A..B.mp3";
static const char F2[] = LIB_ROOT "Music/Album/02 둘째..곡.flac";
static const char F3[] = LIB_ROOT "root song.mp3";

static void set_favorites(const char *const *list, int n)
{
    wipe_settings_dir();
    fav_load();                         // empties the list in memory
    CHECK(fav_count() == 0, "empty after wipe");
    for (int i = 0; i < n; i++)
        CHECK(fav_toggle(list[i]) == 1, "add %s", list[i]);
    if (n)
        CHECK(fav_save(), "save %d", n);
}

static bool only_committed(void)
{
    return present(FAVORITES_FILE) && !present(NEW) && !present(OLD);
}

// One fav_save() with the power cut before file operation 'cut' or with
// operation 'fail' failing (0 = neither). Returns the operations started.
static int save_with(int cut, int fail, bool *was_cut, bool *ok)
{
    volatile bool done = false, result = false;
    op_count = 0;
    op_cut = cut;
    op_fail = fail;
    if (setjmp(power_cut) == 0)
    {
        result = fav_save();
        done = true;
    }
    op_cut = op_fail = 0;
    *was_cut = !done;
    *ok = result;
    return op_count;
}

static void favorites(void)
{
    char text[2048];
    static const char *const two[] = { F1, F2 };
    lib_card_ok = true;

    set_favorites(two, 2);
    size_t n = get(FAVORITES_FILE, text, sizeof(text) - 1);
    text[n] = 0;
    CHECK(!strcmp(text, "Music/Album/01 A..B.mp3\nMusic/Album/02 둘째..곡.flac\n") && only_committed(),
          "file: %s", text);
    fav_load();
    CHECK(fav_count() == 2 && fav_contains(F1) && fav_contains(F2) && !fav_contains(F3),
          "names with '..' come back after a restart (%d)", fav_count());
    CHECK(fav_contains_rel("01 A..B.mp3", LIB_ROOT "Music/Album/") &&
          !fav_contains_rel("01 A..B.mp3", LIB_ROOT "Music/") && !fav_contains_rel("03.mp3", LIB_ROOT "Music/Album/"),
          "folder lookup");
    CHECK(fav_toggle(F1) == 0 && fav_toggle(F3) == 1 && fav_save() && only_committed(), "remove and add");
    fav_load();
    CHECK(fav_count() == 2 && !fav_contains(F1) && fav_contains(F2) && fav_contains(F3), "after remove and add");
    CHECK(fav_toggle(F2) == 0 && fav_toggle(F3) == 0 && fav_save(), "remove all");
    CHECK(get(FAVORITES_FILE, text, sizeof(text)) == 0 && only_committed(), "empty list file");
    fav_load();
    CHECK(fav_count() == 0, "empty list loads");
    CHECK(fav_toggle("nitro:/a.mp3") == -1 && fav_toggle(LIB_ROOT) == -1 && fav_toggle(NULL) == -1 &&
          fav_toggle(LIB_ROOT "a/../b.mp3") == -1 && fav_count() == 0, "paths that could not be loaded back");

    // Longest listable path, and one byte more.
    char path[600];
    memset(path, 'x', sizeof(path));
    memcpy(path, LIB_ROOT, strlen(LIB_ROOT));
    strcpy(path + 511 - 4, ".mp3");
    CHECK(strlen(path) == 511 && fav_toggle(path) == 1 && fav_save(), "511-byte path");
    fav_load();
    CHECK(fav_count() == 1 && fav_contains(path), "511-byte path after a restart");
    CHECK(fav_toggle(path) == 0, "remove the long path");
    strcpy(path + 512 - 4, ".mp3");
    CHECK(fav_toggle(path) == -1, "512-byte path refused");

    // What a text editor or a damaged file can leave.
    FILE *f = fopen(FAVORITES_FILE, "wb");
    fputs("\xEF\xBB\xBFMusic/Album/01 A..B.mp3\r\n", f);
    fputs("Music/Album/01 A..B.mp3\n\n../up.mp3\n/abs.mp3\na//b.mp3\nMusic/./x.mp3\nnotes.txt\n", f);
    fputs("a\\b.mp3\nMusic/Album/02 둘째..곡.flac\n", f);
    for (int i = 0; i < 700; i++) fputc('y', f);        // one line longer than the buffer
    fputs("/tail.mp3\n", f);
    for (int i = 0; i < 599; i++) fputc('z', f);        // exactly one buffer of text
    fputs("\nroot song.mp3", f);                        // no line feed at the end
    fclose(f);
    fav_load();
    CHECK(fav_count() == 3 && fav_contains(F1) && fav_contains(F2) && fav_contains(F3),
          "filtered load keeps the three good lines (%d)", fav_count());
    f = fopen(FAVORITES_FILE, "wb");
    for (int i = 0; i < 400; i++) fprintf(f, "many/%03d.mp3\n", i);
    fclose(f);
    fav_load();
    CHECK(fav_count() == LIB_MAX_FAVORITES && fav_toggle(LIB_ROOT "one more.mp3") == -1, "capped at %d", fav_count());

    // Leftover copies of an interrupted save.
    wipe_settings_dir();
    mkdir(SETTINGS_DIR, 0777);
    put(OLD, "old/a.mp3\n", 10);
    fav_load();
    CHECK(fav_count() == 1 && fav_contains(LIB_ROOT "old/a.mp3"), "only the previous list is left");
    put(NEW, "new/a.mp3\nnew/b.mp3\n", 20);
    fav_load();
    CHECK(fav_count() == 2 && fav_contains(LIB_ROOT "new/b.mp3"), "the finished new list wins over the previous");
    CHECK(fav_toggle(LIB_ROOT "new/c.mp3") == 1 && fav_save() && only_committed(), "next save cleans up");
    fav_load();
    CHECK(fav_count() == 3 && fav_contains(LIB_ROOT "new/a.mp3") && fav_contains(LIB_ROOT "new/c.mp3"), "after cleanup");
    put(NEW, "half/wri", 8);            // power lost while the new copy was written
    fav_load();
    CHECK(fav_count() == 3, "committed list wins over a half-written copy");
    CHECK(fav_toggle(LIB_ROOT "new/c.mp3") == 0 && fav_save() && only_committed(), "save over a half-written copy");

    // Power cut or failure at every rename/remove of a save: after a restart
    // the list is the old or the new one, complete, and the next save works.
    for (int mode = 0; mode < 2; mode++)
    {
        for (int had = 0; had < 2; had++)
        {
            for (int k = 1; k <= 8; k++)
            {
                set_favorites(two, had ? 2 : 0);
                CHECK(fav_toggle(F3) == 1, "toggle");
                bool cut, ok;
                int ops = save_with(mode ? 0 : k, mode ? k : 0, &cut, &ok);
                if (!cut && !mode)
                {
                    CHECK(ok && k > ops, "uninterrupted save");
                    break;              // past the last operation
                }
                fav_load();             // restart
                bool old_list = fav_count() == (had ? 2 : 0) && !fav_contains(F3);
                bool new_list = fav_count() == (had ? 3 : 1) && fav_contains(F3);
                CHECK(old_list || new_list, "%s at step %d (had %d): %d favourites after restart",
                      mode ? "failure" : "power cut", k, had, fav_count());
                CHECK(!had || (fav_contains(F1) && fav_contains(F2)), "old entries kept (step %d)", k);
                if (mode && k <= ops)
                    CHECK(!ok || new_list, "a save that reports success is on the card (step %d)", k);
                if (!fav_contains(F3))
                    CHECK(fav_toggle(F3) == 1, "toggle again");
                CHECK(fav_save() && only_committed(), "save after step %d", k);
                fav_load();
                CHECK(fav_count() == (had ? 3 : 1) && fav_contains(F3), "list after recovery (step %d)", k);
                if (mode && k > ops)
                    break;
            }
        }
    }

    if (geteuid())
    {
        set_favorites(two, 2);
        chmod(SETTINGS_DIR, 0555);
        CHECK(fav_toggle(F3) == 1 && !fav_save(), "unwritable folder");
        chmod(SETTINGS_DIR, 0777);
        fav_load();
        CHECK(fav_count() == 2 && fav_contains(F1) && fav_contains(F2) && only_committed(), "list kept");
    }
    lib_card_ok = false;
    CHECK(!fav_save(), "no card: no write");
    lib_card_ok = true;
}

// --- library.c: folders ----------------------------------------------------------------
static uint32_t reports[512];
static int nreports, pumps, max_rows_during;
static bool valid_during = true;

static void pump(void) { pumps++; }

static void progress(uint32_t seen)
{
    if (nreports < 512)
        reports[nreports] = seen;
    nreports++;
    // 'lib' is a complete list whenever this runs.
    char buf[128];
    ui_row_t row;
    int total = lib_total();
    if (total > max_rows_during) max_rows_during = total;
    for (int i = 0; i < total && i < 8; i++)
    {
        lib_row(i, &row, buf, "");
        valid_during = valid_during && row.name && strlen(row.name) < 600;
    }
}

static void folders(void)
{
    char name[160], buf[128];
    ui_row_t row;
    lib_card_ok = true;
    lib_init(pump, progress);
    CHECK(lib.kind == LIST_FOLDER && lib_total() == 3 && !strcmp(lib.cwd, LIB_ROOT), "list before the first read");

    mkdir("fat:/Music", 0777);
    mkdir("fat:/Music/Album", 0777);
    mkdir("fat:/Music/Empty", 0777);
    mkdir("fat:/System Volume Information", 0777);
    touch("fat:/Music/Album/02 b.flac");
    touch("fat:/Music/Album/01 A..B.mp3");
    touch("fat:/Music/Album/notes.dat");
    touch("fat:/Music/Album/.hidden.mp3");
    touch("fat:/root song.mp3");
    mkdir("fat:/Big", 0777);
    for (int i = 0; i < 4200; i++)
    {
        snprintf(name, sizeof(name), "fat:/Big/%04d long name to fill the blocks %060d.mp3", i, i);
        touch(name);
    }
    static const char *const one[] = { F1 };
    set_favorites(one, 1);

    nreports = 0;
    CHECK(lib_open_folder(LIB_ROOT, NULL), "root");
    // Favorites, Settings, Drawer, then Big, Music, root song.mp3 (hidden: _dsmusic, System Volume Information).
    CHECK(lib_total() == 6 && lib.virt == 3 && !strcmp(lib.entries[0].name, "Big") && lib.entries[0].dir &&
          !strcmp(lib.entries[2].name, "root song.mp3") && !lib.truncated, "root rows: %d", lib_total());
    CHECK(nreports >= 2 && reports[0] == 1 && reports[nreports - 1] == 0, "progress: first 1, last 0 (%d)", nreports);
    CHECK(lib_open_folder("fat:/Music/Album", NULL) && lib.count == 2 && lib.virt == 0 &&
          !strcmp(lib.cwd, "fat:/Music/Album/"), "album: %d", lib.count);

    // Favourite mark without and with a playing track.
    lib_row(0, &row, buf, "");
    CHECK(!strcmp(row.name, "01 A..B.mp3") && row.flags == (UI_ROWF_CURSOR | UI_ROWF_FAVORITE), "idle flags %x", row.flags);
    lib_row(1, &row, buf, NULL);
    CHECK(row.flags == 0 && row.kind == UI_ROW_FLAC, "plain row %x", row.flags);
    lib_row(1, &row, buf, "fat:/Music/Album/02 b.flac");
    CHECK(row.flags == UI_ROWF_PLAYING, "playing row %x", row.flags);
    lib_row(0, &row, buf, "fat:/Music/Album/02 b.flac");
    CHECK(row.flags == (UI_ROWF_CURSOR | UI_ROWF_FAVORITE), "favourite beside the playing row %x", row.flags);
    lib_row(7, &row, buf, "");
    CHECK(row.name == buf && !buf[0], "row past the end");
    lib_open_favorites(NULL);
    lib_row(0, &row, buf, "");
    CHECK(lib.kind == LIST_FAVORITES && lib.count == 1 && !strcmp(row.name, "01 A..B.mp3") &&
          (row.flags & UI_ROWF_FAVORITE), "favourites list");

    // Up selects the folder that was left; an empty folder; a missing one.
    CHECK(lib_open_folder("fat:/Music/Empty/", NULL) && lib_total() == 0 && lib.cursor == 0, "empty folder");
    lib_up();
    CHECK(!strcmp(lib.cwd, "fat:/Music/") && lib.cursor == 1 && !strcmp(lib.entries[1].name, "Empty"), "up selects");
    uint32_t serial = lib.serial;
    CHECK(!lib_open_folder("fat:/Missing", NULL) && lib.serial == serial && lib.count == 2, "missing keeps the list");

    // Entry limit, progress every 16 entries, pump keeps running.
    nreports = pumps = 0;
    CHECK(lib_open_folder("fat:/Big", NULL), "big");
    CHECK(lib.count == LIB_MAX_ENTRIES && lib.truncated, "limit: %d", lib.count);
    CHECK(nreports > 200 && pumps >= nreports - 1 && reports[0] == 1 && reports[1] == 16 && reports[2] == 32,
          "reports %d pumps %d", nreports, pumps);
    bool rising = true;
    for (int i = 1; i < nreports - 1 && i < 511; i++)
        rising = rising && reports[i] >= reports[i - 1] && reports[i] > 0;
    CHECK(rising && reports[(nreports < 512 ? nreports : 512) - 1] == 0, "rising, then 0");
    lib_scroll_to(100000);
    CHECK(lib.top == LIB_MAX_ENTRIES - UI_ROWS && lib.cursor == lib.top, "scroll to the end");
    lib_move(1, true);
    lib_set_cursor(-5);
    CHECK(lib.cursor == 0 && lib.top == 0, "cursor clamps");
    lib_move(-1, true);
    CHECK(lib.cursor == LIB_MAX_ENTRIES - 1, "wraps to the last row");

    // Memory: the reserve is refused once. The old list is released, the
    // folder is read again and comes out complete.
    CHECK(lib_open_folder("fat:/Music/Album", NULL) && lib.count == 2, "album again");
    nreports = 0;
    max_rows_during = 0;
    big_seen = 0;
    big_fail_from = 3;
    big_fail_count = 1;
    CHECK(lib_open_folder("fat:/Big", NULL) && lib.count == LIB_MAX_ENTRIES && lib.truncated, "after release: %d",
          lib.count);
    CHECK(big_fail_count == 0 && max_rows_during <= 2 && valid_during, "old list released, rows stayed valid");
    // Refused for good from the fourth block on (nothing to release): what
    // fits is shown and marked partial.
    CHECK(lib_open_folder("fat:/Music/Empty", NULL) && lib.count == 0, "empty again");
    big_seen = 0;
    big_fail_from = 4;
    big_fail_count = SIZE_MAX;
    CHECK(lib_open_folder("fat:/Big", NULL) && lib.truncated && lib.count > 0 && lib.count < 400,
          "partial list: %d", lib.count);
    CHECK(lib_open_folder(LIB_ROOT, NULL) && lib.truncated && lib_total() == 3, "nothing fits: empty, marked");
    big_fail_count = 0;
    CHECK(lib_open_folder(LIB_ROOT, NULL) && !lib.truncated && lib_total() == 6 && valid_during, "memory back");

    // No card: the root shows its virtual rows, other folders fail.
    lib_card_ok = false;
    CHECK(lib_open_folder(LIB_ROOT, NULL) && lib_total() == 3 && !lib_open_folder("fat:/Music", NULL), "no card");
    lib_open_settings();
    lib_row(0, &row, buf, "");
    CHECK(lib.kind == LIST_SETTINGS && row.kind == UI_ROW_SETTING && buf[0], "settings rows");
    lib_up();
    CHECK(lib.kind == LIST_FOLDER && lib.cursor == 1, "back from settings");
    lib_init(pump, progress);           // frees the list (leak check)
    set_favorites(NULL, 0);
}

// --- library.c: a card that fails in the middle of a folder ---------------------------
static bool open_failing(const char *path, int at, int err)
{
    dir_calls = 0;
    dir_fail_at = at;
    dir_fail_errno = err;
    bool ok = lib_open_folder(path, NULL);
    dir_fail_at = 0;
    return ok;
}

static bool sorted_tracks(const char *folder)
{
    char full[512];
    for (int i = 0; i < lib.count; i++)
    {
        snprintf(full, sizeof(full), "%s%s", folder, lib.entries[i].name);
        if (lib.entries[i].dir || !present(full) || (i && strcmp(lib.entries[i - 1].name, lib.entries[i].name) >= 0))
            return false;
    }
    return true;
}

static void read_errors(void)
{
    static const char album[] = "fat:/Music/Album/";
    lib_card_ok = true;
    lib_init(pump, progress);

    // Album: two tracks among ".", "..", notes.dat and a hidden file. The
    // last call of a complete read is the one that finds the end.
    CHECK(open_failing(album, 0, 0) && lib.count == 2 && !lib.truncated, "complete read: %d", lib.count);
    int end = dir_calls;
    CHECK(end >= 5, "calls of a complete read: %d", end);
    CHECK(open_failing(album, end, ENOENT) && lib.count == 2 && !lib.truncated,
          "end of folder reported with ENOENT: complete, not marked");
    CHECK(open_failing(album, end, 0) && lib.count == 2 && !lib.truncated, "end of folder without errno");
    CHECK(open_failing(album, end, EIO) && lib.count == 2 && lib.truncated && sorted_tracks(album),
          "read error where the end would be: marked, both tracks kept");
    for (int k = 1; k < end; k++)
    {
        CHECK(open_failing(album, k, EIO) && lib.truncated && lib.count <= 2 && lib.count < k &&
              sorted_tracks(album) && !strcmp(lib.cwd, album), "read error at entry %d: %d listed", k, lib.count);
        CHECK(lib_total() == lib.count && lib.cursor == 0, "list after the error at entry %d", k);
    }
    CHECK(open_failing(album, 1, EIO) && lib.count == 0 && lib.truncated, "nothing read: empty, marked");
    CHECK(open_failing(album, 2, ENOMEM) && lib.truncated, "no memory in the driver: marked");
    CHECK(open_failing(LIB_ROOT, 2, EIO) && lib.truncated && lib.virt == 3 && lib_total() <= 4,
          "read error in the root: its fixed rows stay");
    CHECK(open_failing(album, 0, 0) && lib.count == 2 && !lib.truncated, "next read is complete again");

    // A large folder that fails after 1000 entries, with a list on screen:
    // what was read is shown sorted, the audio pump ran all the time and the
    // progress display ends.
    nreports = pumps = 0;
    valid_during = true;
    CHECK(open_failing("fat:/Big", 1001, EIO), "big folder with a read error");
    CHECK(lib.truncated && lib.count > 900 && lib.count <= 1000 && sorted_tracks("fat:/Big/"),
          "partial big folder: %d entries", lib.count);
    CHECK(pumps >= 60 && nreports >= 60 && reports[0] == 1 && valid_during &&
          reports[(nreports < 512 ? nreports : 512) - 1] == 0, "pump and progress: %d / %d", pumps, nreports);
    lib_set_cursor(lib.count - 1);
    ui_row_t row;
    char buf[128];
    lib_row(lib.cursor, &row, buf, "");
    CHECK(row.kind == UI_ROW_MP3 && row.name == lib.entries[lib.count - 1].name, "last row of the partial list");

    // A resume point in a folder that could not be read to its entry is
    // not found; nothing else is taken in its place.
    dir_calls = 0;
    dir_fail_at = 1;
    dir_fail_errno = EIO;
    CHECK(!lib_open_at(album, "02 b.flac", false), "entry behind a read error");
    dir_fail_at = 0;
    CHECK(lib_open_at(album, "02 b.flac", false) && lib.cursor == 1 && !lib.truncated, "entry after a clean read");
    lib_init(pump, progress);
}

// --- settings.c + library.c: resume point ---------------------------------------------
#define LEVEL "단계 한글 폴더 이름을 길게 지었습니다/"      // 54 bytes
static const char DEEP1[] = "01 깊은 곳 첫째 곡.mp3", DEEP2[] = "02 깊은 곳 둘째 곡.mp3";

// "fat:/Deep/" and 'levels' nested folders with Korean names, 55 bytes each.
static size_t deep_dir(char *out, size_t size, int levels)
{
    size_t n = (size_t)snprintf(out, size, "%sDeep/", LIB_ROOT);
    for (int i = 0; i < levels && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, "%d" LEVEL, i + 1);
    return n;
}

static bool point_is(const char *dir, const char *name, bool favorites)
{
    const char *d = NULL, *n = NULL;
    bool f = !favorites;
    return settings_resume_get(&d, &n, &f) && !strcmp(d, dir) && !strcmp(n, name) && f == favorites;
}

static bool no_point(void)
{
    const char *d, *n;
    bool f;
    return !settings_resume_get(&d, &n, &f);
}

// One-copy settings file with the record 's' (checksum added) as its only
// content, then a restart.
static void restart_with(settings_t s)
{
    s.check = fnv(&s);
    put(SETTINGS_FILE, &s, sizeof(s));
    settings_load();
}

// A record as the build before the joined form wrote it: strcpy() into two
// fields that still hold the tail of an earlier, longer point.
static settings_t old_record(const settings_t *base, const char *dir, const char *name, uint32_t ms)
{
    settings_t s = *base;
    memset(s.resume_dir, 'q', sizeof(s.resume_dir));
    memset(s.resume_name, 'q', sizeof(s.resume_name));
    strcpy(s.resume_dir, dir);
    strcpy(s.resume_name, name);
    s.resume_list = strchr(name, '/') != NULL;
    s.resume_ms = ms;
    return s;
}

static settings_t joined_record(const settings_t *base, int list, const char *path)
{
    settings_t s = *base;
    memset(s.resume_path, 0, sizeof(s.resume_path));
    memcpy(s.resume_path, path, strlen(path));
    s.resume_list = (uint8_t)list;
    s.resume_ms = 4321;
    return s;
}

static void resume_points(void)
{
    static const char album[] = LIB_ROOT "Music/Album/", odd[] = "01 A..B.mp3";
    static const char fav[] = "Music/Album/02 둘째..곡.flac";
    static char dir[1024], name[1024], path[2048];
    uint8_t raw[4096];
    lib_card_ok = true;
    lib_init(pump, progress);
    wipe_settings_dir();
    settings_load();
    CHECK(no_point(), "new record: no resume point");
    settings.volume = 17;
    settings_t base = settings;         // defaults, volume 17, no point

    // Ordinary points keep the two 256-byte fields, byte for byte.
    CHECK(settings_resume_set(album, odd, 1500) && settings.resume_list == RESUME_LIST_FOLDER &&
          !strcmp(settings.resume_dir, album) && !strcmp(settings.resume_name, odd) &&
          settings.resume_ms == 1500 && point_is(album, odd, false), "folder point in the split form");
    CHECK(settings_save() && get(SETTINGS_FILE, raw, sizeof(raw)) == sizeof(settings_t) && raw[17] == 0 &&
          !strcmp((char *)raw + 24, album) && !strcmp((char *)raw + 280, odd), "split form on the card");
    CHECK(settings_resume_set(album, odd, 1500) && !settings_dirty(), "same point again: nothing to write");
    CHECK(settings_resume_set(LIB_ROOT, fav, 7) && settings.resume_list == RESUME_LIST_FAVORITES &&
          !strcmp(settings.resume_dir, LIB_ROOT) && !strcmp(settings.resume_name, fav) &&
          point_is(LIB_ROOT, fav, true), "favourite point in the split form");
    CHECK(settings_save() && get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t) &&
          raw[1024 + 17] == 1 && !strcmp((char *)raw + 1024 + 280, fav), "second copy, same size and step");
    settings_load();
    CHECK(point_is(LIB_ROOT, fav, true) && settings.resume_ms == 7, "split form after a restart");
    CHECK(settings_resume_set(LIB_ROOT, "root song.mp3", 0) && point_is(LIB_ROOT, "root song.mp3", false),
          "file in the root folder");

    // Records of the earlier build, with stale bytes behind the strings.
    restart_with(old_record(&base, album, odd, 99000));
    CHECK(settings.volume == 17 && settings.resume_ms == 99000 && point_is(album, odd, false), "old folder record");
    restart_with(old_record(&base, LIB_ROOT, fav, 5));
    CHECK(point_is(LIB_ROOT, fav, true), "old favourite record");
    memset(dir, 'd', 255);
    memcpy(dir, LIB_ROOT, strlen(LIB_ROOT));
    dir[254] = '/';
    dir[255] = 0;
    memset(name, 'n', 255);
    strcpy(name + 251, ".mp3");
    restart_with(old_record(&base, dir, name, 1));
    CHECK(strlen(dir) == 255 && strlen(name) == 255 && point_is(dir, name, false), "old record with both fields full");
    CHECK(settings_resume_set(album, odd, 2) && settings_save() && settings.resume_dir[100] == 0 &&
          get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t), "next save after an old record");

    // Nested Korean folders: the folder alone is longer than its field.
    size_t dn = deep_dir(dir, sizeof(dir), 5);
    snprintf(path, sizeof(path), "%s%s", dir, DEEP2);
    CHECK(dn == strlen(dir) && dn >= 256 && strlen(path) <= RESUME_PATH_MAX, "deep folder: %zu bytes", dn);
    CHECK(settings_resume_set(dir, DEEP2, 61000) && settings.resume_list == RESUME_LIST_FOLDER_LONG &&
          !strcmp(settings.resume_path, path) && settings.resume_ms == 61000 && point_is(dir, DEEP2, false),
          "deep folder point in the joined form");
    CHECK(settings_save() && get(SETTINGS_FILE, raw, sizeof(raw)) == 1024 + sizeof(settings_t),
          "joined form: same record size and step");
    settings_load();
    CHECK(settings.resume_list == RESUME_LIST_FOLDER_LONG && settings.volume == 17 && settings.resume_ms == 61000 &&
          point_is(dir, DEEP2, false), "deep folder point after a restart");
    // The same track as a favourite: its path below the root is the name.
    const char *rel = path + strlen(LIB_ROOT);
    CHECK(strlen(rel) >= 256 && settings_resume_set(LIB_ROOT, rel, 62000) &&
          settings.resume_list == RESUME_LIST_FAVORITES_LONG && !strcmp(settings.resume_path, path) &&
          point_is(LIB_ROOT, rel, true), "long favourite in the joined form (%zu bytes)", strlen(rel));
    CHECK(settings_save(), "save the long favourite");
    settings_load();
    CHECK(point_is(LIB_ROOT, rel, true) && settings.resume_ms == 62000, "long favourite after a restart");
    // A name longer than its field in a short folder.
    name[0] = 0;
    for (int i = 0; i < 90; i++)
        strcat(name, "긴");
    strcat(name, ".mp3");
    CHECK(strlen(name) == 274 && settings_resume_set(album, name, 3) &&
          settings.resume_list == RESUME_LIST_FOLDER_LONG && point_is(album, name, false), "long name");
    CHECK(settings_resume_set(album, odd, 4) && settings.resume_list == RESUME_LIST_FOLDER &&
          settings.resume_name[sizeof(odd)] == 0 && point_is(album, odd, false), "back to the split form, no leftovers");

    // Every length around the field size, up to the longest path.
    for (int d = 250; d <= 262; d++)
    {
        for (int n = 248; n <= 262; n++)
        {
            memset(dir, 'd', (size_t)d);
            memcpy(dir, LIB_ROOT, strlen(LIB_ROOT));
            dir[d - 1] = '/';
            dir[d] = 0;
            memset(name, 'n', (size_t)n);
            strcpy(name + n - 4, ".mp3");
            bool fits = d + n <= RESUME_PATH_MAX, split = d < 256 && n < 256;
            bool ok = settings_resume_set(dir, name, 9);
            CHECK(ok == fits, "%d + %d bytes: %d", d, n, ok);
            if (!fits)
            {
                CHECK(no_point() && !settings.resume_path[0] && !settings.resume_name[0] && !settings.resume_ms,
                      "%d + %d bytes: no point left", d, n);
                continue;
            }
            CHECK(settings.resume_list == (split ? RESUME_LIST_FOLDER : RESUME_LIST_FOLDER_LONG) &&
                  point_is(dir, name, false), "%d + %d bytes come back", d, n);
            CHECK(settings_save(), "%d + %d bytes saved", d, n);
            settings_load();
            CHECK(point_is(dir, name, false), "%d + %d bytes after a restart", d, n);
        }
    }

    // A track that cannot be stored removes the point of the one before it,
    // on the card too.
    CHECK(settings_resume_set(album, odd, 1234) && settings_save(), "point of the earlier track");
    deep_dir(dir, sizeof(dir), 9);      // 505 bytes: with the name beyond the limit
    CHECK(strlen(dir) + strlen(DEEP2) > RESUME_PATH_MAX && !settings_resume_set(dir, DEEP2, 5) && no_point() &&
          settings_dirty() && settings_save(), "path beyond the limit is refused");
    settings_load();
    CHECK(no_point() && settings.resume_ms == 0 && settings.volume == 17, "the earlier track does not come back");
    static const char *const refused[][2] = {
        { "nitro:/Music/", "a.mp3" }, { "sd:/", "a.mp3" }, { "fat:", "a.mp3" }, { "", "a.mp3" },
        { LIB_ROOT "Music", "a.mp3" }, { LIB_ROOT "Music/../", "a.mp3" }, { LIB_ROOT "./", "a.mp3" },
        { LIB_ROOT "/", "a.mp3" }, { LIB_ROOT "Music//Album/", "a.mp3" }, { LIB_ROOT "Music/", "" },
        { LIB_ROOT "Music/", ".." }, { LIB_ROOT "Music/", "a?.mp3" }, { LIB_ROOT "Music/", "x/y.mp3" },
        { LIB_ROOT, "a/../b.mp3" }, { LIB_ROOT, "a//b.mp3" }, { LIB_ROOT, "/a.mp3" }, { LIB_ROOT, "a/" },
        { LIB_ROOT "Music/", "\xEA\xB0.mp3" }, { LIB_ROOT "\xED\xA0\x80/", "a.mp3" },
        { LIB_ROOT "Mu\x01sic/", "a.mp3" }, { LIB_ROOT "Music\\", "a.mp3" },
    };
    for (unsigned i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
    {
        CHECK(settings_resume_set(album, odd, 1), "point before case %u", i);
        CHECK(!settings_resume_set(refused[i][0], refused[i][1], 1) && no_point(), "accepted: '%s' + '%s'",
              refused[i][0], refused[i][1]);
    }

    // Records with a matching checksum that this player would not write.
    // Unusable structure: the copy is ignored like any damaged one.
    settings_t bad = joined_record(&base, RESUME_LIST_FOLDER_LONG, "");
    memset(bad.resume_path, 'x', sizeof(bad.resume_path));
    restart_with(bad);
    CHECK(settings.volume == 24 && no_point(), "joined path without an end: copy ignored");
    restart_with(joined_record(&base, RESUME_LISTS, LIB_ROOT "Music/a.mp3"));
    CHECK(settings.volume == 24 && no_point(), "unknown list value: copy ignored");
    bad = old_record(&base, album, odd, 1);
    memset(bad.resume_dir, 'x', sizeof(bad.resume_dir));
    restart_with(bad);
    CHECK(settings.volume == 24 && no_point(), "split folder without an end: copy ignored");
    // Unusable point: the settings load, nothing is resumed.
    static const struct { int list; const char *path; } joined[] = {
        { RESUME_LIST_FOLDER_LONG, LIB_ROOT "../secret/a.mp3" }, { RESUME_LIST_FOLDER_LONG, "sd:/Music/a.mp3" },
        { RESUME_LIST_FOLDER_LONG, "a.mp3" }, { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music/" },
        { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music//a.mp3" }, { RESUME_LIST_FOLDER_LONG, "/a.mp3" },
        { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music/./a.mp3" }, { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music/.." },
        { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music/\xEA\xB0/a.mp3" }, { RESUME_LIST_FOLDER_LONG, "" },
        { RESUME_LIST_FOLDER_LONG, LIB_ROOT "Music/a\xEA\xB0" },
        { RESUME_LIST_FAVORITES_LONG, LIB_ROOT }, { RESUME_LIST_FAVORITES_LONG, "fat" },
        { RESUME_LIST_FAVORITES_LONG, "" }, { RESUME_LIST_FAVORITES_LONG, LIB_ROOT "Music/../a.mp3" },
        { RESUME_LIST_FAVORITES_LONG, "nitro:/Music/a.mp3" }, { RESUME_LIST_FAVORITES_LONG, LIB_ROOT "Music/" },
        { RESUME_LIST_FAVORITES_LONG, "fat:\\Music/a.mp3" },
    };
    for (unsigned i = 0; i < sizeof(joined) / sizeof(joined[0]); i++)
    {
        restart_with(joined_record(&base, joined[i].list, joined[i].path));
        CHECK(settings.volume == 17 && no_point(), "joined %d '%s'", joined[i].list, joined[i].path);
    }
    static const char *const split[][2] = {
        { LIB_ROOT "Music/../", "a.mp3" }, { LIB_ROOT "Music/", "sub/a.mp3" }, { LIB_ROOT "Music", "a.mp3" },
        { "", "a.mp3" }, { LIB_ROOT "Music/", "" }, { "nitro:/", "a.mp3" }, { LIB_ROOT "Music/", ".." },
        { "/", "a.mp3" }, { LIB_ROOT "Music/", "\xEA\xB0\x80\xEA.mp3" },
    };
    for (unsigned i = 0; i < sizeof(split) / sizeof(split[0]); i++)
    {
        bad = old_record(&base, split[i][0], split[i][1], 1);
        bad.resume_list = RESUME_LIST_FOLDER;
        restart_with(bad);
        CHECK(settings.volume == 17 && no_point(), "split '%s' + '%s'", split[i][0], split[i][1]);
    }
    bad = old_record(&base, album, "x/a.mp3", 1);       // favourites start at the root
    restart_with(bad);
    CHECK(bad.resume_list == RESUME_LIST_FAVORITES && settings.volume == 17 && no_point(), "favourite below a folder");
    // A joined path that would have fit the fields is still read correctly.
    restart_with(joined_record(&base, RESUME_LIST_FOLDER_LONG, F1));
    CHECK(point_is(album, odd, false) && settings.resume_ms == 4321, "short joined folder point");
    restart_with(joined_record(&base, RESUME_LIST_FAVORITES_LONG, F1));
    CHECK(point_is(LIB_ROOT, F1 + strlen(LIB_ROOT), true), "short joined favourite point");
    CHECK(settings_resume_set(album, odd, 1) && settings_save(), "save over a crafted record");
    settings_load();
    CHECK(point_is(album, odd, false), "point after that save");

    // The newest copy holds a joined point and is torn or cut short: the
    // complete copy before it loads, with its own point.
    wipe_settings_dir();
    settings_load();
    dn = deep_dir(dir, sizeof(dir), 5);
    CHECK(settings_resume_set(album, odd, 111) && settings_save(), "first copy");
    CHECK(settings_resume_set(dir, DEEP2, 222) && settings_save(), "second copy");
    size_t size = get(SETTINGS_FILE, raw, sizeof(raw));
    CHECK(size == 1024 + sizeof(settings_t) && raw[1024 + 17] == RESUME_LIST_FOLDER_LONG, "joined point in the second copy");
    settings_load();
    CHECK(point_is(dir, DEEP2, false) && settings.resume_ms == 222, "newest copy");
    for (int cut = 0; cut < 2; cut++)
    {
        uint8_t torn[4096];
        memcpy(torn, raw, size);
        memset(torn + 1024 + 300, 0xFF, 200);           // inside the joined path
        put(SETTINGS_FILE, torn, cut ? 1024 + 300 : size);
        settings_load();
        CHECK(point_is(album, odd, false) && settings.resume_ms == 111, "%s newest copy: the one before it loads",
              cut ? "incomplete" : "torn");
        CHECK(settings_resume_set(dir, DEEP1, 333) && settings_save(), "save over the damaged copy");
        settings_load();
        CHECK(point_is(dir, DEEP1, false) && settings.resume_ms == 333, "joined point over the damaged copy");
    }

    // On the card: the list of the point opens with the cursor on that file.
    char *p = dir + strlen(LIB_ROOT);
    for (char *slash; (slash = strchr(p, '/')); p = slash + 1)
    {
        *slash = 0;
        mkdir(dir, 0777);
        *slash = '/';
    }
    snprintf(path, sizeof(path), "%s%s", dir, DEEP1);
    touch(path);
    snprintf(path, sizeof(path), "%s%s", dir, DEEP2);
    touch(path);
    snprintf(name, sizeof(name), "%sDeep/%s", LIB_ROOT, DEEP2);        // same name higher up
    touch(name);
    const char *d, *n;
    bool f;
    CHECK(present(path) && settings_resume_set(dir, DEEP2, 444) && settings_save(), "deep point");
    settings_load();
    CHECK(settings_resume_get(&d, &n, &f) && !f && lib_open_at(d, n, f), "deep point opens its folder");
    CHECK(lib.kind == LIST_FOLDER && !strcmp(lib.cwd, dir) && lib.count == 2 && lib.cursor == 1 &&
          !strcmp(lib.entries[lib.cursor].name, DEEP2) && !lib.truncated, "cursor on the deep track: %s", lib.cwd);
    set_favorites(NULL, 0);
    CHECK(fav_toggle(path) == 1 && fav_toggle(F1) == 1 && fav_save(), "long favourite");
    fav_load();
    CHECK(fav_count() == 2 && fav_contains(path), "long favourite after a restart");
    CHECK(settings_resume_set(LIB_ROOT, rel, 555) && settings_save(), "long favourite point");
    settings_load();
    CHECK(settings_resume_get(&d, &n, &f) && f && lib_open_at(d, n, f), "long favourite point opens the favourites");
    CHECK(lib.kind == LIST_FAVORITES && lib.count == 2 && !strcmp(lib.entries[lib.cursor].name, rel),
          "cursor on the long favourite: %d", lib.cursor);
    // The entry is gone: not found, and no other row stands in for it.
    CHECK(fav_toggle(path) == 0 && !lib_open_at(d, n, f) && lib.count == 1, "favourite removed");
    CHECK(settings_resume_set(dir, DEEP2, 666) && settings_resume_get(&d, &n, &f), "deep point again");
    unlink(path);
    CHECK(!lib_open_at(d, n, f) && lib.count == 1 && !strcmp(lib.cwd, dir), "track removed from its folder");
    snprintf(path, sizeof(path), "%s%s", dir, DEEP1);
    unlink(path);
    CHECK(!lib_open_at(d, n, f) && lib.count == 0, "folder emptied");
    uint32_t serial = lib.serial;
    rmdir(dir);
    CHECK(!lib_open_at(d, n, f) && lib.serial == serial, "folder removed: the list stays");
    lib_card_ok = false;
    CHECK(!lib_open_at(d, n, f), "no card");
    lib_card_ok = true;
    lib_init(pump, progress);
    set_favorites(NULL, 0);
    wipe_settings_dir();
}

int main(void)
{
    char dir[] = "/tmp/dsmusic-ntr-core.XXXXXX";
    if (!mkdtemp(dir) || chdir(dir) || mkdir("fat:", 0777))
    {
        perror("work folder");
        return 2;
    }
    lang_set(0);
    utf8();
    scroll();
    fav_paths();
    settings_file();
    favorites();
    folders();
    read_errors();
    resume_points();
    if (chdir("/") == 0)
    {
        char cmd[80];
        snprintf(cmd, sizeof(cmd), "rm -rf -- '%s'", dir);
        if (system(cmd)) failures++;
    }
    printf(failures ? "%d core host check(s) failed\n" : "core host checks passed\n", failures);
    return failures != 0;
}
