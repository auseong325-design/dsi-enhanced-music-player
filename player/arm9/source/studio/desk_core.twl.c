#include <stdio.h>
#include <string.h>
#include "desk_core.h"

// ---------------------------------------------------------------------------
// Dates

int desk_month_days(int y, int m)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    return m == 2 && !(y % 4) && (y % 100 || !(y % 400)) ? 29 : days[m - 1];
}

int32_t desk_day(int y, int m, int d)
{
    if (y < 1900 || y > 2199 || d < 1 || d > desk_month_days(y, m)) return NO_DAY;
    if (m < 3) { y--; m += 12; }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 730426;
}

void desk_date(int32_t day, int *y, int *m, int *d)
{
    int year = 1900, month = 1;
    int32_t left = day + 36524;     // since 1900-01-01
    if (left < 0) left = 0;
    for (;; year++)
    {
        int n = desk_month_days(year, 2) + 337;
        if (left < n) break;
        left -= n;
    }
    for (; left >= desk_month_days(year, month); month++) left -= desk_month_days(year, month);
    *y = year; *m = month; *d = left + 1;
}

int desk_weekday(int32_t day) { return ((day + 6) % 7 + 7) % 7; }

const char *desk_holiday(int y, int m, int d, bool english)
{
    // from: a public holiday since. moves: a weekend gives the Monday off since.
    static const struct { uint8_t m, d; uint16_t from, moves; const char *ko, *en; } days[] = {
        {1, 1, 1950, 9999, "신정", "New Year's Day"}, {3, 1, 1950, 2022, "삼일절", "Independence Day"},
        {5, 1, 2026, 2026, "노동절", "Labour Day"}, {5, 5, 1975, 2015, "어린이날", "Children's Day"},
        {6, 6, 1956, 9999, "현충일", "Memorial Day"}, {7, 17, 2026, 2026, "제헌절", "Constitution Day"},
        {8, 15, 1950, 2021, "광복절", "Liberation Day"}, {10, 3, 1950, 2021, "개천절", "Foundation Day"},
        {10, 9, 2013, 2021, "한글날", "Hangul Day"}, {12, 25, 1950, 2023, "성탄절", "Christmas"}
    };
    const int32_t day = desk_day(y, m, d);
    if (day == NO_DAY) return NULL;
    for (unsigned i = 0; i < sizeof(days) / sizeof(*days); i++)
    {
        if (y < days[i].from) continue;
        if (days[i].m == m && days[i].d == d) return english ? days[i].en : days[i].ko;
        const int32_t it = desk_day(y, days[i].m, days[i].d);
        const int w = desk_weekday(it);
        if (y >= days[i].moves && ((w == 6 && day == it + 2) || (w == 0 && day == it + 1)))
            return english ? "Day in lieu" : "대체공휴일";
    }
    return NULL;
}

void desk_until(int32_t day, int32_t today, char *out, size_t size)
{
    int n = day - today;
    if (!n) snprintf(out, size, "D-Day");
    else snprintf(out, size, "D%c%d", n > 0 ? '-' : '+', n > 0 ? n : -n);
}

// ---------------------------------------------------------------------------
// Lists as text

static bool space(char c) { return c == ' ' || c == '\t'; }
static const char *skip(const char *s, const char *end) { while (s < end && space(*s)) s++; return s; }

static const char *number(const char *s, const char *end, int most, int *out)
{
    int n = 0, v = 0;
    while (s < end && n < most && *s >= '0' && *s <= '9') { v = v * 10 + *s++ - '0'; n++; }
    *out = v;
    return n && !(s < end && *s >= '0' && *s <= '9') ? s : NULL;
}

// One of - . / or the Korean word, which may have a space behind it.
static const char *between(const char *s, const char *end, const char *word, char *mark)
{
    if (s < end && (*s == '-' || *s == '.' || *s == '/')) { *mark = *s; return s + 1; }
    if (end - s >= 3 && !memcmp(s, word, 3)) { *mark = 'k'; return skip(s + 3, end); }
    return NULL;
}

