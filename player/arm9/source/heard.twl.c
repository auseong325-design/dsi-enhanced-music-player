#include "heard.h"
#include "storage.h"
#include "../../studio.twl/notes.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// Text

static bool utf8(const char *text, size_t n)
{
    const uint8_t *s = (const uint8_t *)text;
    for (size_t i = 0; i < n;)
    {
        unsigned c = s[i], more = c < 0x80 ? 0 : c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
        if (more && (c < 0xc2 || c > 0xf4)) return false;
        if (more >= n - i) return false;
        for (unsigned k = 1; k <= more; k++) if ((s[i + k] & 0xc0) != 0x80) return false;
        // Overlong forms, surrogates and what lies above Unicode.
        if ((c == 0xe0 && s[i + 1] < 0xa0) || (c == 0xed && s[i + 1] > 0x9f) || (c == 0xf0 && s[i + 1] < 0x90) ||
            (c == 0xf4 && s[i + 1] > 0x8f)) return false;
        i += more + 1;
    }
    return true;
}

// One line, cut between characters. What is not text becomes a space.
static size_t clean(char *out, size_t size, const char *s, size_t n)
{
    if (n > size - 1)
        for (n = size - 1; n && ((uint8_t)s[n] & 0xc0) == 0x80; ) n--;
    for (size_t i = 0; i < n; i++) out[i] = (uint8_t)s[i] < 32 || s[i] == 127 ? ' ' : s[i];
    out[n] = 0;
    return n;
}

static bool number(const char *s, size_t n, uint32_t *v)
{
    uint64_t x = 0;
    if (!n || n > 10) return false;
    for (size_t i = 0; i < n; i++)
    {
        if (s[i] < '0' || s[i] > '9') return false;
        x = x * 10 + (s[i] - '0');
    }
    *v = (uint32_t)x;
    return x <= UINT32_MAX;
}

static bool hex(const char *s, size_t n, uint32_t *v)
{
    uint32_t x = 0;
    if (n != 8) return false;
    for (size_t i = 0; i < n; i++)
    {
        unsigned c = (uint8_t)s[i] | 32;
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'a' && c <= 'f') c -= 'a' - 10;
        else return false;
        x = x << 4 | c;
    }
    *v = x;
    return true;
}

static size_t line_end(const char *text, size_t n)
{
    const char *e = memchr(text, '\n', n);
    return e ? (size_t)(e - text) : n;
}

// "key=value"
static const char *value_of(const char *line, size_t n, const char *key, size_t *size)
{
    size_t k = strlen(key);
    if (n <= k || line[k] != '=' || memcmp(line, key, k)) return NULL;
    *size = n - k - 1;
    return line + k + 1;
}

// ---------------------------------------------------------------------------
// The song of the PC

bool resume_parse(const char *text, size_t n, resume_t *r)
{
    memset(r, 0, sizeof(*r));
    uint32_t version = 0, done = 0;
    if (!utf8(text, n)) return false;
    for (size_t at = 0; at < n;)
    {
        const char *line = text + at, *v;
        size_t len = line_end(line, n - at), k;
        at += len + 1;
        if (len && line[len - 1] == '\r') len--;
        if ((v = value_of(line, len, "resume", &k))) { if (!number(v, k, &version)) return false; }
        else if ((v = value_of(line, len, "when", &k))) { if (!number(v, k, &r->when)) return false; }
        else if ((v = value_of(line, len, "at", &k))) { if (!number(v, k, &r->at)) return false; }
        else if ((v = value_of(line, len, "len", &k))) { if (!number(v, k, &r->len)) return false; }
        else if ((v = value_of(line, len, "done", &k))) { if (!number(v, k, &done)) return false; }
        else if ((v = value_of(line, len, "song", &k))) { if (k >= sizeof(r->song)) return false; clean(r->song, sizeof(r->song), v, k); }
        else if ((v = value_of(line, len, "title", &k))) clean(r->title, sizeof(r->title), v, k);
        else if ((v = value_of(line, len, "artist", &k))) clean(r->artist, sizeof(r->artist), v, k);
    }
    r->done = done != 0;
    // A path that leaves the card, or a drive of its own.
    if (strchr(r->song, ':') || strchr(r->song, '\\') || r->song[0] == '/' || strstr(r->song, "..")) r->song[0] = 0;
    return version == 1 && (r->song[0] || r->title[0]);
}

