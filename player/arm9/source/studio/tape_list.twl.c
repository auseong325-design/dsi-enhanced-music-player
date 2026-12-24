#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "tape_list.h"

extern const uint16_t cp949_table[126 * 190];
typedef struct { char text[512]; uint32_t a, b; } list_line_t;
extern int music_playlist_line(list_line_t *, const void *, size_t, const char *, int, int, const uint16_t *, char *);

// Cut between characters.
static void cut(char *out, size_t size, const char *s, size_t n)
{
    if (n > size - 1)
        for (n = size - 1; n && ((uint8_t)s[n] & 0xc0) == 0x80; ) n--;
    memcpy(out, s, n);
    out[n] = 0;
}

static bool utf8(const char *text, size_t n)
{
    const uint8_t *s = (const uint8_t *)text;
    for (size_t i = 0; i < n;)
    {
        unsigned c = s[i], more = c < 0x80 ? 0 : c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
        if (!c || (more && (c < 0xc2 || c > 0xf4)) || i + more >= n) return false;
        for (unsigned k = 1; k <= more; k++) if ((s[i + k] & 0xc0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

const char *tape_str(const tape_t *t, uint32_t at) { return at && at < t->used ? t->text + at : ""; }
uint32_t tape_limit(int kind) { return kind == TAPE_C60 ? 1800 : kind == TAPE_C90 ? 2700 : 4800; }
int tape_sides(int kind) { return kind == TAPE_CD ? 1 : 2; }
const char *tape_mark(int kind) { return kind == TAPE_C60 ? "60" : kind == TAPE_C90 ? "90" : "80"; }
int tape_from(const tape_t *t, int side) { return side ? t->split : 0; }
int tape_to(const tape_t *t, int side) { return side ? t->count : t->split; }

uint32_t tape_time(const tape_t *t, int side, int *unknown)
{
    uint32_t sum = 0;
    int missing = 0;
    for (int i = tape_from(t, side); i < tape_to(t, side); i++)
    {
        const tape_song_t *s = t->song + i;
        if (!(s->flags & TAPE_TIMED)) missing++;
        else if (sum + s->sec >= sum) sum += s->sec;
    }
    if (unknown) *unknown = missing;
    return sum;
}

bool tape_fits(const tape_t *t, int side, uint32_t sec)
{
    uint32_t used = tape_time(t, side, NULL), limit = tape_limit(t->kind);
    return used < limit ? sec <= limit - used : !sec;
}

// ---------------------------------------------------------------------------
// Memory: strings are only added, one block. Offset 0 is the empty string.

static bool more_text(tape_t *t, size_t n)
{
    if (n > TAPE_BYTES || t->used + n > TAPE_BYTES + TAPE_BYTES / 2) return false;
    if (t->used + n <= t->size) return true;
    uint32_t cap = t->size ? t->size : 2048;
    while (cap < t->used + n) cap += cap / 2;
    char *p = realloc(t->text, cap);
    if (!p) return false;
    t->text = p;
    t->size = cap;
    return true;
}

static uint32_t keep(tape_t *t, const char *s, size_t n, bool *ok)
{
    if (!n) return 0;
    if (!more_text(t, n + 2)) { *ok = false; return 0; }
    if (!t->used) t->text[t->used++] = 0;
    uint32_t at = t->used;
    memcpy(t->text + at, s, n);
    t->text[at + n] = 0;
    t->used += n + 1;
    return at;
}

// Adds a line to the block that is the last string of the text.
static uint32_t add_line(tape_t *t, uint32_t block, const char *s, size_t n, bool *ok)
{
    if (!block)
    {
        // An empty line alone is a line, too.
        if (!more_text(t, n + 3)) { *ok = false; return 0; }
        if (!t->used) t->text[t->used++] = 0;
        block = t->used;
    }
    else if (!more_text(t, n + 2)) { *ok = false; return block; }
    else t->used--;             // over its zero
    memcpy(t->text + t->used, s, n);
    t->used += n;
    t->text[t->used++] = '\n';
    t->text[t->used++] = 0;
    return block;
}

static bool more_songs(tape_t *t)
{
    if (t->count >= TAPE_SONGS) return false;
    if (t->count < t->room) return true;
    int room = t->room ? t->room + t->room / 2 : 32;
    tape_song_t *p = realloc(t->song, room * sizeof(*p));
    if (!p) return false;
    t->song = p;
    t->room = room;
    return true;
}

void tape_free(tape_t *t)
{
    free(t->song);
    free(t->text);
    memset(t, 0, sizeof(*t));
}

void tape_new(tape_t *t, int kind)
{
    memset(t, 0, sizeof(*t));
    t->kind = kind;
}

// ---------------------------------------------------------------------------
// Reading

static bool starts(const char *s, size_t n, const char *what) { size_t k = strlen(what); return n >= k && !memcmp(s, what, k); }

// "kind=C60,side=A,color=2,date=anything, commas too"
static void read_mark(tape_t *t, const char *s, size_t n)
{
    t->marked = true;
    t->more[0] = 0;
    while (n)
    {
        if (starts(s, n, "date=")) { cut(t->date, sizeof(t->date), s + 5, n - 5); return; }
        const char *comma = memchr(s, ',', n);
        size_t part = comma ? (size_t)(comma - s) : n;
        if (starts(s, part, "kind="))
            t->kind = starts(s + 5, part - 5, "C90") ? TAPE_C90 : starts(s + 5, part - 5, "CD") ? TAPE_CD : TAPE_C60;
        else if (starts(s, part, "side=")) t->side = part > 5 && (s[5] | 32) == 'b';
        else if (starts(s, part, "color=")) t->color = part > 6 && s[6] >= '0' && s[6] < '0' + TAPE_COLORS ? s[6] - '0' : 0;
        else
        {
            size_t keep = part, used = strlen(t->more);
            while (keep && (s[keep - 1] == ' ' || s[keep - 1] == '\t')) keep--;
            if (keep && used + keep + 2 < sizeof(t->more))
            {
                memcpy(t->more + used, s, keep);
                strcpy(t->more + used + keep, ",");
            }
        }
        if (!comma) return;
        s += part + 1;
        n -= part + 1;
    }
}

typedef struct { tape_song_t s; bool begun, any; } reading_t;

static bool read_line(tape_t *t, reading_t *r, const char *line, size_t n)
{
    bool ok = true;
    const char *s = line;
    size_t k = n;
    while (k && (*s == ' ' || *s == '\t')) { s++; k--; }
    while (k && (s[k - 1] == ' ' || s[k - 1] == '\t')) k--;
    if (k && *s != '#')
    {
        if (!more_songs(t)) return false;
        r->s.path = keep(t, s, k, &ok);
        t->song[t->count++] = r->s;
        r->s = (tape_song_t){0};
        r->begun = false;
        r->any = true;
        return ok;
    }
    if (!r->any && !r->begun)
    {
        if (k == 7 && starts(s, k, "#EXTM3U")) return true;
        if (starts(s, k, "#PLAYLIST:")) { cut(t->title, sizeof(t->title), s + 10, k - 10); return true; }
        if (starts(s, k, "#DSI-TAPE:")) { read_mark(t, s + 10, k - 10); return true; }
    }
    if (starts(s, k, "#DSI-SIDE:B") && t->split < 0) { t->split = t->count; return true; }
    if (starts(s, k, "#EXTINF:"))
    {
        size_t at = 8;
        uint32_t sec = 0;
        bool minus = k > at && s[at] == '-', digits = false;
        if (minus) at++;
        for (; at < k && s[at] >= '0' && s[at] <= '9'; at++, digits = true) if (sec < 1000000) sec = sec * 10 + s[at] - '0';
        if (at < k && s[at] == '.')
        {
            if (++at < k && s[at] >= '5' && s[at] <= '9') sec++;
            while (at < k && s[at] >= '0' && s[at] <= '9') at++;
        }
        r->s.inf = keep(t, s + at, k - at, &ok);
        const char *comma = memchr(s + at, ',', k - at);
        if (comma)
        {
            size_t from = comma + 1 - s;
            while (from < k && s[from] == ' ') from++;
            char title[TAPE_TITLE];
            cut(title, sizeof(title), s + from, k - from);
            r->s.title = keep(t, title, strlen(title), &ok);
        }
        r->s.flags &= ~TAPE_TIMED;
        r->s.sec = 0;
        if (digits && !minus && sec) { r->s.sec = sec; r->s.flags |= TAPE_TIMED; }
        r->begun = true;
        return ok;
    }
    if (starts(s, k, "#EXTART:"))
    {
        char artist[TAPE_TITLE];
        cut(artist, sizeof(artist), s + 8, k - 8);
        // Not between the lines of the block that is being written.
        uint32_t block = r->s.rest;
        if (!block) r->s.artist = keep(t, artist, strlen(artist), &ok);
        else
        {
            char *copy = strdup(t->text + block);
            if (!copy) return false;
            r->s.artist = keep(t, artist, strlen(artist), &ok);
            r->s.rest = ok ? keep(t, copy, strlen(copy), &ok) : 0;
            free(copy);
        }
        r->begun = true;
    }
    else if (starts(s, k, "#EXTALB:") || starts(s, k, "#DSI-CUE:") || starts(s, k, "#DSI-TRACK:")) r->begun = true;
    if (!ok) return false;
    if (!r->any && !r->begun) t->head = add_line(t, t->head, line, n, &ok);
    else if (r->s.rest && r->s.rest + strlen(t->text + r->s.rest) + 1 == t->used)
        r->s.rest = add_line(t, r->s.rest, line, n, &ok);
    else if (!r->s.rest) r->s.rest = add_line(t, 0, line, n, &ok);
    else
    {
        // Another string came in between (#EXTINF after other lines).
        char *copy = strdup(t->text + r->s.rest);
        if (!copy) return false;
        r->s.rest = keep(t, copy, strlen(copy), &ok);
        free(copy);
        if (ok) r->s.rest = add_line(t, r->s.rest, line, n, &ok);
    }
    return ok;
}

static bool read_all(tape_t *t, const char *data, size_t n, bool label, void (*pump)(void))
{
    memset(t, 0, sizeof(*t));
    t->split = -1;
    if (n >= 3 && !memcmp(data, "\xef\xbb\xbf", 3)) { t->bom = true; data += 3; n -= 3; }
    reading_t r = {0};
    bool ok = true;
    unsigned lines = 0;
    for (size_t i = 0; ok && i < n;)
    {
        // Lines end where they do for the player: at either sign.
        const char *s = data + i;
        size_t len = 0;
        while (i + len < n && s[len] != '\n' && s[len] != '\r') len++;
        if (label && i + len >= n) break;           // the piece ends inside this line
        i += len + 1;
        if (i < n && s[len] == '\r' && s[len + 1] == '\n') { t->crlf = true; i++; }
        if (label && (t->count || (len && *s != '#'))) break;
        ok = utf8(s, len) && read_line(t, &r, s, len);
        if (pump && !(++lines & 63)) pump();
    }
    if (ok) t->tail = r.s.rest;
    if (t->split < 0) t->split = t->count;
    if (t->kind == TAPE_CD) { t->split = t->count; t->side = 0; }
    return ok;
}

bool tape_read(tape_t *t, const char *data, size_t n, void (*pump)(void))
{
    if (n > TAPE_BYTES || !read_all(t, data, n, false, pump)) { tape_free(t); return false; }
    if (!t->marked)
    {
        // A list from somewhere else: the shortest tape it fits on.
        uint32_t sum = tape_time(t, 0, NULL);
        t->kind = sum <= 2 * tape_limit(TAPE_C60) ? TAPE_C60 : TAPE_C90;
        if (t->split == t->count) { tape_share_out(t); t->changed = false; }
    }
    return true;
}

void tape_peek(tape_t *t, const char *data, size_t n)
{
    tape_t part;
    read_all(&part, data, n, true, NULL);
    *t = part;
    t->song = NULL;
    t->text = NULL;
    t->count = t->split = t->room = 0;
    t->used = t->size = t->head = t->tail = 0;
    free(part.song);
    free(part.text);
}

// ---------------------------------------------------------------------------
// Writing

typedef struct { tape_put_t put; void *to; const char *end; bool ok; } writing_t;

static void put_text(writing_t *w, const char *s, size_t n) { if (n && w->ok) w->ok = w->put(w->to, s, n); }
static void put_line(writing_t *w, const char *s, size_t n) { put_text(w, s, n); put_text(w, w->end, strlen(w->end)); }

static void put_block(writing_t *w, const char *s)
{
    while (*s)
    {
        size_t n = strcspn(s, "\n");
        put_line(w, s, n);
        s += n + (s[n] == '\n');
    }
}

bool tape_write(const tape_t *t, tape_put_t put, void *to)
{
    writing_t w = {put, to, t->crlf ? "\r\n" : "\n", true};
    static const char *const kinds[] = {"C60", "C90", "CD80"};
    char line[TAPE_MORE + TAPE_DATE + 64];
    const char *head = tape_str(t, t->head);
    if (t->bom) put_text(&w, "\xef\xbb\xbf", 3);
    if (strncmp(head, "#EXTM3U", 7)) put_line(&w, "#EXTM3U", 7);
    else
    {
        size_t n = strcspn(head, "\n");
        put_line(&w, head, n);
        head += n + (head[n] == '\n');
    }
    if (*t->title) { put_text(&w, "#PLAYLIST:", 10); put_line(&w, t->title, strlen(t->title)); }
    int n = snprintf(line, sizeof(line), "#DSI-TAPE:kind=%s,side=%c,color=%d", kinds[t->kind % TAPE_KINDS], t->side ? 'B' : 'A', t->color);
    if (*t->more) n += snprintf(line + n, sizeof(line) - n, ",%.*s", (int)strlen(t->more) - 1, t->more);
    if (*t->date) n += snprintf(line + n, sizeof(line) - n, ",date=%s", t->date);
    put_line(&w, line, n);
    put_block(&w, head);
    for (int i = 0; i <= t->count && w.ok; i++)
    {
        if (i == t->split && t->split < t->count) put_line(&w, "#DSI-SIDE:B", 11);
        if (i == t->count) break;
        const tape_song_t *s = t->song + i;
        if (s->inf || (s->flags & TAPE_TIMED))
        {
            if (s->flags & TAPE_TIMED) n = snprintf(line, sizeof(line), "#EXTINF:%lu", (unsigned long)s->sec);
            else n = snprintf(line, sizeof(line), "#EXTINF:-1");
            put_text(&w, line, n);
            const char *after = s->inf ? tape_str(t, s->inf) : ",";
            put_line(&w, after, strlen(after));
        }
        put_block(&w, tape_str(t, s->rest));
        const char *path = tape_str(t, s->path);
        put_line(&w, path, strlen(path));
    }
    put_block(&w, tape_str(t, t->tail));
    return w.ok;
}

// ---------------------------------------------------------------------------
// Changes

static void open_gap(tape_t *t, int at)
{
    memmove(t->song + at + 1, t->song + at, (t->count - at) * sizeof(*t->song));
    t->count++;
    t->changed = true;
}

int tape_add(tape_t *t, int side, const char *path, const song_t *s, uint32_t sec)
{
    bool ok = *path && more_songs(t);
    tape_song_t n = {0};
    if (!ok) return -1;
    char title[TAPE_TITLE], line[TAPE_TITLE + 32];
    n.path = keep(t, path, strlen(path), &ok);
    if (s && s->title && *s->title)
    {
        cut(title, sizeof(title), s->title, strlen(s->title));
        for (char *c = title; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
        snprintf(line, sizeof(line), ",%s", title);
        n.inf = keep(t, line, strlen(line), &ok);
        n.title = n.inf ? n.inf + 1 : 0;
    }
    if (s && s->artist && *s->artist)
    {
        cut(title, sizeof(title), s->artist, strlen(s->artist));
        for (char *c = title; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
        n.artist = keep(t, title, strlen(title), &ok);
        int k = snprintf(line, sizeof(line), "#EXTART:%s", title);
        n.rest = add_line(t, n.rest, line, k, &ok);
    }
    if (s && s->album && *s->album)
    {
        cut(title, sizeof(title), s->album, strlen(s->album));
        for (char *c = title; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
        int k = snprintf(line, sizeof(line), "#EXTALB:%s", title);
        n.rest = add_line(t, n.rest, line, k, &ok);
    }
    if (s && s->track)
        n.rest = add_line(t, n.rest, line, snprintf(line, sizeof(line), "#DSI-TRACK:%lu", (unsigned long)s->track), &ok);
    if (s && (s->first || s->end))
        n.rest = add_line(t, n.rest, line, snprintf(line, sizeof(line), "#DSI-CUE:%lu,%lu", (unsigned long)s->first, (unsigned long)s->end), &ok);
    if (!ok) return -1;
    n.sec = sec;
    n.flags = TAPE_LOOKED | (sec ? TAPE_TIMED : TAPE_MEASURED);
    int at = tape_to(t, side);
    open_gap(t, at);
    t->song[at] = n;
    if (!side) t->split++;
    return at;
}

void tape_remove(tape_t *t, int i)
{
    if (i < 0 || i >= t->count) return;
    memmove(t->song + i, t->song + i + 1, (t->count - i - 1) * sizeof(*t->song));
    t->count--;
    if (i < t->split) t->split--;
    t->changed = true;
}

void tape_move(tape_t *t, int from, int to)
{
    if (from < 0 || to < 0 || from >= t->count || to >= t->count || from == to || (from < t->split) != (to < t->split)) return;
    tape_song_t s = t->song[from];
    if (from < to) memmove(t->song + from, t->song + from + 1, (to - from) * sizeof(s));
    else memmove(t->song + to + 1, t->song + to, (from - to) * sizeof(s));
    t->song[to] = s;
    t->changed = true;
}

int tape_other_side(tape_t *t, int i)
{
    if (i < 0 || i >= t->count || t->kind == TAPE_CD) return i;
    const int to = i < t->split ? t->count - 1 : t->split;
    tape_song_t s = t->song[i];
    if (i < t->split)
    {
        memmove(t->song + i, t->song + i + 1, (to - i) * sizeof(s));
        t->split--;
    }
    else
    {
        memmove(t->song + to + 1, t->song + to, (i - to) * sizeof(s));
        t->split++;
    }
    t->song[to] = s;
    t->changed = true;
    return to;
}

void tape_share_out(tape_t *t)
{
    uint32_t sum = 0, limit = tape_limit(t->kind);
    t->split = t->count;
    if (t->kind == TAPE_CD) return;
    for (int i = 0; i < t->count; i++)
    {
        sum += t->song[i].flags & TAPE_TIMED ? t->song[i].sec : 0;
        if (sum > limit) { t->split = i ? i : 1; break; }
    }
    t->changed = true;
}

void tape_set_kind(tape_t *t, int kind)
{
    if (kind == t->kind) return;
    const bool was_cd = t->kind == TAPE_CD;
    t->kind = kind;
    if (kind == TAPE_CD) { t->split = t->count; t->side = 0; }
    else if (was_cd) tape_share_out(t);
    t->changed = true;
}

void tape_set_length(tape_t *t, int i, uint32_t sec)
{
    tape_song_t *s = t->song + i;
    s->flags |= TAPE_MEASURED;
    if (!sec || ((s->flags & TAPE_TIMED) && s->sec == sec)) return;
    s->sec = sec;
    s->flags |= TAPE_TIMED;
    t->changed = true;
}

// ---------------------------------------------------------------------------
// Paths

bool tape_full(const char *list, const char *name, char out[512])
{
    // The player's own reading of such a line, so that both always agree.
    static list_line_t line;
    static char scratch[4097];
    size_t n = strlen(name);
    if (!n || n > 2048 || *name == '#' || music_playlist_line(&line, name, n, list, 1, 0, cp949_table, scratch) != 1) return false;
    memcpy(out, line.text, 512);
    return true;
}

bool tape_relative(const char *list, const char *full, char out[512])
{
    const char *a = strchr(list, ':'), *b = strchr(full, ':');
    if (!a || !b || a - list != b - full || strncasecmp(list, full, a - list))
        return snprintf(out, 512, "%s", full) < 512;    // on the other card
    // Common folders, then one step up for each that is left.
    size_t same = a + 2 - list;
    for (size_t i = same; list[i] && !strncasecmp(list, full, i + 1); i++) if (list[i] == '/') same = i + 1;
    size_t n = 0;
    out[0] = 0;
    for (const char *p = list + same; *p; p++)
        if (*p == '/')
        {
            if (n + 4 > 512) return false;
            strcpy(out + n, "../");
            n += 3;
        }
    return snprintf(out + n, 512 - n, "%s", full + same) < (int)(512 - n);
}

void tape_clip(const tape_t *t, int i, song_t *s, char album[TAPE_TITLE])
{
    const char *p = tape_str(t, t->song[i].rest);
    album[0] = 0;
    s->album = album;
    s->title = tape_str(t, t->song[i].title);
    s->artist = tape_str(t, t->song[i].artist);
    s->first = s->end = s->track = 0;
    while (*p)
    {
        size_t n = strcspn(p, "\n");
        unsigned long a, b;
        if (starts(p, n, "#EXTALB:")) cut(album, TAPE_TITLE, p + 8, n - 8);
        else if (starts(p, n, "#DSI-CUE:") && sscanf(p + 9, "%lu,%lu", &a, &b) == 2 && (!b || b > a)) { s->first = a; s->end = b; }
        else if (starts(p, n, "#DSI-TRACK:") && sscanf(p + 11, "%lu", &a) == 1) s->track = a;
        p += n + (p[n] == '\n');
    }
}
