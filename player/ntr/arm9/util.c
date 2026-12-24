#include <string.h>

#include "ui.h"
#include "util.h"

// Length of the well-formed UTF-8 sequence at p (at most 'left' bytes), or 0.
// Rejects overlong forms, surrogates and values above U+10FFFF, like a
// strict decoder does.
static size_t utf8_seq(const unsigned char *p, size_t left)
{
    unsigned c = p[0];
    size_t n;
    unsigned lo = 0x80, hi = 0xBF;
    if (c < 0x80)
        return 1;
    if (c >= 0xC2 && c <= 0xDF)
        n = 2;
    else if (c >= 0xE0 && c <= 0xEF)
    {
        n = 3;
        if (c == 0xE0) lo = 0xA0;
        if (c == 0xED) hi = 0x9F;
    }
    else if (c >= 0xF0 && c <= 0xF4)
    {
        n = 4;
        if (c == 0xF0) lo = 0x90;
        if (c == 0xF4) hi = 0x8F;
    }
    else
        return 0;
    if (left < n || p[1] < lo || p[1] > hi)
        return 0;
    for (size_t i = 2; i < n; i++)
        if (p[i] < 0x80 || p[i] > 0xBF)
            return 0;
    return n;
}

size_t utf8_copy(char *dst, size_t size, const char *src, size_t n)
{
    const unsigned char *p = (const unsigned char *)src;
    size_t out = 0;
    if (!size)
        return 0;
    size_t left = 0;
    while (left < n && p[left])
        left++;
    while (left)
    {
        size_t k = utf8_seq(p, left);
        if (out + (k ? k : 1) >= size)
            break;
        if (k)
            memcpy(dst + out, p, k);
        else
            dst[out] = '?';
        out += k ? k : 1;
        p += k ? k : 1;
        left -= k ? k : 1;
    }
    dst[out] = 0;
    return out;
}

int scroll_top_at(int y, int total)
{
    int max = total - UI_ROWS;
    if (max <= 0)
        return 0;
    // Thumb geometry of the list strip: a track inset by 2 px at both ends
    // and a thumb of at least 13 px.
    int track = UI_LIST_H - 4;
    int h = track * UI_ROWS / total;
    if (h < 13) h = 13;
    int travel = track - h;
    if (travel <= 0)
        return y >= UI_LIST_Y + UI_LIST_H / 2 ? max : 0;
    int pos = 2 * (y - (UI_LIST_Y + 2)) - h;    // twice the thumb top that centres it on y
    if (pos <= 0)
        return 0;
    if (pos >= 2 * travel)
        return max;
    return (int)(((long long)pos * max + travel) / (2 * travel));
}

bool utf8_ok(const char *s, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    while (n)
    {
        size_t k = utf8_seq(p, n);
        if (!k)
            return false;
        p += k;
        n -= k;
    }
    return true;
}

bool path_ok(const char *rel, size_t n)
{
    const char *p = rel, *end = rel + n;
    for (;;)
    {
        const char *slash = memchr(p, '/', (size_t)(end - p));
        size_t k = (size_t)((slash ? slash : end) - p);
        if (!k || (p[0] == '.' && (k == 1 || (k == 2 && p[1] == '.'))))
            return false;
        for (size_t i = 0; i < k; i++)
        {
            unsigned char c = (unsigned char)p[i];
            if (c < 0x20 || c == 0x7F || strchr("\\:*?\"<>|", c))
                return false;
        }
        if (!slash)
            return true;
        p = slash + 1;
    }
}

bool fav_path_ok(const char *rel)
{
    return path_ok(rel, song_split(rel, strlen(rel), NULL));
}