size_t resume_text(const resume_t *r, char out[RESUME_BYTES])
{
    int n = snprintf(out, RESUME_BYTES, "resume=1\nwhen=%lu\nat=%lu\nlen=%lu\ndone=%d\nsong=%s\ntitle=%s\nartist=%s\n",
                     (unsigned long)r->when, (unsigned long)r->at, (unsigned long)r->len, r->done, r->song, r->title, r->artist);
    return n > 0 && n < RESUME_BYTES ? (size_t)n : 0;
}

static bool inner(char out[96], const char *root, const char *name)
{
    int n = snprintf(out, 96, "%s_dsimusic/%s", root, name);
    return n > 0 && n < 96;
}

bool resume_load(const char *root, resume_t *r)
{
    char path[96];
    size_t n;
    if (!inner(path, root, "resume.dat")) return false;
    char *text = store_read(path, RESUME_BYTES, &n, 0);
    bool ok = text && resume_parse(text, n, r);
    free(text);
    return ok;
}

bool resume_save(const char *root, const resume_t *r)
{
    char path[96], text[RESUME_BYTES];
    size_t n = resume_text(r, text);
    return n && inner(path, root, "resume.dat") && store_save(path, text, n);
}

// ---------------------------------------------------------------------------
// A month

void heard_clear(heard_month_t *m, int year, int month)
{
    m->year = year;
    m->month = month;
    m->count = m->gones = 0;
    m->changed = m->full = false;
    m->text[0] = 0;
    m->used = 1;
}

static bool keep(heard_month_t *m, const char *s, size_t n, uint32_t *at)
{
    if (!n) { *at = 0; return true; }
    if (n + 1 > HEARD_TEXT - m->used) return false;
    *at = m->used;
    memcpy(m->text + m->used, s, n);
    m->text[m->used + n] = 0;
    m->used += n + 1;
    return true;
}

// The path decides first. A song that moved, or that lies elsewhere on the
// other side, is known by title, artist and length. Without an artist
// ("Track 01") the length has to be the same and known, or neither has a path.
static bool same_path(const heard_row_t *a, const heard_row_t *b)
{
    return a->path_hash && a->path_hash == b->path_hash && a->cue == b->cue;
}
static bool same_name(const heard_row_t *a, const heard_row_t *b)
{
    if (!a->title_hash || a->title_hash != b->title_hash || a->artist_hash != b->artist_hash) return false;
    uint32_t d = a->len > b->len ? a->len - b->len : b->len - a->len;
    return a->artist_hash ? d <= 2 || !a->len || !b->len : !d && (a->len || (!a->path_hash && !b->path_hash));
}

static void drop(heard_month_t *m, int i)
{
    memmove(m->row + i, m->row + i + 1, (m->count - i - 1) * sizeof(m->row[0]));
    m->count--;
}

bool heard_gone(const heard_month_t *m, uint32_t me)
{
    for (int i = 0; i < m->gones; i++) if (m->gone[i] == me) return true;
    return false;
}

void heard_forget(heard_month_t *m, uint32_t me)
{
    if (!me || heard_gone(m, me)) return;
    int at = m->gones, kept = 0;
    for (; at && m->gone[at - 1] > me; at--) m->gone[at] = m->gone[at - 1];
    m->gone[at] = me;
    // Of too many the same ones stay on both sides.
    if (m->gones < HEARD_GONE) m->gones++;
    else if (at == HEARD_GONE) return;
    for (int i = 0; i < m->count; i++) if (m->row[i].me != me) m->row[kept++] = m->row[i];
    m->count = kept;
    m->changed = true;
}

