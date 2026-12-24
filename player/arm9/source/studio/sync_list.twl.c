#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sync_list.h"

static const char *at(const sync_t *s, uint32_t offset) { return offset ? s->text + offset : ""; }

static bool more(sync_t *s, size_t n)
{
    if (s->used + n <= s->size) return true;
    uint32_t cap = s->size ? s->size : 4096;
    while (cap < s->used + n) cap += cap / 2;
    char *p = realloc(s->text, cap);
    if (!p) return false;
    s->text = p;
    s->size = cap;
    return true;
}

static uint32_t keep(sync_t *s, const char *t, size_t n, bool *ok)
{
    if (!n) return 0;
    if (!more(s, n + 2)) { *ok = false; return 0; }
    if (!s->used) s->text[s->used++] = 0;
    const uint32_t from = s->used;
    memcpy(s->text + from, t, n);
    s->text[from + n] = 0;
    s->used += n + 1;
    return from;
}

void sync_free(sync_t *s)
{
    free(s->line);
    free(s->text);
    memset(s, 0, sizeof(*s));
}

// "12:34.56" up to end; also "12:34:56" and "12:34", as the player reads them.
static size_t clock_text(const char *t, size_t n, char end, uint32_t *ms)
{
    size_t i = 0;
    uint32_t m = 0, sec = 0, part = 0, unit = 100;
    for (; i < n && t[i] >= '0' && t[i] <= '9'; i++) { if (m > 70000) return 0; m = m * 10 + t[i] - '0'; }
    if (!i || i >= n || t[i] != ':') return 0;
    size_t from = ++i;
    for (; i < n && t[i] >= '0' && t[i] <= '9'; i++) { if (sec > 99) return 0; sec = sec * 10 + t[i] - '0'; }
    if (i == from || sec >= 60) return 0;
    if (i < n && (t[i] == '.' || t[i] == ':'))
        for (i++; i < n && t[i] >= '0' && t[i] <= '9'; i++) { part += (t[i] - '0') * unit; unit /= 10; }
    if (i >= n || t[i] != end || m > 71000) return 0;
    *ms = m * 60000 + sec * 1000 + part;
    return i + 1;
}

static size_t stamp(const char *t, size_t n, uint32_t *ms)
{
    size_t k = n > 1 && *t == '[' ? clock_text(t + 1, n - 1, ']', ms) : 0;
    return k ? k + 1 : 0;
}

// A time inside a line: <mm:ss.xx> or [mm:ss.xx].
static size_t inner(const char *t, size_t n, uint32_t *ms)
{
    if (n < 2 || (*t != '<' && *t != '[')) return 0;
    size_t k = clock_text(t + 1, n - 1, *t == '<' ? '>' : ']', ms);
    return k ? k + 1 : 0;
}

static bool has_words(const char *t)
{
    uint32_t ms;
    for (size_t n = strlen(t); n; t++, n--) if ((*t == '<' || *t == '[') && inner(t, n, &ms)) return true;
    return false;
}

// "[ti:...]" on a line of its own. known: only the usual names.
static bool is_tag(const char *t, size_t n, bool known)
{
    static const char names[][8] = {"ti", "ar", "al", "au", "by", "offset", "length", "re", "ve", "tool", "la", "lr", "#", "id", "hash", "sign", "qq", "total"};
    if (n < 4 || *t != '[' || t[n - 1] != ']') return false;
    const char *colon = memchr(t, ':', n);
    size_t k = colon ? (size_t)(colon - t) - 1 : 0;
    if (!k || k > 12) return false;
    for (size_t i = 1; i <= k; i++) if (!((t[i] | 32) >= 'a' && (t[i] | 32) <= 'z') && t[i] != '#' && t[i] != '_') return false;
    if (!known) return true;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++)
        if (strlen(names[i]) == k)
        {
            size_t j = 0;
            while (j < k && (t[1 + j] | 32) == (names[i][j] | 32)) j++;
            if (j == k) return true;
        }
    return false;
}

