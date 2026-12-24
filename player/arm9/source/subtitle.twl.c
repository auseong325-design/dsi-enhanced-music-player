#include "subtitle.h"
#include "preferences.h"
#include "utext.h"
#include "view_stream.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

enum { LANGS = 8, MAX_BYTES = 2 * 1024 * 1024, BLOCK = 32768, LIMIT = 60000 };
enum { CUE_BITS = 17, GAP_BITS = 10, MAX_GAP = (1 << GAP_BITS) - 1, MAX_PAGES = 15 };
enum { MAX_ROWS = 32, CUE_TEXT = 480 };

typedef struct { uint32_t start, end, text; } cue_t;
typedef struct {
    uint32_t cues, table, count, first[LANGS + 1];
    char name[LANGS][24];
    uint8_t code[LANGS];
} info_t;
extern int music_subtitle(const void *, size_t, int, void *, size_t, const uint16_t *, info_t *,
                          void (*)(void));
extern const uint16_t cp949_table[126 * 190];

static struct {
    char *text;             // The block: text, then the sorted cues
    const cue_t *cues;
    info_t info;
    int lang, offset;
    int32_t from, until;    // The answer below holds in between
    int shown;
    // Rows of the last cue that was laid out
    int cue, gap, rows;
    uint16_t row[MAX_ROWS];
    char work[2 * (CUE_TEXT + MAX_ROWS) + 16], out[2 * CUE_TEXT + 2];
} sub;
static int face = FONT_12, room = SUBTITLE_WIDTH;

static void forget(void)
{
    sub.from = 0;
    sub.until = -1;
    sub.shown = sub.cue = -1;
}

void subtitle_close(void)
{
    free(sub.text);
    sub.text = NULL;
    sub.cues = NULL;
    memset(&sub.info, 0, sizeof(sub.info));
    sub.lang = sub.offset = 0;
    forget();
}

// ---- The file -----------------------------------------------------------

static int tag_language(const char *s, size_t n)
{
    static const struct { char name[10]; uint8_t code; } tags[] = {
        {"ko", 1}, {"kor", 1}, {"kr", 1}, {"korean", 1}, {"한국어", 1}, {"한글", 1},
        {"en", 2}, {"eng", 2}, {"us", 2}, {"english", 2}, {"영어", 2},
    };
    for (unsigned i = 0; i < sizeof(tags) / sizeof(*tags); i++)
        if (strlen(tags[i].name) == n && !strncasecmp(s, tags[i].name, n)) return tags[i].code;
    return 0;
}

// How well a file name suits the film. 0: another file. The kind of format
// is left in *kind.
static int rate(const char *name, const char *film, size_t base, int *kind)
{
    static const struct { char ext[5]; uint8_t kind, rank; } types[] = {
        {".smi", 0, 5}, {".srt", 1, 4}, {".ass", 2, 3}, {".ssa", 2, 2}, {".vtt", 3, 1},
    };
    if (strncasecmp(name, film, base)) return 0;
    const char *tail = name + base, *dot = strrchr(tail, '.');
    if (!dot) return 0;
    int rank = 0;
    for (unsigned i = 0; i < sizeof(types) / sizeof(*types); i++)
        if (!strcasecmp(dot, types[i].ext))
        {
            rank = types[i].rank;
            *kind = types[i].kind;
        }
    if (!rank) return 0;
    if (dot == tail) return 3 * 8 + rank;
    // One or two words in between. An unknown one must look like a word,
    // or "film.2.smi" would run with "film.avi".
    int code = 0, words = 0;
    bool plain = *tail == '.';
    if (!strchr("._- ([", *tail)) return 0;
    for (const char *p = tail; p < dot;)
    {
        size_t n = strcspn(++p, "._- ()[]");
        if (p + n > dot) break;
        if (n && !code) code = tag_language(p, n);
        if (n) words++;
        for (size_t i = 0; i < n; i++) plain &= (p[i] | 32) >= 'a' && (p[i] | 32) <= 'z';
        p += n;
    }
    if (words < 1 || words > 2 || (!code && !plain)) return 0;
    return (code == (language_en ? 2 : 1) ? 4 : code ? 2 : 1) * 8 + rank;
}

