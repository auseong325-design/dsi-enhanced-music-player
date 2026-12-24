// Written from ISO/IEC 18004: byte mode, Reed-Solomon over GF(256) with
// 0x11d, block interleaving, the eight masks and their four penalties.
#include <string.h>
#include "qr.h"

enum { DARK = 1, FIXED = 2 };       // FIXED: not data, never masked

// By version: all codewords; for L and M the check words of a block and the
// number of blocks; the alignment pattern positions after 6.
static const uint16_t words[QR_VERSIONS + 1] = {0, 26, 44, 70, 100, 134, 172, 196, 242, 292, 346, 404, 466, 532, 581, 655, 733, 815};
static const uint8_t check[2][QR_VERSIONS + 1] = {
    {0, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28},
    {0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28}
};
static const uint8_t blocks[2][QR_VERSIONS + 1] = {
    {0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6, 6, 6},
    {0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11}
};
static const uint8_t align[QR_VERSIONS + 1][3] = {
    {0}, {0}, {18}, {22}, {26}, {30}, {34}, {22, 38}, {24, 42}, {26, 46}, {28, 50}, {30, 54}, {32, 58}, {34, 62},
    {26, 46, 66}, {26, 48, 70}, {26, 50, 74}, {30, 54, 78}
};

static uint8_t *px;
static int side;
static uint8_t plain[815], coded[815];

static int data_words(int version, int level) { return words[version] - check[level][version] * blocks[level][version]; }
static void put(int x, int y, bool dark) { px[y * side + x] = FIXED | dark; }

static uint8_t times(uint8_t a, uint8_t b)
{
    int r = 0;
    for (int i = 7; i >= 0; i--)
    {
        r = r << 1 ^ (r >> 7) * 0x11d;
        if (b >> i & 1) r ^= a;
    }
    return r;
}

static void check_words(const uint8_t *data, int n, uint8_t *out, int count)
{
    uint8_t divisor[30] = {0}, root = 1;
    if (count < 1 || count > 30) return;
    divisor[count - 1] = 1;
    for (int i = 0; i < count; i++, root = times(root, 2))
        for (int j = 0; j < count; j++)
            divisor[j] = times(divisor[j], root) ^ (j + 1 < count ? divisor[j + 1] : 0);
    memset(out, 0, count);
    for (int i = 0; i < n; i++)
    {
        uint8_t factor = data[i] ^ out[0];
        memmove(out, out + 1, count - 1);
        out[count - 1] = 0;
        for (int j = 0; j < count; j++) out[j] ^= times(divisor[j], factor);
    }
}

static void finder(int cx, int cy)
{
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++)
        {
            int x = cx + dx, y = cy + dy, a = dx < 0 ? -dx : dx, b = dy < 0 ? -dy : dy, r = a > b ? a : b;
            if (x >= 0 && y >= 0 && x < side && y < side) put(x, y, r != 2 && r != 4);
        }
}

static void format(int level, int mask)
{
    // Level L is 01, M is 00.
    int data = (level ? 0 : 1) << 3 | mask, rest = data;
    for (int i = 0; i < 10; i++) rest = rest << 1 ^ (rest >> 9) * 0x537;
    int bits = (data << 10 | rest) ^ 0x5412;
    for (int i = 0; i < 15; i++)
    {
        const bool dark = bits >> i & 1;
        if (i < 6) put(8, i, dark);
        else if (i < 8) put(8, i + 1, dark);
        else if (i == 8) put(7, 8, dark);
        else put(14 - i, 8, dark);
        if (i < 8) put(side - 1 - i, 8, dark);
        else put(8, side - 15 + i, dark);
    }
    put(8, side - 8, true);
}

static void patterns(int version)
{
    memset(px, 0, side * side);
    for (int i = 0; i < side; i++) { put(6, i, !(i & 1)); put(i, 6, !(i & 1)); }
    finder(3, 3); finder(side - 4, 3); finder(3, side - 4);
    uint8_t at[4] = {6};
    int n = 1;
    while (version > 1 && n < 4 && align[version][n - 1]) { at[n] = align[version][n - 1]; n++; }
    for (int i = 0; i < n && n > 1; i++)
        for (int j = 0; j < n; j++)
        {
            if ((!i && !j) || (!i && j == n - 1) || (i == n - 1 && !j)) continue;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    put(at[i] + dx, at[j] + dy, dx == 2 || dx == -2 || dy == 2 || dy == -2 || (!dx && !dy));
        }
    if (version >= 7)
    {
        int rest = version;
        for (int i = 0; i < 12; i++) rest = rest << 1 ^ (rest >> 11) * 0x1f25;
        int bits = version << 12 | rest;
        for (int i = 0; i < 18; i++)
        {
            put(side - 11 + i % 3, i / 3, bits >> i & 1);
            put(i / 3, side - 11 + i % 3, bits >> i & 1);
        }
    }
    format(0, 0);       // keeps its place
}

