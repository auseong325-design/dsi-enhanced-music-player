#include <math.h>
#include <stdio.h>
#include <string.h>
#include "phys_musicbox.h"

// Two octaves on G, C major with the three sharps the tunes need.
const char *const mb_note[MB_NOTES] = {"G4", "A4", "B4", "C5", "D5", "E5", "F5", "G5", "G#5", "A5", "B5", "C6", "D6", "D#6", "E6", "F6", "F#6", "G6"};

static int limit(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

void mb_clear(mb_tune_t *t, int steps)
{
    memset(t, 0, sizeof(*t));
    t->steps = limit(steps, MB_LEAST, MB_STEPS);
    t->tempo = 180;
    t->beat = 2;
    t->bar = 4;
}

static bool blank(char c) { return c == ' ' || c == '\t' || c == ',' || c == ';' || c == '\r'; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static bool begins(const char *s, size_t n, const char *key, size_t *after)
{
    size_t k = 0;
    while (key[k])
    {
        if (k >= n || low(s[k]) != key[k]) return false;
        k++;
    }
    while (k < n && blank(s[k])) k++;
    if (k >= n || s[k] != ':') return false;
    k++;
    while (k < n && blank(s[k])) k++;
    *after = k;
    return true;
}

static void take_words(char out[MB_NAME], const char *s, size_t n)
{
    while (n && blank(s[n - 1])) n--;
    if (n > MB_NAME - 1)
    {
        n = MB_NAME - 1;
        while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;        // not through a letter
    }
    for (size_t i = 0; i < n; i++) out[i] = (uint8_t)s[i] < 32 ? ' ' : s[i];
    out[n] = 0;
}

static int number(const char *s, size_t n)
{
    int v = 0;
    for (size_t i = 0; i < n && s[i] >= '0' && s[i] <= '9' && v < 100000; i++) v = v * 10 + (s[i] - '0');
    return v;
}

// c5, F#6, Bb5 (= A#5, which no tooth has), d#6. Case does not matter.
static int note_of(const char *s, size_t n)
{
    static const int8_t place[7] = {9, 11, 0, 2, 4, 5, 7};      // a b c d e f g
    if (n < 2 || low(s[0]) < 'a' || low(s[0]) > 'g') return -1;
    int half = place[low(s[0]) - 'a'];
    size_t i = 1;
    if (s[i] == '#') { half++; i++; }
    else if (s[i] == 'b') { half--; i++; }
    if (i + 1 != n || s[i] < '0' || s[i] > '9') return -1;
    half += (s[i] - '0') * 12;
    static const uint8_t tooth[MB_NOTES] = {55, 57, 59, 60, 62, 64, 65, 67, 68, 69, 71, 72, 74, 75, 76, 77, 78, 79};
    for (int k = 0; k < MB_NOTES; k++) if (tooth[k] == half) return k;
    return -1;
}

bool mb_read(mb_tune_t *t, const char *text, size_t n)
{
    mb_clear(t, MB_LEAST);
    if (n && memchr(text, 0, n)) return false;                  // no text, or one of two bytes a letter
    int steps = 0;
    size_t at = n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3) ? 3 : 0;
    while (at < n && steps < MB_STEPS)
    {
        const char *s = text + at;
        size_t len = 0, v;
        while (at + len < n && s[len] != '\n') len++;
        at += len + 1;
        while (len && blank(*s)) { s++; len--; }
        while (len && blank(s[len - 1])) len--;
        // An empty line only keeps bars apart; a comment is "# ": a note never begins with it.
        if (!len || *s == '#' || *s == '/') continue;
        if (begins(s, len, "title", &v)) { take_words(t->title, s + v, len - v); continue; }
        if (begins(s, len, "by", &v)) { take_words(t->by, s + v, len - v); continue; }
        if (begins(s, len, "tempo", &v)) { const int k = number(s + v, len - v); if (k) t->tempo = limit(k, 30, 900); continue; }
        if (begins(s, len, "beat", &v)) { t->beat = limit(number(s + v, len - v), 1, 12); continue; }
        if (begins(s, len, "bar", &v)) { t->bar = limit(number(s + v, len - v), 1, 12); continue; }
        uint32_t pins = 0;
        bool step = *s == '-' || *s == '.';
        for (size_t i = 0; i < len; )
        {
            while (i < len && blank(s[i])) i++;
            size_t e = i;
            while (e < len && !blank(s[e])) e++;
            const int k = note_of(s + i, e - i);
            if (k >= 0) { pins |= 1u << k; step = true; }
            i = e;
        }
        if (step) t->pin[steps++] = pins;
    }
    if (!steps) return false;
    t->steps = steps < MB_LEAST ? MB_LEAST : steps;
    return true;
}

typedef struct { char *out; size_t size, n; bool full; } line_t;
static void put(line_t *l, const char *s)
{
    const size_t k = strlen(s);
    if (l->full || l->n + k >= l->size) { l->full = true; return; }
    memcpy(l->out + l->n, s, k + 1);
    l->n += k;
}

size_t mb_write(const mb_tune_t *t, char *out, size_t size)
{
    line_t l = {out, size, 0, false};
    char s[40];
    put(&l, "# 오르골 곡. 한 줄이 한 칸이고, 위에서 아래로 연주해요.\n"
            "# 함께 울릴 음은 빈칸으로 띄워 적고, 쉬는 칸은 - 로 적어요. 빈 줄은 세지 않아요.\n"
            "# A tune for the music box. One line is one step, played from top to bottom:\n"
            "# notes that sound together with spaces between, - for a rest. Empty lines do not count.\n"
            "# 16-144\n#");
    for (int i = 0; i < MB_NOTES; i++) { put(&l, " "); put(&l, mb_note[i]); }
    put(&l, "\n# tempo: 1분에 지나가는 칸 / steps a minute. beat: 한 박의 칸 / steps in a beat. bar: 한 마디의 박 / beats in a bar\ntitle: ");
    put(&l, t->title);
    put(&l, "\nby: ");
    put(&l, t->by);
    snprintf(s, sizeof(s), "\ntempo: %d\nbeat: %d\nbar: %d\n", t->tempo, t->beat, t->bar);
    put(&l, s);
    const int bar = t->beat * t->bar;
    for (int i = 0; i < t->steps && i < MB_STEPS; i++)
    {
        if (bar && i % bar == 0) put(&l, "\n");
        bool any = false;
        for (int k = 0; k < MB_NOTES; k++)
            if (t->pin[i] >> k & 1) { if (any) put(&l, " "); put(&l, mb_note[k]); any = true; }
        put(&l, any ? "\n" : "-\n");
    }
    return l.full ? 0 : l.n;
}

void mb_word(char *out, size_t size, const char *both, bool english)
{
    const char *bar = strchr(both, '|'), *s = english && bar ? bar + 1 : both;
    size_t n = !english && bar ? (size_t)(bar - both) : strlen(s);
    if (n > size - 1)
    {
        n = size - 1;
        while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

float mb_ratio(const mb_tune_t *t) { return t->steps * (1 / (MB_WORM * 6.2831853f)); }

static float bound(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

int mb_step(mb_move_t *m, const mb_tune_t *t, float goal, mb_hit_t *hit, int max, float dt)
{
    const float ratio = mb_ratio(t);
    float go;                                                   // steps the cylinder turns now
    if (m->runs)
    {
        // The governor holds the speed while the spring is strong. The last quarter of a minute it is not.
        const float nominal = t->tempo * (1 / 60.f), s = m->spring;
        m->drive = s > 18 ? 1 : .22f + s * (.78f / 18);
        const float want = nominal * m->drive;
        m->speed += (want - m->speed) * bound(dt * 5, 0, 1);
        m->spring -= dt * (m->drive > .5f ? 1 : .5f + m->drive);
        m->crank_w = 0;
        if (m->spring <= 0) { m->spring = 0; m->runs = false; }
        go = m->speed * dt;
    }
    else
    {
        // A worm drives its wheel but is not driven by it: with the hand the cylinder stops, after the
        // little that is stored in the crank.
        m->drive = 0;
        goal = bound(goal, -28, 28);
        const float still = fabsf(goal) < .05f ? 9 : 26;
        m->crank_w += (goal - m->crank_w) * bound(dt * still, 0, 1);
        if (fabsf(m->crank_w) < .02f && fabsf(goal) < .05f) m->crank_w = 0;
        const float turn = m->crank_w * dt;
        m->crank += turn;
        if (m->crank > 6.2831853f) m->crank -= 6.2831853f;
        else if (m->crank < 0) m->crank += 6.2831853f;
        if (!(m->crank >= 0 && m->crank <= 6.2831853f)) m->crank = 0;
        float lash = m->lash + turn, over = 0;
        if (lash > MB_PLAY) { over = lash - MB_PLAY; lash = MB_PLAY; }
        else if (lash < 0) { over = lash; lash = 0; }
        m->lash = lash;
        go = over * ratio;
        m->speed = go / dt;
    }
    m->fan += m->speed * dt * 9;
    if (m->fan > 6.2831853f || m->fan < -6.2831853f) m->fan = fmodf(m->fan, 6.2831853f);
    if (!isfinite(m->fan)) m->fan = 0;
    if (go == 0) return 0;

    int n = 0;
    const float a = m->at, b = a + go, hard = bound(fabsf(m->speed) * .11f, 0, 1);
    if (go > 0)
    {
        for (int s = (int)ceilf(a); s <= (int)floorf(b + MB_LEAD) && n < max; s++)
        {
            const int k = s % t->steps;
            if (!t->pin[k]) continue;
            if (s - MB_LEAD > a && s - MB_LEAD <= b) hit[n++] = (mb_hit_t){MB_TOUCH, (int16_t)k, hard};
            if (s > a && s <= b && n < max)
            {
                hit[n++] = (mb_hit_t){MB_PLUCK, (int16_t)k, hard};
                // Bending the teeth costs some of the drive: a tired spring limps from note to note.
                if (m->runs && m->drive < 1) m->speed *= 1 - (1 - m->drive) * .55f;
            }
        }
    }
    else
        for (int s = (int)floorf(a); s >= (int)ceilf(b) && n < max; s--)
        {
            const int k = ((s % t->steps) + t->steps) % t->steps;
            if (s < a && s >= b && t->pin[k]) hit[n++] = (mb_hit_t){MB_CLACK, (int16_t)k, hard};
        }
    m->at = b;
    while (m->at >= t->steps) m->at -= t->steps;
    while (m->at < 0) m->at += t->steps;
    if (!(m->at >= 0 && m->at < t->steps)) m->at = 0;
    return n;
}