// A date at the start of the text and the space behind it. Bytes used, or 0.
// 2026-12-24, 2026.12.24, 2026/12/24, 2026년 12월 24일, and without a year
// 12/24, 12월 24일 and (in Days.txt) 12-24.
static int date_at(const char *s, const char *end, int kind, int32_t today, int32_t *day, bool *yearly)
{
    int a, b, c;
    char mark, mark2;
    const char *p = number(s, end, 4, &a), *q;
    if (!p) return 0;
    *yearly = false;
    if (a >= 1900)
    {
        if (!(p = between(p, end, "년", &mark)) || !(p = number(p, end, 2, &b)) || !(p = between(p, end, "월", &mark2)) ||
            !(p = number(p, end, 2, &c)) || (*day = desk_day(a, b, c)) == NO_DAY) return 0;
        if (mark2 == '.' && p < end && *p == '.') p++;
    }
    else
    {
        if (!(p = between(p, end, "월", &mark)) || mark == '.' || (mark == '-' && kind != LIST_DAYS) ||
            !(p = number(p, end, 2, &c))) return 0;
        // 29 February counts as the last day of the month in other years.
        if (a < 1 || a > 12 || c < 1 || c > desk_month_days(2000, a)) return 0;
        if (mark == 'k' && !(end - p >= 3 && !memcmp(p, "일", 3))) return 0;
        mark2 = mark;
        int y, m, d;
        desk_date(today, &y, &m, &d);
        for (int k = 0; k < 2; k++, y++)
        {
            int last = desk_month_days(y, a);
            *day = desk_day(y, a, c < last ? c : last);
            // A list entry of last week is late, not eleven months away.
            if (*day >= today - (kind == LIST_DAYS ? 0 : 180)) break;
        }
        *yearly = kind == LIST_DAYS;
    }
    if (mark2 == 'k')
    {
        if (!(end - p >= 3 && !memcmp(p, "일", 3))) return 0;
        p += 3;
    }
    if (p < end && *p != ':' && *p != ',' && !space(*p)) return 0;
    if (p < end && !space(*p)) p++;
    q = skip(p, end);
    return (int)(q - s);
}

typedef struct { const char *start, *box, *date, *text, *end; int32_t day; bool done, yearly; } line_t;

static void look(const lines_t *l, size_t at, line_t *r)
{
    const char *all = l->text + l->len, *s = l->text + at;
    const char *end = memchr(s, '\n', all - s);
    r->start = s;
    r->end = end ? end : all;
    while (r->end > s && (space(r->end[-1]) || r->end[-1] == '\r')) r->end--;
    s = skip(s, r->end);
    if (r->end - s > 2 && (*s == '-' || *s == '*') && s[1] == ' ') s = skip(s + 2, r->end);
    r->box = NULL;
    r->done = r->yearly = false;
    r->day = NO_DAY;
    if (l->kind == LIST_TODO && r->end - s >= 2 && *s == '[')
    {
        const char *in = s + 1;
        const bool blank = *in == ']', mark = !blank && r->end - s >= 3 && s[2] == ']' && strchr(" xXvV*oO", *in);
        if (blank || mark)
        {
            r->box = s;
            r->done = mark && *in != ' ';
            s = skip(s + (blank ? 2 : 3), r->end);
        }
    }
    r->date = s;
    s += date_at(s, r->end, l->kind, l->today, &r->day, &r->yearly);
    if (s == r->date) r->day = NO_DAY;
    r->text = s;
}

static void index_lines(lines_t *l)
{
    l->count = 0;
    for (size_t at = 0; at < l->len && l->count < LIST_MAX;)
    {
        line_t r;
        look(l, at, &r);
        if (l->kind == LIST_DAYS ? r.day != NO_DAY : r.end > r.date) l->at[l->count++] = at;
        const char *next = memchr(l->text + at, '\n', l->len - at);
        if (!next) break;
        at = next + 1 - l->text;
    }
}

void lines_open(lines_t *l, char *buffer, size_t cap, size_t len, int kind, int32_t today)
{
    *l = (lines_t){.text = buffer, .len = len < cap ? len : cap - 1, .cap = cap < LIST_BYTES + 1 ? cap : LIST_BYTES + 1, .kind = kind,
                   .today = today};
    if (l->len > l->cap - 1) l->len = l->cap - 1;
    l->text[l->len] = 0;
    index_lines(l);
}