static bool add_line(sync_t *s, uint32_t ms, uint32_t text)
{
    if (s->count == s->room)
    {
        int room = s->room ? s->room * 2 : 64;
        sync_line_t *p = realloc(s->line, room * sizeof(*p));
        if (!p) return false;
        s->line = p;
        s->room = room;
    }
    s->line[s->count++] = (sync_line_t){ms, ms, text};
    return true;
}

typedef struct { uint32_t key; int from; } order_t;
static int by_key(const void *a, const void *b)
{
    const order_t *x = a, *y = b;
    return x->key != y->key ? (x->key < y->key ? -1 : 1) : x->from - y->from;
}

void sync_sort(sync_t *s)
{
    uint32_t key = 0, last = 0;
    bool wrong = false;
    for (int i = 0; i < s->count; i++)
        if (s->line[i].ms != SYNC_NONE) { wrong |= s->line[i].ms < last; last = s->line[i].ms; }
    if (!wrong) return;
    order_t *o = malloc(s->count * sizeof(*o));
    sync_line_t *l = malloc(s->count * sizeof(*l));
    if (o && l)
    {
        for (int i = 0; i < s->count; i++)
        {
            if (s->line[i].ms != SYNC_NONE) key = s->line[i].ms;
            o[i] = (order_t){key, i};
        }
        qsort(o, s->count, sizeof(*o), by_key);
        for (int i = 0; i < s->count; i++) l[i] = s->line[o[i].from];
        memcpy(s->line, l, s->count * sizeof(*l));
        s->changed = true;
    }
    free(o);
    free(l);
}

static uint32_t moved(uint32_t ms, int64_t by)
{
    const int64_t v = (int64_t)ms + by;
    return v < 0 ? 0 : v > 0xf0000000 ? 0xf0000000 : (uint32_t)v;
}

sync_result_t sync_read(sync_t *s, const char *data, size_t n, void (*pump)(void))
{
    memset(s, 0, sizeof(*s));
    if (n >= 3 && !memcmp(data, "\xef\xbb\xbf", 3)) { data += 3; n -= 3; }
    // One look for times first: only then a line like "[Chorus:]" may be a tag.
    uint32_t ms;
    size_t first = n;
    for (size_t i = 0; i < n && first == n; i++)
    {
        while (i < n && (data[i] == ' ' || data[i] == '\t')) i++;
        if (i < n && stamp(data + i, n - i, &ms)) { first = i; s->lrc = true; }
        while (i < n && data[i] != '\n' && data[i] != '\r') i++;
    }
    int32_t offset = 0;
    bool ok = true;
    unsigned lines = 0;
    char *tags = NULL;
    size_t tags_used = 0;
    for (size_t i = 0; i < n && ok;)
    {
        const char *t = data + i;
        size_t len = 0;
        while (i + len < n && t[len] != '\n' && t[len] != '\r') len++;
        const size_t line_at = i;
        i += len + 1;
        if (pump && !(++lines & 63)) pump();
        while (len && (*t == ' ' || *t == '\t')) { t++; len--; }
        while (len && (t[len - 1] == ' ' || t[len - 1] == '\t')) len--;
        if (!len) continue;
        uint32_t times[16];
        int stamps = 0;
        size_t k;
        const char *words = t;
        size_t left = len;
        while (stamps < 16 && (k = stamp(words, left, &times[stamps]))) { words += k; left -= k; stamps++; }
        if (!stamps && is_tag(t, len, !s->lrc || line_at > first))
        {
            s->lrc = true;
            if (len > 8 && !memcmp(t, "[offset:", 8))
            {
                // Worked into the times below, as the player does.
                char number[16];
                size_t d = len - 9 < sizeof(number) - 1 ? len - 9 : sizeof(number) - 1;
                memcpy(number, t + 8, d);
                number[d] = 0;
                const long v = strtol(number, NULL, 10);
                if (v > -3600000 && v < 3600000) offset = v;
                continue;
            }
            char *p = realloc(tags, tags_used + len + 2);
            if (!p) { ok = false; break; }
            tags = p;
            memcpy(tags + tags_used, t, len);
            tags_used += len;
            tags[tags_used++] = '\n';
            tags[tags_used] = 0;
            continue;
        }
        const uint32_t text = keep(s, words, left, &ok);
        if (ok && left && has_words(at(s, text))) s->words = true;
        if (s->count + (stamps ? stamps : 1) > SYNC_LINES) { free(tags); sync_free(s); return SYNC_MANY; }
        if (!stamps) ok = ok && add_line(s, SYNC_NONE, text);
        for (int j = 0; j < stamps && ok; j++) ok = add_line(s, times[j], text);
    }
    if (ok && tags) s->tags = keep(s, tags, tags_used, &ok);
    free(tags);
    if (!ok) { sync_free(s); return SYNC_MEMORY; }
    if (!s->count) { sync_free(s); return SYNC_EMPTY; }
    if (offset)
    {
        for (int i = 0; i < s->count; i++)
            if (s->line[i].ms != SYNC_NONE) s->line[i].ms = moved(s->line[i].ms, -(int64_t)offset);
    }
    sync_sort(s);
    s->changed = false;
    return SYNC_OK;
}

