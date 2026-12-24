// Text of many lines: one buffer, the starts of its lines on the page, undo,
// a selection and the clipboard. A key press lays out only the lines it can
// have changed, whatever the length of the text.
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"

enum { UNDO_BYTES = 48 * 1024, RECORD = 12, ROWS_MAX = 12, CELL = 16 };

struct editor {
    type_edit_t e;
    char *text;
    size_t length;
    uint32_t *line;             // starts; [lines] is the end of the text
    int lines, room, width;
    int mark, top;
    uint32_t revision, saved;
    // Undo: records of {at, removed, added, closed} and both texts, each
    // followed by its size so that the walk goes both ways.
    uint8_t *history;
    int used, now;              // [0, now) is applied
    bool closed;                // the next edit starts a new step
    uint32_t row[ROWS_MAX];
};

static char *clip;
static size_t clip_size;

// ---------------------------------------------------------------------------
// Lines

// Bytes of the line that starts here, without the newline. next: where the
// following line starts, or -1 at the end of the text.
static int fit(editor_t *e, int at, int *next)
{
    const char *s = e->text + at;
    char part[256];
    int n = 0, limit = (int)e->length - at;
    if (limit > (int)sizeof(part) - 4) limit = sizeof(part) - 4;
    while (n < limit && s[n] != '\n') n++;
    while (n > 0 && ((uint8_t)s[n] & 0xc0) == 0x80) n--;
    int take;
    if (!e->width)
    {
        // Squared paper: one letter a cell.
        int cells = 0;
        for (take = 0; take < n && cells < 14; cells++)
            do take++; while (take < n && ((uint8_t)s[take] & 0xc0) == 0x80);
    }
    else
    {
        int skip = n >= 4 && check_mark(s) ? 4 : 0;
        memcpy(part, s, n);
        part[n] = 0;
        take = skip + utext_fit(FONT_12, part + skip, e->width - (skip ? 14 : 0));
        if (take < n)
        {
            if (take <= skip) do take++; while (take < n && ((uint8_t)s[take] & 0xc0) == 0x80);
            // A Latin word is not torn apart; Hangul may break anywhere.
            if ((uint8_t)s[take] < 0x80 && s[take] != ' ')
            {
                int w = take;
                while (w > 0 && (uint8_t)s[w - 1] < 0x80 && s[w - 1] != ' ') w--;
                if (w > skip && take - w < 24) take = w;
            }
            else if (s[take] == ' ') take++;
        }
    }
    if (s[take] == '\n') *next = at + take + 1;
    else if (at + take < (int)e->length) *next = at + take;
    else *next = -1;
    return take;
}

static bool grow(editor_t *e, int need)
{
    if (need <= e->room) return true;
    int room = e->room ? e->room : 256;
    while (room < need) room *= 2;
    uint32_t *p = realloc(e->line, room * sizeof(*p));
    if (!p) return false;
    e->line = p;
    e->room = room;
    return true;
}

static int line_of(const editor_t *e, int at)
{
    int lo = 0, hi = e->lines - 1;
    while (lo < hi)
    {
        int mid = (lo + hi + 1) / 2;
        if ((int)e->line[mid] <= at) lo = mid; else hi = mid - 1;
    }
    return lo;
}

// at: first changed byte, removed/added: bytes before and after.
static void layout(editor_t *e, int at, int removed, int added)
{
    const int delta = added - removed;
    int first = e->lines ? line_of(e, at) : 0;
    if (first > 0) first--;         // a word may move back up
    // Old starts after the edit are candidates to meet again.
    int old = e->lines ? line_of(e, at + removed) + 1 : 0;
    int tail = e->lines > old ? e->lines - old : 0;
    if (!grow(e, e->lines + tail + 64)) return;
    uint32_t *keep = e->line + e->room - tail;
    memmove(keep, e->line + old, tail * sizeof(*keep));
    for (int i = 0; i < tail; i++) keep[i] += delta;
    int n = first, pos = first && e->lines ? (int)e->line[first] : 0, used = 0;
    while (pos >= 0)
    {
        while (used < tail && (int)keep[used] < pos) used++;
        if (used < tail && (int)keep[used] == pos && pos > at + added) break;
        if (n + 1 >= e->room - (tail - used))
        {
            int left = tail - used, room = e->room;
            uint32_t *p = realloc(e->line, room * 2 * sizeof(*p));
            if (!p) break;
            e->line = p;
            e->room = room * 2;
            keep = p + e->room - left;
            memmove(keep, p + room - left, left * sizeof(*p));
            tail = left;
            used = 0;
        }
        e->line[n++] = pos;
        int next;
        fit(e, pos, &next);
        pos = next;
    }
    if (pos >= 0)
    {
        memmove(e->line + n, keep + used, (tail - used) * sizeof(*keep));
        n += tail - used;
    }
    e->lines = n;
}