bool lines_get(const lines_t *l, int i, line_entry_t *out)
{
    if ((unsigned)i >= (unsigned)l->count) return false;
    line_t r;
    look(l, l->at[i], &r);
    *out = (line_entry_t){r.text, (int)(r.end - r.text), r.day, r.done, r.yearly};
    return true;
}

static bool splice(lines_t *l, size_t at, size_t drop, const char *put, size_t n)
{
    if (l->len - drop + n > l->cap - 1) return false;
    memmove(l->text + at + n, l->text + at + drop, l->len - at - drop);
    memcpy(l->text + at, put, n);
    l->len += n - drop;
    l->text[l->len] = 0;
    index_lines(l);
    return true;
}

bool lines_done(lines_t *l, int i, bool done)
{
    if ((unsigned)i >= (unsigned)l->count) return false;
    line_t r;
    look(l, l->at[i], &r);
    if (r.box)
    {
        if (r.box[1] == ']') return splice(l, r.box + 1 - l->text, 0, done ? "x" : " ", 1);
        l->text[r.box + 1 - l->text] = done ? 'x' : ' ';
        return true;
    }
    return splice(l, r.date - l->text, 0, done ? "[x] " : "[ ] ", 4);
}

// The entry as it is written: the date and the text, on one line.
static int compose(const lines_t *l, const char *text, int32_t day, bool yearly, char *out, size_t size)
{
    const char *end = text + strcspn(text, "\n");
    text = skip(text, end);
    int32_t given;
    bool every;
    int n = date_at(text, end, l->kind, l->today, &given, &every);
    if (n) { text += n; day = given; yearly = every; }
    while (end > text && space(end[-1])) end--;
    if (text == end || (l->kind == LIST_DAYS && day == NO_DAY)) return 0;
    int y, m, d, k = 0;
    if (day != NO_DAY)
    {
        desk_date(day, &y, &m, &d);
        k = yearly && l->kind == LIST_DAYS ? snprintf(out, size, "%02d-%02d ", m, d) : snprintf(out, size, "%04d-%02d-%02d ", y, m, d);
    }
    size_t rest = end - text;
    if (rest > size - 1 - k)
        for (rest = size - 1 - k; rest && ((uint8_t)text[rest] & 0xc0) == 0x80; ) rest--;
    memcpy(out + k, text, rest);
    return k + (int)rest;
}

enum { ENTRY = 320 };

bool lines_set(lines_t *l, int i, const char *text, int32_t day, bool yearly)
{
    char line[ENTRY];
    if ((unsigned)i >= (unsigned)l->count) return false;
    int n = compose(l, text, day, yearly, line, sizeof(line));
    if (!n) return false;
    line_t r;
    look(l, l->at[i], &r);
    return splice(l, r.date - l->text, r.end - r.date, line, n);
}

bool lines_add(lines_t *l, const char *text, int32_t day, bool yearly)
{
    char line[ENTRY + 8] = "";
    if (l->count == LIST_MAX) return false;
    int k = 0;
    if (l->len && l->text[l->len - 1] != '\n') line[k++] = '\n';
    if (l->kind == LIST_TODO) { memcpy(line + k, "[ ] ", 4); k += 4; }
    int n = compose(l, text, day, yearly, line + k, ENTRY);
    if (!n) return false;
    line[k + n] = '\n';
    return splice(l, l->len, 0, line, k + n + 1);
}

bool lines_remove(lines_t *l, int i)
{
    if ((unsigned)i >= (unsigned)l->count) return false;
    const char *s = l->text + l->at[i], *end = memchr(s, '\n', l->len - l->at[i]);
    return splice(l, l->at[i], end ? end + 1 - s : l->text + l->len - s, "", 0);
}

// ---------------------------------------------------------------------------
// Numbers

static bool zero(const num_t *n) { return !n->d[0]; }

