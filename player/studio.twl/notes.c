#include "notes.h"
#include "storage.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MONTHS = 240, INI_MAX = 256 * 1024, FULL = 384 };
#define TRASH "Trash"
#define UNDATED "undated"

static char root[16];
static note_rec_t *list;
static int count, room;
static char *pool;
static uint32_t pool_used, pool_room;
static char months[MONTHS][8];
static int month_count, month_next;
// The one month.ini that is being changed: read, edited in memory, written once.
static char *ini, ini_path[FULL], ini_month[8];
static size_t ini_size;

static const char *const kinds[NOTE_KINDS] = {"memo", "sticky", "paint", "diary", "flip", "voice", "photo", "file"};
static const char *const pins[PIN_KINDS] = {"", "song", "page", "photo", "list", "home", "cover"};

// ---------------------------------------------------------------------------
// Dates

int notes_days(int y, int m)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && !(y % 4) && (y % 100 || !(y % 400)) ? 29 : days[(m - 1) % 12];
}

static int32_t day_number(int y, int m, int d)     // since 2000-01-01
{
    if (m < 3) { y--; m += 12; }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 730426;
}

uint32_t notes_minutes(int y, int m, int d, int h, int min)
{
    // A console with an empty clock battery starts at 2000.
    if (y < 2005 || y > 2199 || m < 1 || m > 12 || d < 1 || d > notes_days(y, m) || h < 0 || h > 23 || min < 0 ||
        min > 59) return 0;
    return (uint32_t)day_number(y, m, d) * 1440 + h * 60 + min;
}

void notes_date(uint32_t t, int *y, int *m, int *d, int *h, int *min)
{
    *min = t % 60;
    *h = t / 60 % 24;
    int32_t left = t / 1440;
    int year = 2000, month = 1;
    for (;; year++)
    {
        int n = notes_days(year, 2) == 29 ? 366 : 365;
        if (left < n) break;
        left -= n;
    }
    for (; left >= notes_days(year, month); month++) left -= notes_days(year, month);
    *y = year; *m = month; *d = left + 1;
}

int notes_weekday(int y, int m, int d) { return ((day_number(y, m, d) + 6) % 7 + 7) % 7; }

// ---------------------------------------------------------------------------
// Names

uint32_t notes_hash(const char *path)
{
    // FAT names ignore ASCII case.
    uint32_t h = 2166136261u;
    if (!path || !*path) return 0;
    for (; *path; path++)
    {
        uint8_t c = *path;
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c == '\\') c = '/';
        h = (h ^ c) * 16777619u;
    }
    return h ? h : 1;
}

uint32_t notes_tag(const char *title, const char *artist, uint32_t seconds)
{
    if (!title || !*title) return 0;
    uint32_t h = notes_hash(title), a = artist && *artist ? notes_hash(artist) : 7;
    h = (h * 31 ^ a) * 16777619u ^ seconds;
    return h ? h : 1;
}

static void full(char *out, const char *file) { snprintf(out, FULL, "%s" DRAWER "%s", root, file); }

static const char *base(const char *file)
{
    const char *s = strrchr(file, '/');
    return s ? s + 1 : file;
}

static int digits(const char *s, int n)
{
    int v = 0;
    while (n--)
    {
        if (*s < '0' || *s > '9') return -1;
        v = v * 10 + *s++ - '0';
    }
    return v;
}

static uint32_t date_of(const char *file)
{
    // "2026-12/1223-2114"
    if (strlen(file) < 17 || file[4] != '-' || file[7] != '/' || file[12] != '-') return 0;
    int y = digits(file, 4), m = digits(file + 5, 2), m2 = digits(file + 8, 2), d = digits(file + 10, 2);
    int h = digits(file + 13, 2), n = digits(file + 15, 2);
    return y > 0 && m == m2 && m > 0 && d > 0 && h >= 0 && n >= 0 ? notes_minutes(y, m, d, h, n) : 0;
}

static int kind_of(const char *file)
{
    const char *dot = strrchr(base(file), '.');
    if (!dot) return NOTE_OTHER;
    static const struct { const char *name; uint8_t kind; } ends[] = {
        {".txt", NOTE_TEXT}, {".md", NOTE_TEXT}, {".png", NOTE_PAINT}, {".gif", NOTE_FLIP}, {".wav", NOTE_VOICE},
        {".jpg", NOTE_PHOTO}, {".jpeg", NOTE_PHOTO}
    };
    for (unsigned i = 0; i < sizeof(ends) / sizeof(*ends); i++) if (!strcasecmp(dot, ends[i].name)) return ends[i].kind;
    return NOTE_OTHER;
}