// The best file below a rating: 0 when there is none.
static int choose(char path[512], size_t dir, const char *film, size_t base, int below,
                  int *kind, void (*pump)(void))
{
    char saved = path[dir];
    path[dir] = 0;
    DIR *d = opendir(path);
    path[dir] = saved;
    int best = 0;
    unsigned seen = 0;
    for (struct dirent *e; d && (e = readdir(d));)
    {
        if (++seen % 32 == 0 && pump) pump();
        int k = 0, r = rate(e->d_name, film, base, &k);
        if (r <= best || r >= below || dir + strlen(e->d_name) >= 512) continue;
        strcpy(path + dir, e->d_name);
        best = r;
        *kind = k;
    }
    if (d) closedir(d);
    return view_cancelled() ? 0 : best;
}

static char *read_file(const char *path, int *size, void (*pump)(void))
{
    int fd = open(path, O_RDONLY);
    off_t n = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
    char *raw = NULL;
    if (n > 0 && n <= MAX_BYTES && lseek(fd, 0, SEEK_SET) == 0)
        raw = aligned_alloc(32, ((size_t)n + 511) & ~(size_t)511);
    for (off_t at = 0; raw && at < n;)
    {
        size_t want = n - at < BLOCK ? (size_t)(n - at) : BLOCK;
        if (pump) pump();
        if (view_cancelled() || read(fd, raw + at, want) != (ssize_t)want)
        {
            free(raw);
            raw = NULL;
        }
        at += want;
    }
    if (fd >= 0) close(fd);
    *size = (int)n;
    return raw;
}

static bool load(const char *path, int kind, void (*pump)(void))
{
    int size;
    char *raw = read_file(path, &size, pump);
    if (!raw) return false;
    // Markup takes more room than the table in nearly every file. If not,
    // the first pass has measured the second one.
    int cap = (size + 1024) & ~3, used = 0;
    for (int pass = 0; pass < 2 && !sub.text; pass++)
    {
        if (!(sub.text = malloc(cap))) break;
        used = music_subtitle(raw, size, kind, sub.text, cap, cp949_table, &sub.info, pump);
        if (used > 0 && sub.info.cues) break;
        free(sub.text);
        sub.text = NULL;
        if (used >= 0) break;
        cap = -used;
    }
    free(raw);
    if (!sub.text) return false;
    char *exact = realloc(sub.text, used);
    if (exact) sub.text = exact;
    sub.cues = (const cue_t *)(sub.text + sub.info.table);
    return true;
}

bool subtitle_open(const char *movie_path, void (*pump)(void))
{
    subtitle_close();
    static char path[512], film[256];
    const char *slash = strrchr(movie_path, '/');
    size_t dir = slash ? (size_t)(slash - movie_path) + 1 : 0;
    const char *dot = strrchr(movie_path + dir, '.');
    size_t base = dot ? (size_t)(dot - movie_path) - dir : strlen(movie_path + dir);
    if (!dir || dir >= sizeof(path) - 1 || !base || base >= sizeof(film)) return false;
    memcpy(film, movie_path + dir, base);
    memcpy(path, movie_path, dir);
    int kind = 0, rating = 99;
    for (int tries = 0; tries < 4 && !sub.text; tries++)
    {
        rating = choose(path, dir, film, base, rating, &kind, pump);
        if (!rating || view_cancelled()) return false;
        load(path, kind, pump);
    }
    if (!sub.text) return false;
    int want = language_en ? 2 : 1;
    for (int i = (int)sub.info.count - 1; i >= 0; i--)
        if (sub.info.code[i] == want) sub.lang = i;
    return true;
}