typedef struct { const char *s[3]; size_t n[3]; } words_t;      // path, title, artist

static bool same_song(const heard_row_t *a, const heard_row_t *b) { return a->me == b->me && (same_path(a, b) || same_name(a, b)); }

// A row got another name or place and may now be the same song as a second
// one. The larger count stays: a sum would count twice on the other side.
static void settle(heard_month_t *m, int i)
{
    for (int k = 0; k < m->count; k++)
    {
        if (k == i || !same_song(m->row + i, m->row + k)) continue;
        int first = i < k ? i : k, second = i < k ? k : i;
        heard_row_t r = m->row[i].last >= m->row[k].last ? m->row[i] : m->row[k];
        if (m->row[i].count > r.count) r.count = m->row[i].count;
        if (m->row[k].count > r.count) r.count = m->row[k].count;
        r.days = m->row[i].days | m->row[k].days;
        m->row[first] = r;
        drop(m, second);
        i = first;
        k = -1;
    }
}

static size_t row_size(const heard_month_t *m, const heard_row_t *r)
{
    char line[80];
    return snprintf(line, sizeof(line), "%08lx\t%lu\t%08lx\t%lu\t%lu\t%lu\t", (unsigned long)r->me, (unsigned long)r->count,
                    (unsigned long)r->days, (unsigned long)r->last, (unsigned long)r->len, (unsigned long)r->cue) +
           strlen(m->text + r->path) + strlen(m->text + r->title) + strlen(m->text + r->artist) + 3;
}

static const heard_month_t *sorting;
static int by(uint32_t a, uint32_t b) { return (a > b) - (a < b); }
// No two rows of a side are the same in all of these.
static int by_song(const heard_row_t *a, const heard_row_t *b)
{
    int d = by(a->path_hash, b->path_hash);
    if (!d) d = by(a->title_hash, b->title_hash);
    if (!d) d = by(a->artist_hash, b->artist_hash);
    if (!d) d = by(a->cue, b->cue);
    return d ? d : by(a->len, b->len);
}
static int by_last(const void *p, const void *q)
{
    const heard_row_t *a = sorting->row + *(const uint16_t *)p, *b = sorting->row + *(const uint16_t *)q;
    int d = by(a->me, b->me);
    if (!d) d = by(b->last, a->last);
    if (!d) d = by(b->count, a->count);
    return d ? d : by_song(a, b);
}
static int by_most(const void *p, const void *q)
{
    const heard_row_t *a = sorting->row + *(const uint16_t *)p, *b = sorting->row + *(const uint16_t *)q;
    int d = by(a->me, b->me);
    if (!d) d = by(b->count, a->count);
    if (!d) d = by(b->last, a->last);
    return d ? d : by_song(a, b);
}
static int by_turn(const void *p, const void *q)
{
    int a = *(const uint16_t *)p, b = *(const uint16_t *)q, d = by(sorting->turn[a], sorting->turn[b]);
    return d ? d : by(sorting->row[a].me, sorting->row[b].me);
}

// Keeps what has room, see heard.h. The rows that stay keep their order.
static void trim(heard_month_t *m, void (*pump)(void))
{
    enum { OPEN = 0xffff };
    const int n = m->count;
    int i = 0;
    size_t total = 17 + 14 * m->gones;
    for (int k = 0; k < n; k++) { m->last[k] = m->most[k] = k; m->turn[k] = OPEN; }
    sorting = m;
    qsort(m->last, n, sizeof(*m->last), by_last);
    if (pump) pump();
    qsort(m->most, n, sizeof(*m->most), by_most);
    if (pump) pump();
    for (int start = 0, end; start < n; start = end)
    {
        int l = start, o = start;
        for (end = start + 1; end < n && m->row[m->last[end]].me == m->row[m->last[start]].me; ) end++;
        for (int k = 0; k < end - start; k++)
        {
            const uint16_t *from = k & 1 ? m->most : m->last;
            int *at = k & 1 ? &o : &l;
            while (m->turn[from[*at]] != OPEN) ++*at;
            m->turn[from[*at]] = k;
        }
    }
    qsort(m->last, n, sizeof(*m->last), by_turn);
    if (pump) pump();
    while (i < n && i < HEARD_ROWS && total + row_size(m, m->row + m->last[i]) <= HEARD_BYTES) total += row_size(m, m->row + m->last[i++]);
    while (i < n) m->turn[m->last[i++]] = OPEN;
    m->count = 0;
    for (int k = 0; k < n; k++) if (m->turn[k] != OPEN) m->row[m->count++] = m->row[k];
}