void editor_wrap(editor_t *e, int width)
{
    e->width = width;
    e->lines = 0;
    layout(e, 0, 0, 0);
    e->revision++;
}

int editor_lines(const editor_t *e) { return e->lines; }
int editor_line(const editor_t *e, int i, const char **text)
{
    if (i < 0 || i >= e->lines) return -1;
    int end = i + 1 < e->lines ? (int)e->line[i + 1] : (int)e->length;
    int from = e->line[i];
    if (end > from && e->text[end - 1] == '\n') end--;
    *text = e->text + from;
    return end - from;
}
int editor_caret_line(const editor_t *e)
{
    int i = line_of(e, e->e.caret);
    // Just after a wrapped line's last letter the caret stays on that line
    // while a syllable is open.
    if (i > 0 && e->e.composing && (int)e->line[i] == e->e.caret && e->text[e->e.caret - 1] != '\n') i--;
    return i;
}
int editor_caret(const editor_t *e) { return e->e.caret; }
bool editor_composing(const editor_t *e) { return e->e.composing; }
uint32_t editor_revision(const editor_t *e) { return e->revision; }

// ---------------------------------------------------------------------------
// Life

editor_t *editor_new(size_t capacity)
{
    editor_t *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->text = big_alloc(capacity);
    e->history = malloc(UNDO_BYTES);
    if (!e->text || !e->history || !grow(e, 256)) { editor_free(e); return NULL; }
    e->e = (type_edit_t){e->text, capacity, 0, false};
    e->text[0] = 0;
    e->mark = -1;
    e->width = 210;
    layout(e, 0, 0, 0);
    return e;
}

void editor_free(editor_t *e)
{
    if (!e) return;
    free(e->text);
    free(e->line);
    free(e->history);
    free(e);
}

bool editor_set(editor_t *e, const char *text, size_t n)
{
    if (n >= e->e.cap) return false;
    memcpy(e->text, text, n);
    e->text[n] = 0;
    e->length = strlen(e->text);
    e->e.caret = 0;
    e->e.composing = false;
    e->mark = -1;
    e->top = 0;
    e->used = e->now = 0;
    e->lines = 0;
    layout(e, 0, 0, 0);
    e->saved = ++e->revision;
    return true;
}

const char *editor_text(const editor_t *e, size_t *n) { if (n) *n = e->length; return e->text; }
bool editor_dirty(const editor_t *e) { return e->saved != e->revision; }
void editor_saved(editor_t *e) { e->saved = e->revision; }

// ---------------------------------------------------------------------------
// Undo

typedef struct { uint32_t at; uint16_t removed, added; uint32_t group; } record_t;
_Static_assert(sizeof(record_t) == RECORD, "undo record");
static uint32_t group;

static uint32_t tail_size(const editor_t *e, int end)
{
    uint32_t n;
    memcpy(&n, e->history + end - 4, 4);
    return n;
}

static void remember(editor_t *e, int at, const char *old, int removed, const char *new, int added)
{
    e->used = e->now;
    record_t r;
    if (!e->closed && e->now)
    {
        // Typing goes on where the last record ended: one step.
        int size = tail_size(e, e->now), from = e->now - size;
        memcpy(&r, e->history + from, sizeof(r));
        int keep = at - (int)r.at;
        if (r.group == group && keep >= 0 && keep + removed == r.added && r.removed + keep + added < 400 &&
            from + (int)sizeof(r) + r.removed + keep + added + 4 <= UNDO_BYTES)
        {
            uint8_t *p = e->history + from + sizeof(r) + r.removed + keep;
            memcpy(p, new, added);
            r.added = keep + added;
            memcpy(e->history + from, &r, sizeof(r));
            uint32_t n = sizeof(r) + r.removed + r.added + 4;
            memcpy(p + added, &n, 4);
            e->used = e->now = from + n;
            return;
        }
    }
    uint32_t n = sizeof(r) + removed + added + 4;
    if (n > UNDO_BYTES || removed > 65535 || added > 65535) { e->used = e->now = 0; return; }
    int drop = 0;
    while (e->now - drop + (int)n > UNDO_BYTES)
    {
        memcpy(&r, e->history + drop, sizeof(r));
        drop += sizeof(r) + r.removed + r.added + 4;
    }
    if (drop) memmove(e->history, e->history + drop, e->now - drop);
    e->now -= drop;
    if (e->closed) group++;
    r = (record_t){at, removed, added, group};
    uint8_t *p = e->history + e->now;
    memcpy(p, &r, sizeof(r));
    memcpy(p + sizeof(r), old, removed);
    memcpy(p + sizeof(r) + removed, new, added);
    memcpy(p + n - 4, &n, 4);
    e->used = e->now += n;
    e->closed = false;
}