// ---------------------------------------------------------------------------

typedef struct { sync_put_t put; void *to; bool ok; } writing_t;
static void put(writing_t *w, const char *t, size_t n) { if (n && w->ok) w->ok = w->put(w->to, t, n); }

static int time_text(char *out, size_t size, uint32_t ms, char open, char close)
{
    const unsigned long m = ms / 60000, s = ms / 1000 % 60, part = ms % 1000;
    // Files with thousandths keep them.
    return part % 10 ? snprintf(out, size, "%c%02lu:%02lu.%03lu%c", open, m, s, part, close) :
                       snprintf(out, size, "%c%02lu:%02lu.%02lu%c", open, m, s, part / 10, close);
}

static bool has_tag(const char *tags, const char *name)
{
    const size_t n = strlen(name);
    while (*tags)
    {
        size_t i = 0;
        while (i < n && tags[i] && (tags[i] | 32) == (name[i] | 32)) i++;
        if (i == n) return true;
        tags += strcspn(tags, "\n");
        if (*tags) tags++;
    }
    return false;
}

static void put_tag(writing_t *w, const char *tags, const char *name, const char *value)
{
    if (!value || !*value || has_tag(tags, name)) return;
    char clean[128];
    size_t n = 0;
    for (; *value && n < sizeof(clean) - 1; value++) clean[n++] = *value == '\n' || *value == '\r' ? ' ' : *value;
    while (n && *value && ((uint8_t)clean[n - 1] & 0xc0) == 0x80) n--;      // cut between letters
    if (*value && n && (uint8_t)clean[n - 1] >= 0xc0) n--;
    put(w, name, strlen(name));
    put(w, clean, n);
    put(w, "]\n", 2);
}

bool sync_write(const sync_t *s, const sync_song_t *song, sync_put_t to_put, void *to)
{
    writing_t w = {to_put, to, true};
    char mark[32];
    const char *tags = at(s, s->tags);
    if (song)
    {
        put_tag(&w, tags, "[ti:", song->title);
        put_tag(&w, tags, "[ar:", song->artist);
        put_tag(&w, tags, "[al:", song->album);
    }
    put(&w, tags, strlen(tags));
    if (song && song->sec)
    {
        snprintf(mark, sizeof(mark), "%02lu:%02lu", (unsigned long)(song->sec / 60), (unsigned long)(song->sec % 60));
        put_tag(&w, tags, "[length:", mark);
    }
    for (int i = 0; i < s->count && w.ok; i++)
    {
        const sync_line_t *l = s->line + i;
        const char *t = at(s, l->text);
        if (l->ms != SYNC_NONE) put(&w, mark, time_text(mark, sizeof(mark), l->ms, '[', ']'));
        const int64_t by = l->ms == SYNC_NONE || l->base == SYNC_NONE ? 0 : (int64_t)l->ms - l->base;
        if (!by) put(&w, t, strlen(t));
        else
        {
            const char *from = t, *end = t + strlen(t);
            while (t < end)
            {
                uint32_t ms;
                const size_t k = *t == '<' || *t == '[' ? inner(t, end - t, &ms) : 0;
                if (!k) { t++; continue; }
                put(&w, from, t - from);
                put(&w, mark, time_text(mark, sizeof(mark), moved(ms, by), *t, t[k - 1]));
                from = t += k;
            }
            put(&w, from, end - from);
        }
        put(&w, "\n", 1);
    }
    return w.ok;
}