// A diary page keeps its words, a flipbook its sound, a memo its photo, in a
// second file of the same name. That one goes wherever the first goes and is
// not listed.
static const char *second(int kind) { return kind == NOTE_DIARY ? ".txt" : kind == NOTE_FLIP ? ".wav" : kind == NOTE_TEXT ? "-p.jpg" : NULL; }

static bool second_name(const char *file, int kind, char out[NOTE_PATH])
{
    const char *end = second(kind), *dot = strrchr(base(file), '.');
    int n = dot ? (int)(dot - file) : (int)strlen(file);
    return end && snprintf(out, NOTE_PATH, "%.*s%s", n, file, end) < NOTE_PATH;
}

// ---------------------------------------------------------------------------
// The list

const char *notes_root(void) { return root; }
int notes_count(void) { return count; }
const note_rec_t *notes_at(int i) { return (unsigned)i < (unsigned)count ? &list[i] : NULL; }
const char *notes_name(const note_rec_t *r) { return pool + r->name; }
bool notes_ready(void) { return *root && month_next >= month_count; }
void notes_path(const note_rec_t *r, char *out, size_t size) { snprintf(out, size, "%s" DRAWER "%s", root, notes_name(r)); }

void notes_close(void)
{
    free(list);
    free(pool);
    free(ini);
    list = NULL;
    pool = ini = NULL;
    count = room = month_count = month_next = 0;
    pool_used = pool_room = 0;
    root[0] = 0;
}

int notes_find(const char *file)
{
    for (int i = 0; i < count; i++) if (!strcasecmp(notes_name(&list[i]), file)) return i;
    return -1;
}

static bool trashed(const char *file) { return !strncasecmp(file, TRASH "/", sizeof(TRASH)); }

// Newest first; files without a date after those, the trash last.
static int order(const note_rec_t *a, const note_rec_t *b)
{
    int ta = a->flags & NOTE_TRASHED, tb = b->flags & NOTE_TRASHED;
    if (ta != tb) return ta - tb;
    if (a->date != b->date) return a->date < b->date ? 1 : -1;
    return strcasecmp(notes_name(b), notes_name(a));
}

static note_rec_t *insert(const char *file, uint32_t date)
{
    size_t n = strlen(file) + 1;
    if (count >= NOTES_MAX || n > NOTE_PATH) return NULL;
    if (count == room)
    {
        int more = room ? room * 2 : 64;
        note_rec_t *p = realloc(list, more * sizeof(*p));
        if (!p) return NULL;
        list = p;
        room = more;
    }
    if (pool_used + n > pool_room)
    {
        uint32_t more = pool_room ? pool_room * 2 : 2048;
        char *p = realloc(pool, more);
        if (!p) return NULL;
        pool = p;
        pool_room = more;
    }
    memcpy(pool + pool_used, file, n);
    note_rec_t r = {.at = TIME_UNKNOWN, .date = date, .name = pool_used, .kind = kind_of(file),
                    .flags = trashed(file) ? NOTE_TRASHED : 0};
    pool_used += n;
    int lo = 0, hi = count;
    while (lo < hi)
    {
        int mid = (lo + hi) / 2;
        if (order(&list[mid], &r) < 0) lo = mid + 1; else hi = mid;
    }
    memmove(list + lo + 1, list + lo, (count - lo) * sizeof(r));
    list[lo] = r;
    count++;
    return &list[lo];
}

void notes_forget(const char *file)
{
    int i = notes_find(file);
    if (i < 0) return;
    memmove(list + i, list + i + 1, (--count - i) * sizeof(*list));
}

int notes_pinned(uint32_t song, uint32_t tag, int out[], int max)
{
    int n = 0;
    if (!song) return 0;
    for (int i = 0; i < count && n < max; i++)
        if (list[i].song == song && list[i].pin && list[i].pin != PIN_COVER && !(list[i].flags & NOTE_TRASHED)) out[n++] = i;
    if (n || !tag) return n;
    // The file was moved or renamed: the same title, artist and length.
    for (int i = 0; i < count && n < max; i++)
        if (list[i].tag == tag && list[i].pin == PIN_SONG && !(list[i].flags & NOTE_TRASHED)) out[n++] = i;
    return n;
}