static void fill_in(int count)
{
    int bit = 0;
    for (int right = side - 1; right >= 1; right -= 2)
    {
        if (right == 6) right = 5;      // the upright timing line
        for (int k = 0; k < side; k++)
            for (int j = 0; j < 2; j++)
            {
                const int x = right - j, y = (right + 1) & 2 ? k : side - 1 - k;
                uint8_t *p = px + y * side + x;
                if (*p & FIXED) continue;
                *p = bit < count * 8 ? coded[bit >> 3] >> (7 - (bit & 7)) & 1 : 0;
                bit++;
            }
    }
}

static void turn(int mask)      // twice: back to what it was
{
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++)
        {
            bool flip = false;
            switch (mask)
            {
            case 0: flip = !((x + y) & 1); break;
            case 1: flip = !(y & 1); break;
            case 2: flip = !(x % 3); break;
            case 3: flip = !((x + y) % 3); break;
            case 4: flip = !((x / 3 + y / 2) & 1); break;
            case 5: flip = !((x * y) & 1) && !((x * y) % 3); break;
            case 6: flip = !((((x * y) & 1) + (x * y) % 3) & 1); break;
            case 7: flip = !((((x + y) & 1) + (x * y) % 3) & 1); break;
            }
            uint8_t *p = px + y * side + x;
            if (flip && !(*p & FIXED)) *p ^= DARK;
        }
}

static int penalty(void)
{
    int sum = 0, dark = 0;
    for (int way = 0; way < 2; way++)
        for (int i = 0; i < side; i++)
        {
            const uint8_t *p = px + (way ? i : i * side);
            const int step = way ? side : 1;
            int run = 0, was = -1;
            unsigned seen = 0;
            for (int j = 0; j < side; j++, p += step)
            {
                const int c = *p & DARK;
                run = c == was ? run + 1 : 1;
                was = c;
                sum += run == 5 ? 3 : run > 5;
                // 1011101 with four light modules on one side
                seen = (seen << 1 | c) & 0x7ff;
                if (j >= 10 && (seen == 0x5d0 || seen == 0x05d)) sum += 40;
                if (!way) dark += c;
            }
        }
    for (int y = 1; y < side; y++)
        for (int x = 1; x < side; x++)
        {
            const uint8_t *p = px + y * side + x;
            sum += !((p[0] ^ p[-1]) & DARK || (p[0] ^ p[-side]) & DARK || (p[0] ^ p[-side - 1]) & DARK) * 3;
        }
    int off = dark * 20 - side * side * 10;     // from one half, in twentieths
    return sum + (off < 0 ? -off : off) / (side * side) * 10;
}

void (*qr_pause)(void);

bool qr_make(const char *text, size_t n, uint8_t *modules, int *size)
{
    int version = 1, level = 0;
    if (!text || !n || n > QR_TEXT) return false;
    // The header has 4 bits, the length 8 or 16.
    #define FITS(v, l) ((int)n + (((v) < 10 ? 12 : 20) + 7) / 8 <= data_words(v, l))
    while (version <= QR_VERSIONS && !FITS(version, 0)) version++;
    if (version > QR_VERSIONS) return false;
    level = FITS(version, 1);
    #undef FITS
    const int total = words[version], room = data_words(version, level);
    side = 17 + 4 * version;
    px = modules;

    // Mode 0100, the length and the bytes are half a byte out of step.
    int o = 0;
    uint8_t carry = 4;
    #define NEXT(b) do { const uint8_t v_ = (b); plain[o++] = carry << 4 | v_ >> 4; carry = v_ & 15; } while (0)
    if (version >= 10) NEXT(n >> 8);
    NEXT(n);
    for (size_t i = 0; i < n; i++) NEXT((uint8_t)text[i]);
    #undef NEXT
    plain[o++] = carry << 4;                    // the end mark is 0000
    for (int pad = 0xec; o < room; pad ^= 0xec ^ 0x11) plain[o++] = pad;

    const int count = blocks[level][version], extra = check[level][version], small = room / count, longer = room % count;
    for (int b = 0, from = 0; b < count; b++)
    {
        // The last blocks are one word longer.
        const int len = small + (b >= count - longer);
        uint8_t ec[30];
        check_words(plain + from, len, ec, extra);
        for (int i = 0; i < len; i++) coded[i < small ? i * count + b : small * count + b - (count - longer)] = plain[from + i];
        for (int i = 0; i < extra; i++) coded[room + i * count + b] = ec[i];
        from += len;
    }

    patterns(version);
    fill_in(total);
    int best = 0, least = 0x7fffffff;
    for (int mask = 0; mask < 8; mask++)
    {
        turn(mask);
        format(level, mask);
        int p = penalty();
        if (p < least) { least = p; best = mask; }
        turn(mask);
        if (qr_pause) qr_pause();
    }
    turn(best);
    format(level, best);
    for (int i = 0; i < side * side; i++) px[i] &= DARK;
    *size = side;
    return true;
}