// ---------------------------------------------------------------------------

int sync_timed(const sync_t *s)
{
    int n = 0;
    for (int i = 0; i < s->count; i++) n += s->line[i].ms != SYNC_NONE;
    return n;
}

void sync_set(sync_t *s, int i, uint32_t ms)
{
    if (i < 0 || i >= s->count) return;
    if (ms != SYNC_NONE) ms = moved(ms, 5) / 10 * 10;
    if (s->line[i].ms == ms) return;
    s->line[i].ms = ms;
    s->changed = true;
}

void sync_shift(sync_t *s, int32_t by)
{
    for (int i = 0; i < s->count; i++) if (s->line[i].ms != SYNC_NONE) sync_set(s, i, moved(s->line[i].ms, by));
}

void sync_clear(sync_t *s)
{
    for (int i = 0; i < s->count; i++) sync_set(s, i, SYNC_NONE);
}

// Copies a line without the times inside it. Returns the length.
static size_t bare(const char *t, char *out, size_t size)
{
    size_t n = 0, left = strlen(t);
    uint32_t ms;
    while (left)
    {
        const size_t k = *t == '<' || *t == '[' ? inner(t, left, &ms) : 0;
        if (k) { t += k; left -= k; continue; }
        if (n + 1 < size) out[n++] = *t;
        else { while (n && ((uint8_t)out[n - 1] & 0xc0) == 0x80) n--; if (n && (uint8_t)out[n - 1] >= 0xc0) n--; break; }
        t++;
        left--;
    }
    out[n] = 0;
    return n;
}

void sync_drop_words(sync_t *s)
{
    for (int i = 0; i < s->count; i++)
    {
        // Lines with several times share their words; bare text stays as it is.
        char *t = s->text + s->line[i].text;
        if (s->line[i].text) bare(t, t, strlen(t) + 1);
    }
    s->words = false;
    s->changed = true;
}

void sync_show(const sync_t *s, int i, char *out, size_t size)
{
    const char *t = at(s, s->line[i].text);
    while (*t == ' ' || *t == '\t') t++;
    bare(t, out, size);
}

bool sync_edit(sync_t *s, int i, const char *text)
{
    bool ok = true;
    if (i < 0 || i >= s->count) return false;
    const uint32_t t = keep(s, text, strcspn(text, "\r\n"), &ok);
    if (!ok) return false;
    s->line[i].text = t;
    s->changed = true;
    return true;
}

bool sync_early(const sync_t *s, int i)
{
    if (s->line[i].ms == SYNC_NONE) return false;
    for (int k = i - 1; k >= 0; k--) if (s->line[k].ms != SYNC_NONE) return s->line[k].ms > s->line[i].ms;
    return false;
}

int sync_early_count(const sync_t *s)
{
    int n = 0;
    uint32_t last = 0;
    for (int i = 0; i < s->count; i++)
        if (s->line[i].ms != SYNC_NONE) { n += s->line[i].ms < last; last = s->line[i].ms; }
    return n;
}

int sync_at(const sync_t *s, uint32_t ms)
{
    int best = -1;
    for (int i = 0; i < s->count; i++)
        if (s->line[i].ms != SYNC_NONE && s->line[i].ms <= ms && (best < 0 || s->line[i].ms >= s->line[best].ms)) best = i;
    return best;
}