static void put_row(heard_month_t *m, heard_row_t *in, const words_t *w, bool more)
{
    heard_row_t *old = NULL;
    if (heard_gone(m, in->me)) return;
    for (int pass = 0; pass < 2 && !old; pass++)
        for (int i = 0; i < m->count && !old; i++)
            if (m->row[i].me == in->me && (pass ? same_name(m->row + i, in) : same_path(m->row + i, in))) old = m->row + i;
    if (!old)
    {
        if (m->count == HEARD_ROOM) trim(m, NULL);     // no file of ours has that many
        if (!keep(m, w->s[0], w->n[0], &in->path) || !keep(m, w->s[1], w->n[1], &in->title) ||
            !keep(m, w->s[2], w->n[2], &in->artist)) { m->full = true; return; }
        m->row[m->count++] = *in;
        m->changed = true;
        return;
    }
    heard_row_t was = *old;
    if (more) { if (old->count < 65535) old->count += in->count; }
    else if (in->count > old->count) old->count = in->count;
    old->days |= in->days;
    if (in->last > old->last)
    {
        // The later side knows best what the song is called and where it is.
        old->last = in->last;
        if (in->len) old->len = in->len;
        if (in->path_hash && (in->path_hash != old->path_hash || in->cue != old->cue) && keep(m, w->s[0], w->n[0], &old->path))
        {
            old->path_hash = in->path_hash;
            old->cue = in->cue;
        }
        if (in->title_hash && in->title_hash != old->title_hash && keep(m, w->s[1], w->n[1], &old->title)) old->title_hash = in->title_hash;
        if (in->artist_hash && in->artist_hash != old->artist_hash && keep(m, w->s[2], w->n[2], &old->artist)) old->artist_hash = in->artist_hash;
    }
    if (!memcmp(&was, old, sizeof(was))) return;
    m->changed = true;
    if (was.len != old->len || was.path != old->path || was.title != old->title || was.artist != old->artist) settle(m, old - m->row);
}

// text is one field of a line; out gets it with its zero.
static uint32_t word(char *out, size_t size, const char *s, size_t n, words_t *w, int i)
{
    w->n[i] = clean(out, size, s, n);
    w->s[i] = out;
    return notes_hash(out);
}

static bool read_row(heard_month_t *m, const char *line, size_t n)
{
    const char *f[9];
    size_t k[9], at = 0;
    for (int i = 0; i < 9; i++)
    {
        if (at > n) return false;
        const char *tab = memchr(line + at, '\t', n - at);
        f[i] = line + at;
        k[i] = tab ? (size_t)(tab - f[i]) : n - at;
        at += k[i] + 1;
        if (i == 1 && k[0] == 4 && !memcmp(line, "gone", 4))
        {
            uint32_t me;
            if (!hex(f[1], k[1], &me) || !utf8(line, n)) return false;
            heard_forget(m, me);
            return true;
        }
    }
    heard_row_t r = {0};
    if (!hex(f[0], k[0], &r.me) || !number(f[1], k[1], &r.count) || !hex(f[2], k[2], &r.days) ||
        !number(f[3], k[3], &r.last) || !number(f[4], k[4], &r.len) || !number(f[5], k[5], &r.cue)) return false;
    if (!r.me || !r.count || r.count > 65535 || k[6] >= HEARD_PATH || !utf8(line, n)) return false;
    r.days &= 0x7fffffff;
    static char path[HEARD_PATH], title[HEARD_TITLE], artist[HEARD_ARTIST];
    words_t w;
    r.path_hash = word(path, sizeof(path), f[6], k[6], &w, 0);
    r.title_hash = word(title, sizeof(title), f[7], k[7], &w, 1);
    r.artist_hash = word(artist, sizeof(artist), f[8], k[8], &w, 2);
    if (!r.path_hash && !r.title_hash) return false;
    put_row(m, &r, &w, false);
    return true;
}