int notes_cover(uint32_t song, uint32_t tag, uint32_t folder)
{
    int of_folder = -1, moved = -1;
    for (int i = 0; i < count; i++)
    {
        const note_rec_t *r = &list[i];
        if (r->pin != PIN_COVER || (r->flags & NOTE_TRASHED)) continue;
        if (r->song == song && song) return i;
        if (r->tag == tag && tag && moved < 0) moved = i;
        if (r->song == folder && folder && of_folder < 0) of_folder = i;
    }
    return moved >= 0 ? moved : of_folder;
}

// ---------------------------------------------------------------------------
// month.ini

typedef struct { const char *p, *end; } text_t;
typedef struct { const char *start, *key, *value; int key_n, value_n; bool section; } line_t;

static bool next_line(text_t *t, line_t *l)
{
    while (t->p < t->end)
    {
        const char *s = t->p, *e = memchr(s, '\n', t->end - s);
        t->p = e ? e + 1 : t->end;
        if (!e) e = t->end;
        l->start = s;
        if (e - s >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) s += 3;
        while (e > s && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) e--;
        while (s < e && (*s == ' ' || *s == '\t')) s++;
        if (s == e || *s == ';' || *s == '#') continue;
        if (*s == '[')
        {
            const char *close = e - 1;
            if (*close != ']') continue;
            l->section = true;
            l->key = s + 1;
            l->key_n = close - s - 1;
            return true;
        }
        const char *q = memchr(s, '=', e - s);
        if (!q) continue;
        l->section = false;
        l->key = s;
        l->key_n = q - s;
        l->value = q + 1;
        while (l->key_n && s[l->key_n - 1] == ' ') l->key_n--;
        while (l->value < e && *l->value == ' ') l->value++;
        l->value_n = e - l->value;
        return true;
    }
    return false;
}

static bool is(const line_t *l, const char *key) { return (int)strlen(key) == l->key_n && !strncasecmp(l->key, key, l->key_n); }