static void put_back(editor_t *e, int at, int removed, const uint8_t *in, int added)
{
    memmove(e->text + at + added, e->text + at + removed, e->length - at - removed + 1);
    memcpy(e->text + at, in, added);
    e->length += added - removed;
    layout(e, at, removed, added);
    e->e.caret = at + added;
    e->e.composing = false;
    e->mark = -1;
    e->closed = true;
    e->revision++;
}

bool editor_undo(editor_t *e)
{
    bool any = false;
    uint32_t g = 0;
    while (e->now)
    {
        record_t r;
        int from = e->now - tail_size(e, e->now);
        memcpy(&r, e->history + from, sizeof(r));
        if (any && r.group != g) break;
        g = r.group;
        put_back(e, r.at, r.added, e->history + from + sizeof(r), r.removed);
        e->now = from;
        any = true;
    }
    return any;
}

bool editor_redo(editor_t *e)
{
    bool any = false;
    uint32_t g = 0;
    while (e->now < e->used)
    {
        record_t r;
        memcpy(&r, e->history + e->now, sizeof(r));
        if (any && r.group != g) break;
        g = r.group;
        put_back(e, r.at, r.removed, e->history + e->now + sizeof(r) + r.removed, r.added);
        e->now += sizeof(r) + r.removed + r.added + 4;
        any = true;
    }
    return any;
}

// ---------------------------------------------------------------------------
// Editing

static bool replace(editor_t *e, int at, int removed, const char *in, int added)
{
    if (e->length - removed + added >= e->e.cap) return false;
    remember(e, at, e->text + at, removed, in, added);
    memmove(e->text + at + added, e->text + at + removed, e->length - at - removed + 1);
    memcpy(e->text + at, in, added);
    e->length += added - removed;
    layout(e, at, removed, added);
    e->e.caret = at + added;
    e->e.composing = false;
    e->revision++;
    return true;
}

bool editor_selection(const editor_t *e, int *from, int *to)
{
    if (e->mark < 0 || e->mark == e->e.caret) return false;
    *from = e->mark < e->e.caret ? e->mark : e->e.caret;
    *to = e->mark < e->e.caret ? e->e.caret : e->mark;
    return true;
}

void editor_mark(editor_t *e, bool on)
{
    e->mark = on ? e->e.caret : -1;
}

static bool drop_selection(editor_t *e)
{
    int a, b;
    bool any = editor_selection(e, &a, &b);
    if (any) { e->closed = true; replace(e, a, b - a, "", 0); }
    e->mark = -1;
    return any;
}

void editor_seek(editor_t *e, int at)
{
    if (at > (int)e->length) at = e->length;
    type_seek(&e->e, at);
    e->closed = true;
}

static int column(editor_t *e, int line, int at)
{
    char part[256];
    int from = e->line[line], n = at - from;
    if (!e->width)
    {
        int c = 0;
        for (int i = from; i < at; i++) c += ((uint8_t)e->text[i] & 0xc0) != 0x80;
        return c * CELL;
    }
    if (n > (int)sizeof(part) - 1) n = sizeof(part) - 1;
    if (n < 0) n = 0;
    memcpy(part, e->text + from, n);
    part[n] = 0;
    int skip = n >= 4 && check_mark(part) ? 4 : 0;
    return utext_width(part + skip) + (skip ? 14 : 0);
}