// Digits with a value of 0.b0b1b2.. x 10^exp, rounded half up to n places.
static num_t rounded(bool neg, int exp, const uint8_t *b, int count, int places)
{
    num_t r = {.neg = neg};
    int lead = 0;
    while (lead < count && !b[lead]) lead++;
    if (lead == count || places < 0) return r;
    b += lead; count -= lead; exp -= lead;
    if (places > NUM_DIGITS) places = NUM_DIGITS;
    for (int i = 0; i < places && i < count; i++) r.d[i] = b[i];
    if (places < count && b[places] >= 5)
    {
        int i = places - 1;
        while (i >= 0 && ++r.d[i] == 10) r.d[i--] = 0;
        if (i < 0)
        {
            memset(r.d, 0, sizeof(r.d));
            r.d[0] = 1;
            exp++;
        }
    }
    r.exp = exp;
    if (!r.d[0]) r = (num_t){0};
    return r;
}

static int larger(const num_t *a, const num_t *b)      // of the magnitudes
{
    if (zero(a) || zero(b)) return zero(b) - zero(a);
    if (a->exp != b->exp) return a->exp > b->exp ? 1 : -1;
    return memcmp(a->d, b->d, NUM_DIGITS);
}

static num_t sum(const num_t *a, const num_t *b)
{
    if (zero(a)) return *b;
    if (zero(b)) return *a;
    if (larger(a, b) < 0) { const num_t *t = a; a = b; b = t; }
    enum { ROOM = 2 * NUM_DIGITS + 2 };
    uint8_t w[ROOM] = {0};
    int gap = a->exp - b->exp;
    if (gap > NUM_DIGITS) return *a;
    memcpy(w + 1, a->d, NUM_DIGITS);
    const bool minus = a->neg != b->neg;
    int carry = 0;
    for (int i = ROOM - 1; i >= 0; i--)
    {
        int k = i - 1 - gap, v = k >= 0 && k < NUM_DIGITS ? b->d[k] : 0;
        v = minus ? w[i] - v - carry : w[i] + v + carry;
        carry = minus ? v < 0 : v > 9;
        w[i] = minus ? v + 10 * carry : v - 10 * carry;
    }
    return rounded(a->neg, a->exp + 1, w, ROOM, NUM_DIGITS);
}

static num_t product(const num_t *a, const num_t *b)
{
    uint8_t w[2 * NUM_DIGITS] = {0};
    if (zero(a) || zero(b)) return (num_t){0};
    for (int i = NUM_DIGITS - 1; i >= 0; i--)
    {
        int carry = 0;
        if (!a->d[i]) continue;
        for (int j = NUM_DIGITS - 1; j >= 0; j--)
        {
            int v = w[i + j + 1] + a->d[i] * b->d[j] + carry;
            carry = v / 10;
            w[i + j + 1] = v - carry * 10;
        }
        w[i] += carry;
    }
    return rounded(a->neg != b->neg, a->exp + b->exp, w, 2 * NUM_DIGITS, NUM_DIGITS);
}

static num_t quotient(const num_t *a, const num_t *b)
{
    // Long division: rest keeps one more place than the divisor.
    uint8_t w[NUM_DIGITS + 2], rest[NUM_DIGITS + 1] = {0};
    if (zero(a)) return (num_t){0};
    memcpy(rest + 1, a->d, NUM_DIGITS);
    for (int i = 0; i < NUM_DIGITS + 2; i++)
    {
        w[i] = 0;
        while (rest[0] || memcmp(rest + 1, b->d, NUM_DIGITS) >= 0)
        {
            int borrow = 0;
            for (int j = NUM_DIGITS; j >= 0; j--)
            {
                int v = rest[j] - (j ? b->d[j - 1] : 0) - borrow;
                borrow = v < 0;
                rest[j] = v + 10 * borrow;
            }
            w[i]++;
        }
        memmove(rest, rest + 1, NUM_DIGITS);
        rest[NUM_DIGITS] = 0;
    }
    return rounded(a->neg != b->neg, a->exp - b->exp + 1, w, NUM_DIGITS + 2, NUM_DIGITS);
}