static void copy(char *out, size_t size, const char *s, int n)
{
    if (n >= (int)size)
    {
        // Never cut a character in half.
        n = size - 1;
        while (n && ((uint8_t)s[n] & 0xc0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

static uint32_t number(const line_t *l)
{
    uint32_t v = 0;
    for (int i = 0; i < l->value_n && l->value[i] >= '0' && l->value[i] <= '9' && v < 400000000u; i++)
        v = v * 10 + l->value[i] - '0';
    return v;
}

static int word(const line_t *l, const char *const *words, int n)
{
    for (int i = 0; i < n; i++)
        if (*words[i] && (int)strlen(words[i]) == l->value_n && !strncasecmp(words[i], l->value, l->value_n)) return i;
    return -1;
}

static void field(note_t *n, const line_t *l)
{
    int v;
    if (is(l, "kind")) { if ((v = word(l, kinds, NOTE_KINDS)) >= 0) n->kind = v; }
    else if (is(l, "pin")) { if ((v = word(l, pins, PIN_KINDS)) >= 0) n->pin = v; }
    else if (is(l, "color")) n->color = number(l) % 8;
    else if (is(l, "weather")) n->weather = number(l) % 8;
    else if (is(l, "at")) n->at = number(l);
    else if (is(l, "len")) n->len = number(l);
    else if (is(l, "song")) copy(n->song, sizeof(n->song), l->value, l->value_n);
    else if (is(l, "title")) copy(n->title, sizeof(n->title), l->value, l->value_n);
    else if (is(l, "artist")) copy(n->artist, sizeof(n->artist), l->value, l->value_n);
    else if (is(l, "from")) copy(n->from, sizeof(n->from), l->value, l->value_n);
    else if ((is(l, "date") || is(l, "deleted")) && l->value_n >= 16)
    {
        const char *s = l->value;
        uint32_t t = notes_minutes(digits(s, 4), digits(s + 5, 2), digits(s + 8, 2), digits(s + 11, 2), digits(s + 14, 2));
        if (t) *(l->key_n == 4 ? &n->date : &n->gone) = t;
    }
}

static void clear(note_t *n, const char *file)
{
    memset(n, 0, sizeof(*n));
    snprintf(n->file, sizeof(n->file), "%s", file);
    n->kind = kind_of(file);
    n->at = TIME_UNKNOWN;
    n->date = date_of(file);
}

static void apply(note_rec_t *r, const note_t *n)
{
    r->song = notes_hash(n->song);
    r->tag = notes_tag(n->title, n->artist, n->len);
    r->at = n->at;
    r->kind = n->kind;
    r->pin = n->pin;
    r->color = n->color;
}

static void month_of(const char *file, char out[8])
{
    const char *s = strchr(file, '/');
    size_t n = s ? s - file : 0;
    if (n > 7) n = 7;
    memcpy(out, file, n);
    out[n] = 0;
}

static char *load_ini(const char *month, size_t *size)
{
    static char path[FULL];
    char file[24];
    snprintf(file, sizeof(file), "%s/month.ini", month);
    full(path, file);
    store_recover(path);
    char *text = store_read_file(path, INI_MAX, size);
    if (!text) *size = 0;
    return text;
}

static bool add_text(char *out, size_t cap, size_t *at, const char *key, const char *value)
{
    if (!*value) return true;
    int n = snprintf(out + *at, cap - *at, "%s=", key);
    if (n < 0 || *at + n + strlen(value) + 2 > cap) return false;
    *at += n;
    // One value is one line, whatever a tag contains.
    for (; *value; value++) out[(*at)++] = (uint8_t)*value < 32 ? ' ' : *value;
    out[(*at)++] = '\n';
    return true;
}

static bool ini_open(const char *month)
{
    struct stat st;
    char file[24];
    if (ini) return false;
    snprintf(ini_month, sizeof(ini_month), "%s", month);
    snprintf(file, sizeof(file), "%s/month.ini", month);
    full(ini_path, file);
    ini = load_ini(month, &ini_size);
    // An unreadable list is not an empty list.
    if (!ini && stat(ini_path, &st)) ini = malloc(1);
    return ini != NULL;
}

// Takes the section of old out and, with a note, puts it in again at the end.
static bool ini_edit(const char *old, const note_t *note)
{
    const size_t cap = ini_size + 1200;
    char *out = realloc(ini, cap);
    if (!out) return false;
    ini = out;
    text_t t = {out, out + ini_size};
    line_t l;
    const char *from = out;
    size_t at = 0;
    bool cut = false, ok = true;
    // from: start of the text to keep. cut: inside the section to drop. What
    // is kept moves up, never past the line that was read last.
    while (next_line(&t, &l))
    {
        if (!l.section) continue;
        if (cut) from = l.start;
        bool hit = (int)strlen(base(old)) == l.key_n && !strncasecmp(l.key, base(old), l.key_n);
        if (hit && !cut) { memmove(out + at, from, l.start - from); at += l.start - from; }
        cut = hit;
    }
    if (!cut) { memmove(out + at, from, out + ini_size - from); at += out + ini_size - from; }
    while (at && (out[at - 1] == '\n' || out[at - 1] == '\r')) at--;
    if (at) out[at++] = '\n';
    if (note)
    {
        char v[24];
        int y, m, d, h, n;
        at += snprintf(out + at, cap - at, "%s[%s]\n", at ? "\n" : "", base(note->file));
        ok = add_text(out, cap, &at, "kind", kinds[note->kind % NOTE_KINDS]);
        for (int i = 0; i < 2; i++)
        {
            uint32_t t = i ? note->gone : note->date;
            if (!t) continue;
            notes_date(t, &y, &m, &d, &h, &n);
            snprintf(v, sizeof(v), "%04d-%02d-%02d %02d:%02d", y % 10000, m % 100, d % 100, h % 100, n % 100);
            ok = ok && add_text(out, cap, &at, i ? "deleted" : "date", v);
        }
        ok = ok && add_text(out, cap, &at, "pin", pins[note->pin % PIN_KINDS]);
        if (note->at != TIME_UNKNOWN)
        {
            snprintf(v, sizeof(v), "%lu", (unsigned long)note->at);
            ok = ok && add_text(out, cap, &at, "at", v);
        }
        if (note->color) { snprintf(v, sizeof(v), "%u", note->color); ok = ok && add_text(out, cap, &at, "color", v); }
        if (note->weather) { snprintf(v, sizeof(v), "%u", note->weather); ok = ok && add_text(out, cap, &at, "weather", v); }
        ok = ok && add_text(out, cap, &at, "song", note->song) && add_text(out, cap, &at, "title", note->title) &&
             add_text(out, cap, &at, "artist", note->artist);
        if (note->len)
        {
            snprintf(v, sizeof(v), "%lu", (unsigned long)note->len);
            ok = ok && add_text(out, cap, &at, "len", v);
        }
        ok = ok && add_text(out, cap, &at, "from", note->from);
    }
    ini_size = at;
    return ok;
}

// True: written.
static bool ini_close(bool write)
{
    struct stat st;
    // The first save of a new list may be cut off as well. Without an old one
    // beside it, half a list would be taken for a whole one.
    if (write && ini_size && stat(ini_path, &st)) store_create(ini_path, "\n", 1);
    bool ok = write && (ini_size ? ini_size <= INI_MAX && store_replace(ini_path, ini, ini_size) : !unlink(ini_path) || errno == ENOENT);
    free(ini);
    ini = NULL;
    return ok;
}

static bool save_ini(const char *month, const char *old, const note_t *note)
{
    return ini_open(month) && ini_close(ini_edit(old, note));
}

bool notes_info(const char *file, note_t *out)
{
    char month[8];
    clear(out, file);
    month_of(file, month);
    size_t size;
    char *text = load_ini(month, &size);
    bool found = false, in = false;
    if (text)
    {
        text_t t = {text, text + size};
        line_t l;
        while (next_line(&t, &l))
        {
            if (l.section)
            {
                in = (int)strlen(base(file)) == l.key_n && !strncasecmp(l.key, base(file), l.key_n);
                found |= in;
            }
            else if (in) field(out, &l);
        }
    }
    free(text);
    return found;
}

// ---------------------------------------------------------------------------
// Reading the folders

static bool taken(const char *file)
{
    static char path[FULL];
    struct stat st;
    full(path, file);
    return !stat(path, &st) || errno != ENOENT;
}

static bool move(const char *from, const char *to)
{
    static char a[FULL], b[FULL];
    full(a, from);
    full(b, to);
    return !rename(a, b);
}

static int month_order(const void *a, const void *b) { return strcmp(b, a); }

bool notes_open(const char *where)
{
    notes_close();
    snprintf(root, sizeof(root), "%s", where);
    static char path[FULL];
    full(path, "");
    size_t n = strlen(path);
    if (n && path[n - 1] == '/') path[n - 1] = 0;
    DIR *dir = opendir(path);
    if (!dir) return false;
    struct dirent *e;
    bool undated = false, trash = false;
    while ((e = readdir(dir)))
    {
        if (!strcasecmp(e->d_name, UNDATED)) undated = true;
        if (!strcasecmp(e->d_name, TRASH)) trash = true;
        if (strlen(e->d_name) != 7 || e->d_name[4] != '-' || digits(e->d_name, 4) < 0 || digits(e->d_name + 5, 2) < 0 ||
            month_count >= MONTHS - 2) continue;
        memcpy(months[month_count++], e->d_name, 8);
    }
    closedir(dir);
    qsort(months, month_count, sizeof(*months), month_order);
    if (undated) strcpy(months[month_count++], UNDATED);
    if (trash) strcpy(months[month_count++], TRASH);
    return true;
}

// What a power cut leaves of a save.
static bool half(const char *name)
{
    size_t n = strlen(name);
    return n > 6 && (!strcasecmp(name + n - 6, ".dsnew") || !strcasecmp(name + n - 6, ".dsold"));
}

// "1223-2~1.PNG" is all that is left of a long name when the power went while
// the card's directory was written. Its data may belong to the whole name
// beside it, so it is not removed, only not shown.
static bool skip(const char *s)
{
    return *s == '.' || !strcasecmp(s, "month.ini") || half(s) ||
           (digits(s, 4) >= 0 && s[4] == '-' && digits(s + 5, 1) >= 0 && s[6] == '~') ||
           (digits(s, 4) >= 0 && s[4] == '-' && strlen(s) > 9 && !strcasecmp(s + strlen(s) - 6, "-p.jpg"));   // of a memo
}

static void mend(void);

// Between the two renames of a save a picture has only the names .dsnew and
// .dsold. Finishes such a save, or takes it back. False: no such folder.
bool notes_recover(const char *month)
{
    static char path[FULL], file[NOTE_PATH];
    for (int i = 0; i < 4; i++)
    {
        full(path, month);
        if (!*month) path[strlen(path) - 1] = 0;
        DIR *dir = opendir(path);
        struct dirent *e;
        if (!dir) return false;
        bool found = false;
        while (!found && (e = readdir(dir)))
            found = half(e->d_name) && snprintf(file, sizeof(file), "%s%s%.*s", month, *month ? "/" : "", (int)strlen(e->d_name) - 6, e->d_name) < (int)sizeof(file);
        closedir(dir);
        if (!found) break;
        full(path, file);
        store_recover(path);
    }
    if (!*month) mend();
    return true;
}

// The power went between a page on its way to the trash and its second file,
// or on the way back: that one follows now. Only the last ones are looked at.
static void mend(void)
{
    static note_t n, own;
    static char a[NOTE_PATH], b[NOTE_PATH], last[4][NOTE_PATH];
    int found = 0;
    size_t size;
    char *text = load_ini(TRASH, &size);
    if (!text) return;
    text_t t = {text, text + size};
    line_t l;
    while (next_line(&t, &l))
        if (l.section && l.key_n + sizeof(TRASH) < NOTE_PATH) snprintf(last[found++ & 3], NOTE_PATH, TRASH "/%.*s", l.key_n, l.key);
    free(text);
    for (int i = 0; i < 4 && i < found; i++)
    {
        const char *in;
        if (!notes_info(last[i], &n) || !second(n.kind) || *n.from == '.' || !(in = strchr(n.from, '/')) || in == n.from || strchr(in + 1, '/') || !taken(n.file)) continue;
        if (!second_name(n.from, n.kind, a) || !second_name(n.file, n.kind, b) || !taken(a) || taken(b) || taken(n.from) || notes_info(a, &own)) continue;
        if (move(a, b)) notes_forget(a);
    }
}

bool notes_scan(void)
{
    if (month_next >= month_count) return false;
    const char *month = months[month_next++];
    static char path[FULL], file[NOTE_PATH];
    struct dirent *e;
    DIR *dir;
    if (!notes_recover(month)) return month_next < month_count;
    full(path, month);
    if (!(dir = opendir(path))) return month_next < month_count;
    const int before = count;
    while ((e = readdir(dir)))
    {
        if (skip(e->d_name) || e->d_type == DT_DIR) continue;
        if (snprintf(file, sizeof(file), "%s/%s", month, e->d_name) >= (int)sizeof(file)) continue;
        // The month in progress may already have been listed by notes_put.
        if (before && notes_find(file) >= 0) continue;
        insert(file, date_of(file));
    }
    closedir(dir);
    size_t size;
    char *text = load_ini(month, &size);
    if (!text) return month_next < month_count;
    text_t t = {text, text + size};
    line_t l;
    static note_t n;
    int at = -1;
    bool more = true;
    while (more)
    {
        more = next_line(&t, &l);
        if ((!more || l.section) && at >= 0)
        {
            apply(&list[at], &n);
            // A date from the file can move the entry. The trash goes by the
            // day things were thrown away.
            uint32_t date = trashed(n.file) ? n.gone : n.date;
            if (date && date != list[at].date)
            {
                note_rec_t r = list[at];
                r.date = date;
                memmove(list + at, list + at + 1, (count - at - 1) * sizeof(r));
                int lo = 0, hi = count - 1;
                while (lo < hi)
                {
                    int mid = (lo + hi) / 2;
                    if (order(&list[mid], &r) < 0) lo = mid + 1; else hi = mid;
                }
                memmove(list + lo + 1, list + lo, (count - 1 - lo) * sizeof(r));
                list[lo] = r;
            }
            at = -1;
        }
        if (!more) break;
        if (l.section)
        {
            if ((size_t)snprintf(file, sizeof(file), "%s/%.*s", month, l.key_n, l.key) < sizeof(file)) at = notes_find(file);
            if (at >= 0) clear(&n, file);
        }
        else if (at >= 0) field(&n, &l);
    }
    free(text);
    for (int i = 0; i < count; i++)
        if (list[i].kind != NOTE_TEXT && second(list[i].kind) && second_name(notes_name(&list[i]), list[i].kind, file)) notes_forget(file);
    // The photo of a memo that got a name on a PC; the others were skipped.
    for (int i = count; i--;)
    {
        const char *name = notes_name(&list[i]);
        const int k = (int)strlen(name) - 6;
        if (list[i].kind != NOTE_PHOTO || k < 1 || strcasecmp(name + k, "-p.jpg")) continue;
        snprintf(file, sizeof(file), "%.*s.txt", k, name);
        bool memo = notes_find(file) >= 0;
        if (!memo) { strcpy(file + k, ".md"); memo = notes_find(file) >= 0; }
        if (memo) notes_forget(name);
    }
    if (!strcmp(month, TRASH)) mend();
    return month_next < month_count;
}

// ---------------------------------------------------------------------------
// Changes

static bool make_folder(const char *file)
{
    static char path[FULL];
    full(path, file);
    size_t n = strlen(path);
    if (n && path[n - 1] == '/') path[n - 1] = 0;
    struct stat st;
    return !mkdir(path, 0777) || (!stat(path, &st) && S_ISDIR(st.st_mode));
}

// No two things share a name, whatever their kind.
static const char *const ends[] = {"txt", "png", "gif", "wav", "jpg"};

bool notes_name_new(uint32_t minutes, const char *extension, char out[NOTE_PATH])
{
    if (!*root || !make_folder("")) return false;
    char stem[32], month[8];
    int y, m, d, h, n;
    if (minutes)
    {
        notes_date(minutes, &y, &m, &d, &h, &n);
        snprintf(month, sizeof(month), "%04u-%02u", (unsigned)y % 10000, (unsigned)m % 100);
        snprintf(stem, sizeof(stem), "%s/%02d%02d-%02d%02d", month, m, d, h, n);
    }
    else
    {
        // Without a clock the files are only counted.
        strcpy(month, UNDATED);
        snprintf(stem, sizeof(stem), "%s/%04d", month, 1);
    }
    if (!make_folder(month)) return false;
    for (int i = 1; i <= 9999; i++)
    {
        bool used = false;
        for (int k = -1; k < 5 && !used; k++)
        {
            const char *e = k < 0 ? extension : ends[k];
            if (!minutes) snprintf(out, NOTE_PATH, "%s/%04d.%s", month, i, e);
            else if (i == 1) snprintf(out, NOTE_PATH, "%s.%s", stem, e);
            else snprintf(out, NOTE_PATH, "%s-%d.%s", stem, i, e);
            used = taken(out);
        }
        if (used) continue;
        strcpy(strrchr(out, '.') + 1, extension);
        return true;
    }
    return false;
}

bool notes_show(const note_t *n)
{
    notes_forget(n->file);
    note_rec_t *r = insert(n->file, trashed(n->file) ? n->gone : n->date);
    if (r) apply(r, n);
    return r != NULL;
}

bool notes_begin(const char *month) { return ini_open(month); }
bool notes_end(bool write) { return ini_close(write); }

bool notes_save(const note_t *n)
{
    char month[8];
    month_of(n->file, month);
    if (!*month) return false;
    if (ini) return !strcasecmp(month, ini_month) && ini_edit(n->file, n);
    return save_ini(month, n->file, n);
}

bool notes_put(const note_t *n)
{
    if (!notes_save(n)) return false;
    notes_show(n);
    static char file[NOTE_PATH];
    if (second_name(n->file, n->kind, file)) notes_forget(file);
    return true;
}

static void move_second(const char *from, const char *to, int kind)
{
    static char a[NOTE_PATH], b[NOTE_PATH];
    if (second_name(from, kind, a) && second_name(to, kind, b) && taken(a)) move(a, b);
}

static bool free_name(const char *folder, const char *name, int kind, char out[NOTE_PATH])
{
    const char *dot = strrchr(name, '.');
    int stem = dot ? dot - name : (int)strlen(name);
    if (!dot) dot = "";
    // Room for the longer ending of the second file.
    const int more = second(kind) && strlen(second(kind)) > strlen(dot) ? (int)(strlen(second(kind)) - strlen(dot)) : 0;
    for (int i = 1; i <= 999; i++)
    {
        char tail[8] = "";
        if (i > 1) snprintf(tail, sizeof(tail), "~%d", i);
        // Long names lose their middle, never their ending.
        int most = NOTE_PATH - 2 - (int)strlen(folder) - (int)strlen(tail) - (int)strlen(dot) - more, n = stem;
        if (most < 1) return false;
        if (n > most) { n = most; while (n && ((uint8_t)name[n] & 0xc0) == 0x80) n--; }
        snprintf(out, NOTE_PATH, "%s/%.*s%s%s", folder, n, name, tail, dot);
        static char also[NOTE_PATH];
        bool used = taken(out) || (second_name(out, kind, also) && taken(also));
        for (int k = 0; k < 5 && !used; k++)
            used = snprintf(also, sizeof(also), "%s/%.*s%s.%s", folder, n, name, tail, ends[k]) < NOTE_PATH && taken(also);
        if (!used) return true;
    }
    return false;
}

static bool erase(const char *file)
{
    static char path[FULL], also[NOTE_PATH];
    const int i = notes_find(file);
    if (i >= 0 && second_name(file, list[i].kind, also)) { full(path, also); if (unlink(path) && errno != ENOENT) return false; }
    full(path, file);
    return !unlink(path) || errno == ENOENT;
}

// A sync can leave many at once. Then some more go with every new one, so
// that none of them takes long.
static void limit_trash(const char *newest)
{
    static char file[NOTE_PATH];
    int n = 0;
    for (int i = 0; i < count; i++) n += list[i].flags & NOTE_TRASHED;
    if (n <= NOTES_TRASH || !ini_open(TRASH)) return;
    for (int k = 0; k < 8 && n > NOTES_TRASH; k++, n--)
    {
        int last = count - 1;
        if (!strcasecmp(notes_name(&list[last]), newest)) last--;
        snprintf(file, sizeof(file), "%s", notes_name(&list[last]));
        if (!erase(file)) break;
        ini_edit(file, NULL);
        notes_forget(file);
    }
    ini_close(true);
}

// The entry in the trash comes first and the file after it: when the power
// goes in between, all of it is still where it was.
static bool away(note_t *n, const char *file, uint32_t now)
{
    static char to[NOTE_PATH];
    char month[8];
    if (trashed(file) || !taken(file) || !make_folder(TRASH)) return false;
    notes_info(file, n);
    if (!free_name(TRASH, base(file), n->kind, to)) return false;
    month_of(file, month);
    snprintf(n->from, sizeof(n->from), "%s", file);
    snprintf(n->file, sizeof(n->file), "%s", to);
    n->gone = now;
    if (!save_ini(TRASH, to, n)) return false;
    if (!move(file, to)) { save_ini(TRASH, to, NULL); return false; }
    move_second(file, to, n->kind);
    // A list that cannot be written only names a file that has left.
    save_ini(month, file, NULL);
    return true;
}

static bool file_away(note_t *n, const char *path, uint32_t now)
{
    static char a[FULL], b[FULL], to[NOTE_PATH];
    struct stat st;
    if (!*root || !make_folder("") || !make_folder(TRASH) || !free_name(TRASH, base(path), NOTE_OTHER, to)) return false;
    clear(n, to);
    n->kind = NOTE_OTHER;
    n->gone = now;
    snprintf(n->from, sizeof(n->from), "/%s", path);
    snprintf(a, sizeof(a), "%s%s", root, path);
    full(b, to);
    if (strlen(n->from) != strlen(path) + 1 || stat(a, &st) || !save_ini(TRASH, to, n)) return false;
    if (!rename(a, b)) return true;
    save_ini(TRASH, to, NULL);
    return false;
}

bool notes_put_away(const char *file, uint32_t now)
{
    static note_t n;
    return *file == '/' ? file_away(&n, file + 1, now) : away(&n, file, now);
}

bool notes_trash(const char *file, uint32_t now)
{
    static note_t n;
    if (!away(&n, file, now)) return false;
    notes_forget(file);
    notes_show(&n);
    limit_trash(n.file);
    return true;
}

bool notes_trash_file(const char *path, uint32_t now)
{
    static note_t n;
    if (!file_away(&n, path, now)) return false;
    notes_show(&n);
    limit_trash(n.file);
    return true;
}

bool notes_restore(const char *file)
{
    static note_t n;
    if (!trashed(file)) return false;
    notes_info(file, &n);
    if (n.from[0] == '/')
    {
        // A file from elsewhere on the card. Never over a new one.
        static char a[FULL], b[FULL];
        struct stat st;
        full(a, file);
        snprintf(b, sizeof(b), "%s%s", root, n.from + 1);
        if (!stat(b, &st) || errno != ENOENT || rename(a, b)) return false;
        save_ini(TRASH, file, NULL);
        notes_forget(file);
        return true;
    }
    static char to[NOTE_PATH];
    char month[8];
    month_of(n.from, month);
    if (!*month || *month == '.') strcpy(month, UNDATED);
    if (!make_folder(month) || !free_name(month, *n.from ? base(n.from) : base(file), n.kind, to)) return false;
    snprintf(n.file, sizeof(n.file), "%s", to);
    n.from[0] = 0;
    n.gone = 0;
    // The entry first here as well, and the file with the entry last.
    if (!notes_save(&n)) return false;
    move_second(file, to, n.kind);
    if (!move(file, to))
    {
        move_second(to, file, n.kind);
        save_ini(month, to, NULL);
        return false;
    }
    save_ini(TRASH, file, NULL);
    notes_forget(file);
    notes_show(&n);
    return true;
}

bool notes_erase(const char *file)
{
    if (!trashed(file) || !erase(file)) return false;
    save_ini(TRASH, file, NULL);
    notes_forget(file);
    return true;
}
