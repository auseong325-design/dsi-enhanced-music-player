// A small baseline JPEG writer for the camera's pictures: Y U Y V in, 4:2:2
// out. Written from the standard (ITU T.81) with its example tables.
#include <string.h>
#include "photo.h"

static const uint8_t zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const uint8_t luma[64] = {
    16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
static const uint8_t chroma[64] = {
    17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
// Codes of each length, then the symbols.
static const uint8_t dc_y[] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t dc_c[] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t ac_y[] = {
    0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d,
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91,
    0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a,
    0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53,
    0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
    0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2,
    0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

typedef struct { uint16_t code[256]; uint8_t len[256]; } codes_t;
struct jpeg {
    codes_t dy, dc, ac;             // both colours use the same AC table
    uint32_t qy[64], qc[64];        // 65536 / step, in zigzag order
    int a[64], b[64], u[64], v[64], z[64];
    uint8_t *p, *end;
    uint32_t bits;
    int have;
};
size_t photo_jpeg_work(void) { return sizeof(jpeg_t); }

static void codes(codes_t *h, const uint8_t *t)
{
    memset(h, 0, sizeof(*h));
    const uint8_t *s = t + 16;
    for (int len = 1, code = 0; len <= 16; len++, code <<= 1)
        for (int i = 0; i < t[len - 1]; i++, s++) { h->code[*s] = code++; h->len[*s] = len; }
}

static inline void put(jpeg_t *j, uint32_t v, int n)
{
    j->bits = j->bits << n | v;
    j->have += n;
    while (j->have >= 8)
    {
        const uint8_t c = j->bits >> (j->have - 8);
        *j->p++ = c;
        if (c == 0xff) *j->p++ = 0;
        j->have -= 8;
    }
}

// Rows, then columns; the result is eight times too large. After Loeffler,
// Ligtenberg and Moschytz; constants in 1/8192.
static void dct(int *d)
{
    for (int pass = 0; pass < 2; pass++)
    {
        const int s = pass ? 8 : 1, n = pass ? 1 : 8, sh = pass ? 15 : 11, r = 1 << (sh - 1);
        for (int *p = d, i = 0; i < 8; i++, p += n)
        {
            const int s07 = p[0] + p[7 * s], d07 = p[0] - p[7 * s], s16 = p[s] + p[6 * s], d16 = p[s] - p[6 * s];
            const int s25 = p[2 * s] + p[5 * s], d25 = p[2 * s] - p[5 * s], s34 = p[3 * s] + p[4 * s], d34 = p[3 * s] - p[4 * s];
            const int e0 = s07 + s34, e3 = s07 - s34, e1 = s16 + s25, e2 = s16 - s25;
            p[0] = pass ? (e0 + e1 + 2) >> 2 : (e0 + e1) * 4;
            p[4 * s] = pass ? (e0 - e1 + 2) >> 2 : (e0 - e1) * 4;
            const int k = (e2 + e3) * 4433;
            p[2 * s] = (k + e3 * 6270 + r) >> sh;
            p[6 * s] = (k - e2 * 15137 + r) >> sh;
            const int k5 = (d34 + d16 + d25 + d07) * 9633;
            const int k1 = -(d34 + d07) * 7373, k2 = -(d25 + d16) * 20995;
            const int k3 = k5 - (d34 + d16) * 16069, k4 = k5 - (d25 + d07) * 3196;
            p[7 * s] = (d34 * 2446 + k1 + k3 + r) >> sh;
            p[5 * s] = (d25 * 16819 + k2 + k4 + r) >> sh;
            p[3 * s] = (d16 * 25172 + k2 + k3 + r) >> sh;
            p[s] = (d07 * 12299 + k1 + k4 + r) >> sh;
        }
    }
}

static int block(jpeg_t *j, int *d, const uint32_t *q, int before, const codes_t *dc)
{
    dct(d);
    int *z = j->z, last = 0;
    for (int i = 0; i < 64; i++)
    {
        const int c = d[zigzag[i]];
        const int v = ((uint32_t)(c < 0 ? -c : c) * q[i] + 32768) >> 16;
        z[i] = c < 0 ? -v : v;
        if (v) last = i;
    }
    const int diff = z[0] - before, m = diff < 0 ? -diff : diff, n = m ? 32 - __builtin_clz(m) : 0;
    put(j, dc->code[n], dc->len[n]);
    if (n) put(j, (diff < 0 ? diff - 1 : diff) & ((1 << n) - 1), n);
    int run = 0;
    for (int i = 1; i <= last; i++)
    {
        const int v = z[i], a = v < 0 ? -v : v;
        if (!a) { run++; continue; }
        for (; run > 15; run -= 16) put(j, j->ac.code[0xf0], j->ac.len[0xf0]);
        const int k = 32 - __builtin_clz(a), sym = run << 4 | k;
        put(j, j->ac.code[sym], j->ac.len[sym]);
        put(j, (v < 0 ? v - 1 : v) & ((1 << k) - 1), k);
        run = 0;
    }
    if (last < 63) put(j, j->ac.code[0], j->ac.len[0]);
    return z[0];
}

static void bytes(jpeg_t *j, const void *p, int n) { memcpy(j->p, p, n); j->p += n; }

static void table(jpeg_t *j, int id, const uint8_t *t, int n)
{
    const uint8_t head[5] = {0xff, 0xc4, 0, (uint8_t)(19 + n), (uint8_t)id};
    bytes(j, head, 5);
    bytes(j, t, 16 + n);
}

int photo_jpeg(void *work, const uint8_t *yuv, int w, int h, uint8_t *out, int room, int quality, void (*pump)(void))
{
    jpeg_t *j = work;
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    uint8_t q[2][64];
    if ((w & 15) || (h & 7) || room < 2048) return 0;
    for (int i = 0; i < 64; i++)
        for (int c = 0; c < 2; c++)
        {
            int v = ((c ? chroma : luma)[zigzag[i]] * scale + 50) / 100;
            v = v < 1 ? 1 : v > 255 ? 255 : v;
            q[c][i] = v;
            (c ? j->qc : j->qy)[i] = 65536 / (v * 8);
        }
    codes(&j->dy, dc_y);
    codes(&j->dc, dc_c);
    codes(&j->ac, ac_y);
    j->p = out;
    j->end = out + room;
    j->bits = j->have = 0;
    static const uint8_t head[] = {0xff, 0xd8, 0xff, 0xe0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0xff, 0xdb, 0, 132, 0};
    bytes(j, head, sizeof(head));
    bytes(j, q[0], 64);
    *j->p++ = 1;
    bytes(j, q[1], 64);
    const uint8_t size[] = {0xff, 0xc0, 0, 17, 8, (uint8_t)(h >> 8), (uint8_t)h, (uint8_t)(w >> 8), (uint8_t)w, 3, 1, 0x21, 0, 2, 0x11, 1, 3, 0x11, 1};
    bytes(j, size, sizeof(size));
    table(j, 0, dc_y, 12);
    table(j, 1, dc_c, 12);
    table(j, 16, ac_y, 162);
    static const uint8_t scan[] = {0xff, 0xda, 0, 12, 3, 1, 0, 2, 0x10, 3, 0x10, 0, 63, 0};
    bytes(j, scan, sizeof(scan));
    int last_y = 0, last_u = 0, last_v = 0;
    for (int y = 0; y < h; y += 8)
    {
        for (int x = 0; x < w; x += 16)
        {
            // Four blocks can never take more than this.
            if (j->end - j->p < 4 * 64 * 4 + 16) return 0;
            for (int r = 0; r < 8; r++)
            {
                const uint8_t *p = yuv + ((y + r) * w + x) * 2;
                for (int i = 0; i < 8; i++, p += 4)
                {
                    int *l = (i < 4 ? j->a : j->b) + r * 8 + (i & 3) * 2;
                    l[0] = p[0] - 128;
                    l[1] = p[2] - 128;
                    j->u[r * 8 + i] = p[1] - 128;
                    j->v[r * 8 + i] = p[3] - 128;
                }
            }
            last_y = block(j, j->a, j->qy, last_y, &j->dy);
            last_y = block(j, j->b, j->qy, last_y, &j->dy);
            last_u = block(j, j->u, j->qc, last_u, &j->dc);
            last_v = block(j, j->v, j->qc, last_v, &j->dc);
        }
        if (pump) pump();
    }
    if (j->have) put(j, (1 << (8 - j->have)) - 1, 8 - j->have);
    *j->p++ = 0xff;
    *j->p++ = 0xd9;
    return j->p - out;
}
