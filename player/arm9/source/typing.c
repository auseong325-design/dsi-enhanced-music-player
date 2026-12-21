#include "typing.h"
#include <stdint.h>
#include <string.h>

// Unicode Hangul: compatibility jamo U+3131..U+3163 (consonants up to
// U+314E), syllables U+AC00 + (initial * 21 + vowel) * 28 + final.
enum { JAMO = 0x3131, VOWEL = 0x314f, LAST_VOWEL = 0x3163, SYL = 0xac00, LAST_SYL = 0xd7a3 };

// Indexed by compatibility consonant (code point - JAMO).
static const int8_t initial_of[30] = {
    0, 1, -1, 2, -1, -1, 3, 4, 5, -1, -1, -1, -1, -1, -1, -1,
    6, 7, 8, -1, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18
};
static const int8_t final_of[30] = {
    1, 2, 3, 4, 5, 6, 7, 0, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 0, 18, 19, 20, 21, 22, 0, 23, 24, 25, 26, 27
};
// Initial index -> compatibility consonant.
static const uint8_t initial_jamo[19] = {
    0, 1, 3, 6, 7, 8, 16, 17, 18, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29
};
// Final index -> (final kept, initial moved) when a vowel follows.
static const uint8_t split[28][2] = {
    {0,0}, {0,0}, {0,1}, {1,9}, {0,2}, {4,12}, {4,18}, {0,3}, {0,5}, {8,0},
    {8,6}, {8,7}, {8,9}, {8,16}, {8,17}, {8,18}, {0,6}, {0,7}, {17,9}, {0,9},
    {0,10}, {0,11}, {0,12}, {0,14}, {0,15}, {0,16}, {0,17}, {0,18}
};
// (first, second, combined) for vowels and finals.
static const uint8_t vowels[][3] = {
    {8,0,9}, {8,1,10}, {8,20,11}, {13,4,14}, {13,5,15}, {13,20,16}, {18,20,19}
};
static const uint8_t finals[][3] = {
    {1,19,3}, {4,22,5}, {4,27,6}, {8,1,9}, {8,16,10}, {8,17,11}, {8,19,12},
    {8,25,13}, {8,26,14}, {8,27,15}, {17,19,18}
};

static int join(const uint8_t (*t)[3], int count, int a, int b)
{
    for (int i = 0; i < count; i++)
        if (t[i][0] == a && t[i][1] == b) return t[i][2];
    return 0;
}

static int first_part(const uint8_t (*t)[3], int count, int c)
{
    for (int i = 0; i < count; i++)
        if (t[i][2] == c) return t[i][0];
    return -1;
}

#define JOIN(t, a, b) join(t, (int)(sizeof(t) / sizeof(*(t))), a, b)
#define FIRST(t, c) first_part(t, (int)(sizeof(t) / sizeof(*(t))), c)

static uint32_t syllable(int l, int v, int t) { return SYL + ((uint32_t)l * 21 + v) * 28 + t; }

static uint32_t decode3(const char *p)
{
    const uint8_t *b = (const uint8_t *)p;
    if ((b[0] & 0xf0) != 0xe0 || (b[1] & 0xc0) != 0x80 || (b[2] & 0xc0) != 0x80) return 0;
    return (uint32_t)(b[0] & 15) << 12 | (uint32_t)(b[1] & 63) << 6 | (b[2] & 63);
}

static void encode3(uint32_t c, char *out)
{
    out[0] = (char)(0xe0 | c >> 12);
    out[1] = (char)(0x80 | (c >> 6 & 63));
    out[2] = (char)(0x80 | (c & 63));
}

static bool hangul(uint32_t c) { return (c >= JAMO && c <= LAST_VOWEL) || (c >= SYL && c <= LAST_SYL); }

static void normalize(type_edit_t *e)
{
    int n = (int)strlen(e->text);
    if (e->caret < 0) e->caret = 0;
    if (e->caret > n) e->caret = n;
    while (e->caret > 0 && ((uint8_t)e->text[e->caret] & 0xc0) == 0x80) e->caret--;
}

// The open syllable or jamo just before the caret, or 0.
static uint32_t open_char(type_edit_t *e)
{
    normalize(e);
    if (!e->composing || e->caret < 3) return 0;
    uint32_t c = decode3(e->text + e->caret - 3);
    return hangul(c) ? c : 0;
}

static bool splice(type_edit_t *e, int at, int removed, const char *in, size_t n)
{
    size_t len = strlen(e->text);
    if (len - (size_t)removed + n >= e->cap) return false;
    memmove(e->text + at + n, e->text + at + removed, len - (size_t)(at + removed) + 1);
    memcpy(e->text + at, in, n);
    return true;
}