// The offset in a line nearest to x pixels.
static int offset(editor_t *e, int line, int x)
{
    const char *s;
    int n = editor_line(e, line, &s), from = e->line[line], best = from, gap = 1 << 20;
    int skip = e->width && n >= 4 && check_mark(s) ? 4 : 0;
    for (int i = skip; i <= n; i++)
    {
        if (((uint8_t)s[i] & 0xc0) == 0x80) continue;
        int d = abs(column(e, line, from + i) - x);
        if (d < gap) { gap = d; best = from + i; }
        else if (d > gap) break;
    }
    // The end of a wrapped line is the start of the next one.
    if (line + 1 < e->lines && best == (int)e->line[line + 1] && best > from)
        do best--; while (((uint8_t)e->text[best] & 0xc0) == 0x80);
    return best;
}

static int want = -1;       // column kept while moving up and down

bool editor_key(editor_t *e, int what, const char *text)
{
    if (what == KEYS_NONE) return false;
    if (what != KEYS_UP && what != KEYS_DOWN) want = -1;
    switch (what)
    {
    case KEYS_LEFT: case KEYS_RIGHT:
        e->closed = true;
        return type_step(&e->e, what == KEYS_LEFT ? -1 : 1);
    case KEYS_UP: case KEYS_DOWN:
    {
        int line = editor_caret_line(e), to = line + (what == KEYS_UP ? -1 : 1);
        if (want < 0) want = column(e, line, e->e.caret);
        if (to < 0) editor_seek(e, 0);
        else if (to >= e->lines) editor_seek(e, e->length);
        else editor_seek(e, offset(e, to, want));
        return true;
    }
    case KEYS_CLOSE: return keys_apply(&e->e, what, text);
    case KEYS_ERASE:
        if (drop_selection(e)) return true;
        break;
    case KEYS_ENTER:
    {
        drop_selection(e);
        e->closed = true;
        // A check list goes on; an empty item ends it.
        int from = e->e.caret, at = from;
        while (from > 0 && e->text[from - 1] != '\n') from--;
        if (at - from >= 4 && check_mark(e->text + from))
        {
            if (at - from == 4) return replace(e, from, 4, "", 0);
            return replace(e, at, 0, "\n[ ] ", 5);
        }
        return replace(e, at, 0, "\n", 1);
    }
    default:
        drop_selection(e);
    }
    // The key works on the two characters before the caret at most. Compare
    // them with what is there afterwards; that is the edit.
    int at = e->e.caret, start = at > 12 ? at - 12 : 0;
    char before[16];
    memcpy(before, e->text + start, at - start);
    size_t was = e->length;
    if (what == KEYS_TEXT && *text == ' ') e->closed = true;
    if (!keys_apply(&e->e, what, text)) return false;
    e->length = strlen(e->text);
    int old = at - start, new = e->e.caret - start, same = 0;
    if (e->length == was && old == new && !memcmp(before, e->text + start, old)) return true;
    if (new < 0) new = 0;
    while (same < old && same < new && before[same] == e->text[start + same]) same++;
    while (same > 0 && ((uint8_t)before[same] & 0xc0) == 0x80 && same < old) same--;
    while (same > 0 && ((uint8_t)e->text[start + same] & 0xc0) == 0x80) same--;
    remember(e, start + same, before + same, old - same, e->text + start + same, new - same);
    layout(e, start + same, old - same, new - same);
    e->revision++;
    return true;
}

void editor_insert(editor_t *e, const char *text)
{
    drop_selection(e);
    e->closed = true;
    if (!replace(e, e->e.caret, 0, text, strlen(text))) toast(TX("더 쓸 자리가 없어요", "No room for more"));
    e->closed = true;
}

bool editor_cut(editor_t *e, bool remove)
{
    int a, b;
    if (!editor_selection(e, &a, &b)) return false;
    char *p = realloc(clip, b - a + 1);
    if (!p) return false;
    clip = p;
    clip_size = b - a;
    memcpy(clip, e->text + a, clip_size);
    clip[clip_size] = 0;
    if (remove) drop_selection(e);
    else e->mark = -1;
    return true;
}

bool editor_paste(editor_t *e)
{
    if (!clip_size) return false;
    editor_insert(e, clip);
    return true;
}

bool editor_find(editor_t *e, const char *what)
{
    const char *at = *what ? strstr(e->text + e->e.caret, what) : NULL;
    if (!at) at = *what ? strstr(e->text, what) : NULL;
    if (!at) return false;
    int from = at - e->text;
    editor_seek(e, from);
    e->mark = from;
    e->e.caret = from + strlen(what);
    return true;
}