bool heard_merge(heard_month_t *m, const char *text, size_t n, void (*pump)(void))
{
    char want[24];
    int k = snprintf(want, sizeof(want), "#heard 1 %04d-%02d", m->year, m->month);
    size_t len = line_end(text, n);
    if (len != (size_t)k || memcmp(text, want, k)) return false;
    unsigned lines = 0;
    for (size_t at = len + 1; at < n;)
    {
        len = line_end(text + at, n - at);
        read_row(m, text + at, len);
        at += len + 1;
        if (pump && !(++lines & 31)) pump();
    }
    return true;
}

void heard_add(heard_month_t *m, uint32_t me, const heard_song_t *s, uint32_t now)
{
    static char path[HEARD_PATH], title[HEARD_TITLE], artist[HEARD_ARTIST];
    words_t w;
    int y, mo, d, h, mi;
    notes_date(now, &y, &mo, &d, &h, &mi);
    heard_row_t r = {.me = me, .count = 1, .days = 1u << (d - 1), .last = now, .len = s->len, .cue = s->cue};
    size_t n = strlen(s->path);
    r.path_hash = word(path, sizeof(path), s->path, n < sizeof(path) ? n : 0, &w, 0);
    r.title_hash = word(title, sizeof(title), s->title, strlen(s->title), &w, 1);
    r.artist_hash = word(artist, sizeof(artist), s->artist, strlen(s->artist), &w, 2);
    if (!me || (!r.path_hash && !r.title_hash)) return;
    put_row(m, &r, &w, true);
}

size_t heard_text(heard_month_t *m, char *out, void (*pump)(void))
{
    size_t total = 17 + 14 * m->gones;
    for (int i = 0; i < m->count; i++) total += row_size(m, m->row + i);
    if (m->count > HEARD_ROWS || total > HEARD_BYTES) trim(m, pump);
    size_t n = sprintf(out, "#heard 1 %04d-%02d\n", m->year, m->month);
    for (int i = 0; i < m->gones; i++) n += sprintf(out + n, "gone\t%08lx\n", (unsigned long)m->gone[i]);
    for (int i = 0; i < m->count; i++)
    {
        const heard_row_t *r = m->row + i;
        n += sprintf(out + n, "%08lx\t%lu\t%08lx\t%lu\t%lu\t%lu\t%s\t%s\t%s\n", (unsigned long)r->me, (unsigned long)r->count,
                     (unsigned long)r->days, (unsigned long)r->last, (unsigned long)r->len, (unsigned long)r->cue,
                     m->text + r->path, m->text + r->title, m->text + r->artist);
        if (pump && !(i & 31)) pump();
    }
    return n;
}

int heard_top(const heard_month_t *m, heard_top_t *out, int max, void (*pump)(void))
{
    static uint8_t seen[(HEARD_ROOM + 7) / 8];
    int found = 0;
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < m->count; i++)
    {
        if (seen[i >> 3] & (1 << (i & 7))) continue;
        const heard_row_t *a = m->row + i;
        heard_top_t t = {i, a->count, a->days, a->last};
        for (int k = i + 1; k < m->count; k++)
        {
            const heard_row_t *b = m->row + k;
            if ((seen[k >> 3] & (1 << (k & 7))) || !(same_path(a, b) || same_name(a, b))) continue;
            seen[k >> 3] |= 1 << (k & 7);
            t.count += b->count;
            t.days |= b->days;
            if (b->last > t.last) t.last = b->last;
            // A row with a path can be played.
            if (!m->row[t.row].path && b->path) t.row = k;
        }
        int at = found < max ? found++ : max;
        while (at > 0 && (t.count > out[at - 1].count || (t.count == out[at - 1].count && t.last > out[at - 1].last)))
        {
            if (at < max) out[at] = out[at - 1];
            at--;
        }
        if (at < max) out[at] = t;
        if (pump && !(i & 15)) pump();
    }
    return found;
}