// The characters that replace the open one, or 0 to start a new one.
static int compose(uint32_t open, uint32_t key, uint32_t out[2])
{
    if (!open) return 0;
    bool syl = open >= SYL;
    int s = syl ? (int)(open - SYL) : 0, l = s / 588, v = s % 588 / 28, t = s % 28;
    if (key < VOWEL)
    {
        int add = final_of[key - JAMO];
        // Separate initials stay apart, so ㅇㄹ remains an initial search.
        if (!syl || !add) return 0;
        int f = t ? JOIN(finals, t, add) : add;
        if (!f) return 0;
        out[0] = syllable(l, v, f);
        return 1;
    }
    int vowel = (int)(key - VOWEL);
    if (!syl && open < VOWEL)
    {
        int i = initial_of[open - JAMO];
        if (i < 0) return 0;
        out[0] = syllable(i, vowel, 0);
        return 1;
    }
    if (!syl)
    {
        int c = JOIN(vowels, (int)(open - VOWEL), vowel);
        out[0] = VOWEL + c;
        return c ? 1 : 0;
    }
    if (t)
    {
        // A final moves to the next syllable; a double final splits.
        out[0] = syllable(l, v, split[t][0]);
        out[1] = syllable(split[t][1], vowel, 0);
        return 2;
    }
    int c = JOIN(vowels, v, vowel);
    out[0] = syllable(l, c, 0);
    return c ? 1 : 0;
}

bool type_put(type_edit_t *e, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (!e || !e->text || !n) return false;
    normalize(e);
    uint32_t key = n == 3 ? decode3(s) : 0;
    if (key < JAMO || key > LAST_VOWEL)
    {
        if (!splice(e, e->caret, 0, s, n)) return false;
        e->caret += (int)n;
        e->composing = false;
        return true;
    }
    uint32_t out[2];
    int count = compose(open_char(e), key, out);
    if (!count)
    {
        if (!splice(e, e->caret, 0, s, 3)) return false;
        e->caret += 3;
    }
    else
    {
        char buf[6];
        for (int i = 0; i < count; i++) encode3(out[i], buf + 3 * i);
        int at = e->caret - 3;
        if (!splice(e, at, 3, buf, (size_t)count * 3)) return false;
        e->caret = at + 3 * count;
    }
    e->composing = true;
    return true;
}

bool type_erase(type_edit_t *e)
{
    if (!e || !e->text) return false;
    uint32_t open = open_char(e), keep = 0;
    if (open >= SYL)
    {
        int s = (int)(open - SYL), l = s / 588, v = s % 588 / 28, t = s % 28, first = FIRST(vowels, v);
        // A double final keeps its first consonant, a single one is removed.
        keep = t ? syllable(l, v, split[t][0]) :
               first >= 0 ? syllable(l, first, 0) : JAMO + initial_jamo[l];
    }
    else if (open >= VOWEL)
    {
        int first = FIRST(vowels, (int)(open - VOWEL));
        keep = first >= 0 ? VOWEL + (uint32_t)first : 0;
    }
    if (open)
    {
        char buf[3];
        encode3(keep, buf);
        (void)splice(e, e->caret - 3, 3, buf, keep ? 3 : 0);
        if (!keep)
        {
            e->caret -= 3;
            e->composing = false;
        }
        return true;
    }
    e->composing = false;
    if (!e->caret) return false;
    int at = e->caret - 1;
    while (at > 0 && ((uint8_t)e->text[at] & 0xc0) == 0x80) at--;
    (void)splice(e, at, e->caret - at, "", 0);
    e->caret = at;
    return true;
}

void type_commit(type_edit_t *e)
{
    if (!e || !e->text) return;
    normalize(e);
    e->composing = false;
}

bool type_step(type_edit_t *e, int dir)
{
    if (!e || !e->text) return false;
    bool was = e->composing;
    type_commit(e);
    int at = e->caret;
    if (dir < 0 && at > 0)
        do at--; while (at > 0 && ((uint8_t)e->text[at] & 0xc0) == 0x80);
    else if (dir > 0 && e->text[at])
        do at++; while (((uint8_t)e->text[at] & 0xc0) == 0x80);
    bool moved = at != e->caret;
    e->caret = at;
    return moved || was;
}

void type_seek(type_edit_t *e, int at)
{
    if (!e || !e->text) return;
    e->caret = at;
    type_commit(e);
}