void editor_toggle_check(editor_t *e)
{
    int caret = e->e.caret, from = caret;
    while (from > 0 && e->text[from - 1] != '\n') from--;
    int mark = check_mark(e->text + from);
    e->mark = -1;
    e->closed = true;
    if (!mark) { if (replace(e, from, 0, "[ ] ", 4)) e->e.caret = caret + 4; }
    else if (mark == 1) { replace(e, from, 4, "[x] ", 4); e->e.caret = caret < from + 4 ? from + 4 : caret; }
    else { replace(e, from, 4, "", 0); e->e.caret = caret - from >= 4 ? caret - 4 : from; }
    e->closed = true;
}

// ---------------------------------------------------------------------------
// Paper

static struct { int x, y, w, h; } area;

void editor_scroll(editor_t *e, int rows)
{
    int shown = area.h / CELL, max = e->lines - shown;
    e->top += rows;
    if (e->top > max) e->top = max;
    if (e->top < 0) e->top = 0;
}

int editor_top(const editor_t *e) { return e->top; }

int editor_at(const editor_t *e, int x, int y)
{
    int line = e->top + (y - area.y) / CELL;
    if (line < 0) line = 0;
    if (line >= e->lines) return e->length;
    return offset((editor_t *)e, line, x - area.x);
}

void editor_sheet(editor_t *e, int s, int x, int y, int w, int h, int style, bool all, bool caret)
{
    area.x = x; area.y = y; area.w = w; area.h = h;
    const int rows = h / CELL, at = editor_caret_line(e);
    if (caret)
    {
        if (at < e->top) e->top = at;
        if (at >= e->top + rows) e->top = at - rows + 1;
    }
    int a = -1, b = -1;
    editor_selection(e, &a, &b);
    const uint16_t paper = T->panel, rule = blend(paper, T->accent, 70), soft = blend(paper, T->accent, 40);
    for (int i = 0; i < rows && i < ROWS_MAX; i++)
    {
        const char *t = "";
        int line = e->top + i, n = editor_line(e, line, &t), from = n >= 0 ? (int)e->line[line] : 0;
        if (n < 0) n = 0;
        if (n > 250) n = 250;
        char part[256];
        memcpy(part, t, n);
        part[n] = 0;
        const bool here = caret && line == at, picked = line < e->lines && b > from && a < from + n + (n == 0);
        uint32_t key = hi(hi(hs(hi(hi(31, style), line < e->lines), part), here ? e->e.caret * 2 + e->e.composing : -1),
                          picked ? hi(a, b) : 0);
        if (!all && e->row[i] == key) continue;
        e->row[i] = key;
        const int ry = y + i * CELL;
        rect(s, x - 2, ry, w + 4, CELL, paper);
        if (style == SHEET_GRID)
        {
            for (int c = 0; c <= w / CELL; c++) rect(s, x + c * CELL, ry, 1, CELL, soft);
            rect(s, x, ry + CELL - 1, w / CELL * CELL + 1, 1, soft);
        }
        else if (style == SHEET_LINED) rect(s, x - 2, ry + CELL - 1, w + 4, 1, rule);
        if (picked)
        {
            int left = a > from ? column(e, line, a) : 0, right = b < from + n ? column(e, line, b) : column(e, line, from + n) + 3;
            rect(s, x + left, ry + 1, right - left, CELL - 2, blend(paper, T->accent, 90));
        }
        if (e->width)
        {
            int mark = n >= 4 ? check_mark(part) : 0, tx = x;
            uint16_t ink = mark == 2 ? T->sub : T->text;
            if (mark) { draw_check(s, x, ry + 3, mark, ink, paper); tx += 14; }
            label(s, tx, ry + 2, w - (tx - x) + 14, part + (mark ? 4 : 0), ink, LEFT);
        }
        else
            for (int c = 0, at_ = 0; at_ < n; c++)
            {
                char one[5] = {0};
                int m = 0;
                do one[m++] = part[at_++]; while (at_ < n && m < 4 && ((uint8_t)part[at_] & 0xc0) == 0x80);
                label(s, x + c * CELL + 1, ry + 2, CELL, one, T->text, CENTER);
            }
        if (here)
        {
            int cx = x + column(e, line, e->e.caret);
            rect(s, cx, ry + 1, 1, CELL - 3, T->accent);
            rect(s, cx - 1, ry + 1, 3, 1, T->accent);
            rect(s, cx - 1, ry + CELL - 3, 3, 1, T->accent);
            if (e->e.composing) rect(s, cx - 11, ry + CELL - 3, 10, 1, T->accent);
        }
    }
}