// ---------------------------------------------------------------------------
// Files

static bool month_file(char out[96], const char *root, int year, int month)
{
    char name[32];
    snprintf(name, sizeof(name), "heard/%04d-%02d.dat", year, month);
    return inner(out, root, name);
}

int heard_load(const char *root, heard_month_t *m, int year, int month, void (*pump)(void))
{
    char path[96];
    size_t n;
    heard_clear(m, year, month);
    if (!month_file(path, root, year, month)) return HEARD_FOREIGN;
    char *text = store_read(path, HEARD_BYTES, &n, 0);
    if (!text)
    {
        // Nothing there yet, or nothing that can be read. A damaged file has a
        // .bak, which store_read() has tried.
        struct stat st;
        return !stat(path, &st) && st.st_size > HEARD_BYTES + 24 ? HEARD_FOREIGN : HEARD_NONE;
    }
    bool ok = heard_merge(m, text, n, pump);
    free(text);
    m->changed = false;
    return ok ? HEARD_OK : HEARD_FOREIGN;
}

bool heard_save(const char *root, heard_month_t *m, void (*pump)(void))
{
    char path[96];
    if (!month_file(path, root, m->year, m->month)) return false;
    char *slash = strrchr(path, '/');
    *slash = 0;
    if (mkdir(path, 0777) && errno != EEXIST) return false;
    *slash = '/';
    char *out = malloc(HEARD_BYTES + 1);
    if (!out) return false;
    size_t n = heard_text(m, out, pump);
    bool ok = store_save(path, out, n);
    free(out);
    if (ok) m->changed = false;
    return ok;
}

bool heard_switch_load(const char *root, heard_switch_t *s)
{
    char path[96], text[64];
    uint32_t version = 0, on = 0;
    memset(s, 0, sizeof(*s));
    if (!inner(path, root, "heard.dat")) return false;
    size_t n = store_load(path, text, sizeof(text), false);
    for (size_t at = 0; at < n;)
    {
        const char *line = text + at, *v;
        size_t len = line_end(line, n - at), k;
        at += len + 1;
        if ((v = value_of(line, len, "heard", &k))) number(v, k, &version);
        else if ((v = value_of(line, len, "on", &k))) number(v, k, &on);
        else if ((v = value_of(line, len, "me", &k))) hex(v, k, &s->me);
    }
    s->on = version == 1 && on == 1 && s->me;
    return version == 1 && s->me;
}

bool heard_switch_save(const char *root, const heard_switch_t *s)
{
    char path[96], text[64];
    int n = snprintf(text, sizeof(text), "heard=1\non=%d\nme=%08lx\n", s->on, (unsigned long)s->me);
    return s->me && inner(path, root, "heard.dat") && store_save(path, text, n);
}

// ---------------------------------------------------------------------------
// Counting

bool heard_listen(heard_ear_t *e, uint32_t song, uint32_t pos, uint32_t len, uint32_t passed)
{
    // Another song, or the same from its start again.
    if (song != e->song || (pos < 5000 && e->pos >= pos + 5000))
    {
        e->song = song;
        e->played = 0;
        e->counted = false;
    }
    e->pos = pos;
    if (e->counted) return false;
    e->played += passed < 5000 ? passed : 5000;
    uint32_t need = len && len < 60000 ? len / 2 : 30000;
    if (e->played < need) return false;
    e->counted = true;
    return true;
}