// ---- Lines --------------------------------------------------------------

void subtitle_layout(int font, int width)
{
    face = font;
    room = width < 32 ? 32 : width > 256 ? 256 : width;
    forget();
}

static int measure(char *s, size_t n)
{
    char keep = s[n];
    s[n] = 0;
    int w = utext_width_font(face, s);
    s[n] = keep;
    return w;
}

static size_t skip_char(const char *s)
{
    size_t n = 1;
    while ((s[n] & 0xC0) == 0x80) n++;
    return n;
}

static void add_row(char *s)
{
    if (sub.rows < MAX_ROWS) sub.row[sub.rows++] = s - sub.work;
}

// Divide a paragraph that is too wide. Two lines of similar width read
// better than a full one and a rest.
static void wrap(char *s)
{
    int width = utext_width_font(face, s);
    if (width > room && width <= 2 * room)
    {
        size_t half = utext_fit(face, s, width / 2);
        char *left = s + half, *right = strchr(s + half, ' '), *cut = NULL;
        while (left > s && *left != ' ') left--;
        int a = left > s ? measure(s, left - s) : -1;
        int b = right ? measure(s, right - s) : -1;
        if (a > 0 && width - a <= room) cut = left;
        if (b > 0 && b <= room && (!cut || b - (width - b) < (width - a) - a)) cut = right;
        if (cut)
        {
            *cut = 0;
            add_row(s);
            add_row(cut + 1);
            return;
        }
    }
    while (*s && sub.rows < MAX_ROWS)
    {
        add_row(s);
        size_t n = utext_fit(face, s, room);
        if (!n) n = skip_char(s);
        if (!s[n]) return;
        char *cut = s + n;
        while (cut > s && *cut != ' ') cut--;
        if (cut > s)
        {
            *cut = 0;
            s = cut + 1;
            continue;
        }
        // No space: Japanese, Chinese or a very long word. The work buffer
        // has room for one more end per row.
        cut = s + n;
        memmove(cut + 1, cut, strlen(cut) + 1);
        *cut = 0;
        s = cut + 1;
    }
}

// The text of a cue as rows behind the ones that are there.
static char *add_cue(char *at, int cue)
{
    const char *src = sub.text + (sub.cues[cue].text & 0xFFFFFF);
    size_t n = strnlen(src, CUE_TEXT);
    memcpy(at, src, n);
    at[n] = 0;
    int lines = 1;
    bool fits = true, speech = *at == '-';
    for (char *p = at, *end; p; p = end ? end + 1 : NULL)
    {
        end = strchr(p, '\n');
        fits = fits && measure(p, end ? (size_t)(end - p) : strlen(p)) <= room;
        if (!end) break;
        lines++;
        speech |= end[1] == '-';
    }
    // A sentence that was cut for a wide screen flows again.
    if ((!fits || lines > SUBTITLE_ROWS) && !speech)
    {
        for (char *p = at; (p = strchr(p, '\n'));) *p = ' ';
        fits = false;
    }
    for (char *p = at, *end; p; p = end)
    {
        end = strchr(p, '\n');
        if (end) *end++ = 0;
        size_t rest = end ? strlen(end) + 1 : 0;
        // wrap() may move the text behind this paragraph by a few bytes.
        if (fits) add_row(p);
        else if (!rest) wrap(p);
        else
        {
            static char later[CUE_TEXT + 1];
            memcpy(later, end, rest);
            wrap(p);
            p = sub.work + sub.row[sub.rows - 1];
            end = p + strlen(p) + 1;
            memcpy(end, later, rest);
        }
    }
    char *last = sub.work + sub.row[sub.rows - 1];
    return last + strlen(last) + 1;
}