void num_text(const num_t *n, char out[20])
{
    // At most 12 digits, counting the 0 before the point.
    num_t r = zero(n) ? *n : rounded(n->neg, n->exp, n->d, NUM_DIGITS, n->exp > 0 ? CALC_DIGITS : CALC_DIGITS - 1 + n->exp);
    if (zero(&r)) { strcpy(out, "0"); return; }
    if (r.exp > CALC_DIGITS) { strcpy(out, "E"); return; }
    char *p = out;
    if (r.neg) *p++ = '-';
    int last = NUM_DIGITS;
    while (last > 1 && !r.d[last - 1]) last--;
    if (r.exp <= 0) *p++ = '0';
    for (int i = 0; i < r.exp; i++) *p++ = '0' + r.d[i];
    if (last > r.exp)
    {
        *p++ = '.';
        for (int i = r.exp; i < last; i++) *p++ = i < 0 ? '0' : '0' + r.d[i];
    }
    *p = 0;
}

static num_t parsed(const char *s)
{
    uint8_t w[CALC_DIGITS + 2];
    int n = 0, exp = 0;
    bool neg = *s == '-', point = false;
    for (s += neg; *s && n < (int)sizeof(w); s++)
    {
        if (*s == '.') { point = true; continue; }
        w[n++] = *s - '0';
        exp += !point;
    }
    return rounded(neg, exp, w, n, NUM_DIGITS);
}

// ---------------------------------------------------------------------------
// Keys

void calc_group(const char *s, char *out, size_t size)
{
    size_t o = 0;
    int whole = (int)strcspn(s + (*s == '-'), ".E");
    if (*s == '-' && size > 1) out[o++] = *s++;
    for (int i = 0; s[i] && o + 2 < size; i++)
    {
        if (i && i < whole && !((whole - i) % 3)) out[o++] = ',';
        out[o++] = s[i];
    }
    out[o] = 0;
}

void calc_text(const calc_t *c, char out[20])
{
    if (c->error) strcpy(out, "E");
    else if (c->typing) strcpy(out, c->typed);
    else num_text(&c->x, out);
}

static bool works_out(calc_t *c, char op, const num_t *a, const num_t *b, num_t *r)
{
    num_t minus = *b;
    char left[20], right[20], g1[28], g2[28];
    num_text(a, left);
    num_text(b, right);
    if (op == '-') minus.neg = !minus.neg;
    if (op == '/' && zero(b)) c->error = CALC_ZERO;
    else *r = op == '+' ? sum(a, b) : op == '-' ? sum(a, &minus) : op == '*' ? product(a, b) : quotient(a, b);
    char *result = c->tape[c->lines % CALC_TAPE].result;
    if (!c->error)
    {
        num_text(r, result);
        if (*result == 'E') c->error = CALC_FULL;
    }
    if (c->error) strcpy(result, "E");
    calc_group(left, g1, sizeof(g1));
    calc_group(right, g2, sizeof(g2));
    snprintf(c->tape[c->lines % CALC_TAPE].sum, sizeof(c->tape[0].sum), "%.22s %s %.22s", g1,
             op == '+' ? "+" : op == '-' ? "-" : op == '*' ? "×" : "÷", g2);
    c->lines++;
    return !c->error;
}

static void settle(calc_t *c)       // what is typed becomes the number shown
{
    if (c->typing) c->x = parsed(c->typed);
    c->typing = false;
}

static void equals(calc_t *c)
{
    settle(c);
    num_t r;
    if (c->op)
    {
        c->again = c->given ? c->x : c->left;
        c->again_op = c->op;
        if (works_out(c, c->op, &c->left, &c->again, &r)) c->x = r;
        c->op = 0;
    }
    else if (c->again_op && works_out(c, c->again_op, &c->x, &c->again, &r)) c->x = r;
    c->given = false;
}

