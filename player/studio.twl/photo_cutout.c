// A sticker cut out of a photo: along a line of points, made small, with the
// white border that printed stickers have.
#include <string.h>
#include "photo.h"

enum { CROSSINGS = 64 };

// Everything the line goes around, also where it crosses itself (the winding
// rule, looked up at the middle of each pixel).
void photo_outline(uint8_t *mask, int w, int h, const int16_t (*p)[2], int n)
{
    memset(mask, 0, (size_t)w * h);
    if (n < 3) return;
    for (int y = 0; y < h; y++)
    {
        const int at = y * 16 + 8;
        int x[CROSSINGS], count = 0;
        int8_t way[CROSSINGS];
        for (int i = 0, j = n - 1; i < n; j = i++)
        {
            const int y0 = p[j][1], y1 = p[i][1];
            if ((y0 <= at) == (y1 <= at) || count == CROSSINGS) continue;
            const int v = p[j][0] + (p[i][0] - p[j][0]) * (at - y0) / (y1 - y0);
            int k = count++;
            for (; k && x[k - 1] > v; k--) { x[k] = x[k - 1]; way[k] = way[k - 1]; }
            x[k] = v;
            way[k] = y1 > y0 ? 1 : -1;
        }
        for (int i = 0, wind = 0; i + 1 < count; i++)
        {
            wind += way[i];
            if (!wind) continue;
            int a = (x[i] + 7) >> 4, b = (x[i + 1] + 7) >> 4;
            if (a < 0) a = 0;
            if (b > w) b = w;
            if (b > a) memset(mask + y * w + a, 1, b - a);
        }
    }
}

// px is 1 << up times as large as the mask. The longer side becomes at most size
// with its border of three pixels; nothing is made larger.
bool photo_sticker(uint16_t *out, int size, int *ow, int *oh, const uint16_t *px, const uint8_t *mask, int w, int h, int up, void (*pump)(void))
{
    enum { RIM = 3 };
    int x0 = w, y0 = h, x1 = 0, y1 = 0, area = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (mask[y * w + x])
            {
                if (x < x0) x0 = x;
                if (x >= x1) x1 = x + 1;
                if (y < y0) y0 = y;
                y1 = y + 1;
                area++;
            }
    if (area < 40) return false;
    const int cw = (x1 - x0) << up, ch = (y1 - y0) << up, most = size - 2 * RIM, longer = cw > ch ? cw : ch;
    int iw = cw, ih = ch;
    if (longer > most) { iw = (cw * most + longer / 2) / longer; ih = (ch * most + longer / 2) / longer; }
    if (iw < 4 || ih < 4) return false;
    const int W = iw + 2 * RIM, H = ih + 2 * RIM;
    memset(out, 0, (size_t)W * H * 2);
    for (int y = 0; y < ih; y++)
    {
        const int a = y * ch / ih, b = (y + 1) * ch / ih;
        if (pump && !(y & 7)) pump();
        for (int x = 0; x < iw; x++)
        {
            const int l = x * cw / iw, r = (x + 1) * cw / iw;
            uint32_t s0 = 0, s1 = 0, s2 = 0;
            int in = 0;
            for (int j = a; j < b; j++)
            {
                const uint8_t *m = mask + (y0 + (j >> up)) * w + x0;
                const uint16_t *s = px + (((y0 << up) + j) * w + x0) * (1 << up);
                for (int i = l; i < r; i++)
                    if (m[i >> up]) { const uint32_t c = s[i]; s0 += c & 31; s1 += c >> 5 & 31; s2 += c >> 10 & 31; in++; }
            }
            if (2 * in < (b - a) * (r - l) || !in) continue;
            out[(y + RIM) * W + x + RIM] = 0x8000 | (s0 + in / 2) / in | (s1 + in / 2) / in << 5 | (s2 + in / 2) / in << 10;
        }
    }
    // Two white pixels around that, then a thin grey line. Bit 0 of what is
    // clear marks the border, so that it does not grow from itself.
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            uint16_t *o = &out[y * W + x];
            if (*o & 0x8000) continue;
            int near = 99;
            for (int j = -RIM; j <= RIM; j++)
                for (int i = -RIM; i <= RIM; i++)
                    if ((unsigned)(x + i) < (unsigned)W && (unsigned)(y + j) < (unsigned)H && out[(y + j) * W + x + i] & 0x8000 &&
                        i * i + j * j < near) near = i * i + j * j;
            *o = near <= 5 ? 1 : near <= 10 ? 2 : 0;
        }
    for (int i = 0; i < W * H; i++)
        if (!(out[i] & 0x8000) && out[i]) out[i] = out[i] == 1 ? 0xffff : 0x8000 | 18 | 17 << 5 | 18 << 10;
    *ow = W; *oh = H;
    return true;
}