// gap: the older cue that is still shown is this far in front, 0 for none.
static int lay_out(int cue, int gap)
{
    if (sub.cue == cue && sub.gap == gap) return sub.rows;
    sub.cue = cue;
    sub.gap = gap;
    sub.rows = 0;
    char *at = sub.work;
    if (gap) at = add_cue(at, cue - gap);
    add_cue(at, cue);
    return sub.rows;
}

// ---- Time ---------------------------------------------------------------

int subtitle_find(uint32_t ms)
{
    if (!sub.text) return -1;
    int32_t t = ms > INT32_MAX - LIMIT ? INT32_MAX - LIMIT : (int32_t)ms;
    t -= sub.offset;
    if (t >= sub.from && t < sub.until) return sub.shown;

    const cue_t *c = sub.cues;
    int lo = sub.info.first[sub.lang], hi = sub.info.first[sub.lang + 1];
    const int first = lo, end = hi;
    while (lo < hi)
    {
        int mid = (lo + hi) / 2;
        if ((int32_t)c[mid].start <= t) lo = mid + 1;
        else hi = mid;
    }
    // lo is the next cue. Go back for the newest two that have not ended.
    int32_t until = lo < end ? (int32_t)c[lo].start : INT32_MAX;
    int cue = -1, gap = 0;
    for (int i = lo - 1; i >= first && i >= lo - 1 - MAX_GAP && !gap; i--)
    {
        if ((int32_t)c[i].end <= t) continue;
        if (cue >= 0 && !strcmp(sub.text + (c[i].text & 0xFFFFFF),
                                sub.text + (c[cue].text & 0xFFFFFF))) continue;
        if ((int32_t)c[i].end < until) until = c[i].end;
        if (cue < 0) cue = i;
        else gap = cue - i;
    }
    sub.from = t;
    sub.until = until;
    sub.shown = -1;
    if (cue < 0) return -1;

    int rows = lay_out(cue, gap);
    // The older one has been read. It comes back when the new one is over.
    if (rows > SUBTITLE_ROWS && gap && c[cue - gap].start < c[cue].start)
    {
        gap = 0;
        rows = lay_out(cue, 0);
    }
    int pages = (rows + SUBTITLE_ROWS - 1) / SUBTITLE_ROWS, page = 0;
    if (pages > MAX_PAGES) pages = MAX_PAGES;
    if (pages > 1)
    {
        int32_t start = c[lo - 1].start, step = (until - start) / pages;
        if (step < 1) step = 1;
        page = (t - start) / step;
        if (page >= pages) page = pages - 1;
        if (page < pages - 1) sub.until = start + (page + 1) * step;
    }
    return sub.shown = cue | gap << CUE_BITS | page << (CUE_BITS + GAP_BITS);
}

const char *subtitle_text(int cue)
{
    int index = cue & ((1 << CUE_BITS) - 1), gap = cue >> CUE_BITS & MAX_GAP;
    int row = (cue >> (CUE_BITS + GAP_BITS)) * SUBTITLE_ROWS;
    sub.out[0] = 0;
    if (!sub.text || cue < 0 || index >= (int)sub.info.cues || gap > index) return sub.out;
    int rows = lay_out(index, gap);
    char *p = sub.out;
    for (int i = row; i < rows && i < row + SUBTITLE_ROWS; i++)
    {
        if (p > sub.out) *p++ = '\n';
        p = stpcpy(p, sub.work + sub.row[i]);
    }
    return sub.out;
}

void subtitle_shift(int ms)
{
    int v = sub.offset + ms;
    sub.offset = v > LIMIT ? LIMIT : v < -LIMIT ? -LIMIT : v;
}

int subtitle_offset(void) { return sub.offset; }
int subtitle_languages(void) { return sub.info.count; }
int subtitle_current(void) { return sub.lang; }

const char *subtitle_language_name(int n)
{
    return n >= 0 && n < (int)sub.info.count ? sub.info.name[n] : "";
}

void subtitle_language(int n)
{
    if (n < 0 || n >= (int)sub.info.count) return;
    sub.lang = n;
    forget();
}