void calc_key(calc_t *c, char key)
{
    static const num_t hundredth = {.exp = -1, .d = {1}};
    if (c->error && key != 'C') return;
    const char before = c->last;
    c->last = key;
    if ((key >= '0' && key <= '9') || key == '.')
    {
        if (!c->typing)
        {
            strcpy(c->typed, "0");
            c->typing = true;
            if (!c->op) c->again_op = 0;
        }
        c->given = true;
        size_t n = strlen(c->typed), digits = 0;
        for (const char *p = c->typed; *p; p++) digits += *p >= '0' && *p <= '9';
        if (key == '.' ? strchr(c->typed, '.') != NULL : digits >= CALC_DIGITS) return;
        if (key != '.' && n == 1 && *c->typed == '0') n = 0;
        if (key != '.' && !strcmp(c->typed, "-0")) n = 1;
        c->typed[n] = key;
        c->typed[n + 1] = 0;
        return;
    }
    switch (key)
    {
    case 'C':
        // The number first, then the sum. The memory and the tape stay.
        if (!c->error && c->typing && strcmp(c->typed, "0")) { strcpy(c->typed, "0"); break; }
        c->error = CALC_OK;
        c->op = c->again_op = 0;
        c->x = c->left = (num_t){0};
        c->typing = c->given = false;
        break;
    case 'B':
        if (!c->typing) break;
        c->typed[strlen(c->typed) - 1] = 0;
        if (!*c->typed || !strcmp(c->typed, "-")) strcpy(c->typed, "0");
        break;
    case 'N':
        if (c->typing)
        {
            size_t n = strlen(c->typed);
            if (*c->typed == '-') memmove(c->typed, c->typed + 1, n);
            else { memmove(c->typed + 1, c->typed, n + 1); *c->typed = '-'; }
        }
        else if (!zero(&c->x)) { c->x.neg = !c->x.neg; c->given |= c->op != 0; }
        break;
    case '%':
        settle(c);
        c->x = product(&c->x, &hundredth);
        if (c->op == '+' || c->op == '-') c->x = product(&c->x, &c->left);
        c->given |= c->op != 0;
        break;
    case 'R':
        if (before == 'R') { c->memory = (num_t){0}; break; }
        c->typing = false;
        c->x = c->memory;
        c->given |= c->op != 0;
        break;
    case 'P': case 'Q':
    {
        if (c->op && c->given) equals(c);
        settle(c);
        if (c->error) break;
        num_t v = c->x;
        char fits[20];
        if (key == 'Q') v.neg = !v.neg;
        v = sum(&c->memory, &v);
        num_text(&v, fits);
        if (*fits == 'E') c->error = CALC_FULL;
        else c->memory = v;
        break;
    }
    case '=': equals(c); break;
    case '+': case '-': case '*': case '/':
        settle(c);
        if (c->op && c->given)
        {
            num_t r;
            if (!works_out(c, c->op, &c->left, &c->x, &r)) break;
            c->x = r;
        }
        c->left = c->x;
        c->op = key;
        c->given = false;
        break;
    }
}

// ---------------------------------------------------------------------------
// The bell

// Two beeps of a small piezo speaker: a sine of 2,090 Hz with some of its
// third harmonic, as IMA ADPCM with 4 bits a sample at 23,802 Hz.
void bell_make(uint8_t out[BELL_BYTES])
{
    static const int8_t index_step[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    static const int16_t steps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
        143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282,
        1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493,
        10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
    };
    enum { COUNT = (BELL_BYTES - 4) * 2, ON = 1500, SECOND = 2300, EDGE = 60 };
    int value = 0, index = 0;
    uint32_t phase = 0;
    memset(out, 0, 4);
    for (int i = 0; i < COUNT; i++)
    {
        int t = i < SECOND ? i : i - SECOND, level = t >= ON ? 0 : t < EDGE ? t : ON - t < EDGE * 3 ? (ON - t) / 3 : EDGE;
        phase += 5755;      // 65536 x 2090 / 23802
        int target = 0;
        for (int k = 1; k <= 3; k += 2)
        {
            // A parabola for each half wave.
            int a = (int16_t)(phase * k) >> 2, wave = a * (8192 - (a < 0 ? -a : a)) >> 13;
            target += k == 1 ? wave * 10 : wave * 2;
        }
        target = target * level / EDGE;
        int diff = target - value, code = 0, step = steps[index], move = step >> 3;
        if (diff < 0) { code = 8; diff = -diff; }
        for (int b = 4; b; b >>= 1, step >>= 1) if (diff >= step) { code |= b; diff -= step; move += step; }
        value += code & 8 ? -move : move;
        if (value > 32767) value = 32767;
        if (value < -32767) value = -32767;
        index += index_step[code & 7];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        if (i & 1) out[4 + i / 2] |= code << 4;
        else out[4 + i / 2] = code;
    }
}
