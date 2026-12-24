#include "pack.h"
#include <string.h>

// ---------------------------------------------------------------------------
// CRC and byte output

static uint32_t crc_table[256];

static uint32_t crc(uint32_t c, const void *data, size_t n)
{
    if (!crc_table[1])
        for (uint32_t i = 0; i < 256; i++)
        {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            crc_table[i] = v;
        }
    const uint8_t *p = data;
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ (c >> 8);
    return c;
}

static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static void chunk(pack_t *p, const char *type, const void *data, uint32_t n)
{
    uint8_t h[8], tail[4];
    be32(h, n);
    memcpy(h + 4, type, 4);
    uint32_t c = crc(crc(~0u, h + 4, 4), data, n);
    be32(tail, ~c);
    if (p->ok) p->ok = p->sink(p->ctx, h, 8) && (!n || p->sink(p->ctx, data, n)) && p->sink(p->ctx, tail, 4);
}

static void flush(pack_t *p)
{
    if (p->used) chunk(p, p->chunk, p->out, p->used);
    p->used = 0;
    if (p->pump) p->pump();
}

static inline void put(pack_t *p, uint32_t v, int n)
{
    p->bits |= v << p->have;
    p->have += n;
    while (p->have >= 8)
    {
        p->out[p->used++] = p->bits;
        if (p->used == sizeof(p->out)) flush(p);
        p->bits >>= 8;
        p->have -= 8;
    }
}

// ---------------------------------------------------------------------------
// Deflate: one hash bucket of two, Huffman codes made for each block

static const uint16_t length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67,
                                         83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t length_bits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5,
                                        5, 5, 0};
static const uint16_t distance_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
                                           769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t distance_bits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10,
                                          11, 11, 12, 12, 13, 13};

static int length_code(int n)
{
    if (n == 258) return 28;
    if (n < 11) return n - 3;
    int v = n - 3, top = 31 - __builtin_clz(v);     // v >= 8
    return (top - 1) * 4 + (v >> (top - 2) & 3);
}

static int distance_code(int d)
{
    if (d < 5) return d - 1;
    int v = d - 1, top = 31 - __builtin_clz(v);
    return top * 2 + (v >> (top - 1) & 1);
}

// Code lengths of a Huffman tree no deeper than limit.
static void tree(pack_t *p, uint16_t *freq, int n, int limit, uint8_t *len, uint16_t *code)
{
    int used = 0;
    for (int i = 0; i < n; i++) used += freq[i] != 0;
    // A decoder may refuse a tree of a single code.
    for (int i = 0; used < 2; i++)
        if (!freq[i]) { freq[i] = 1; used++; }
    for (;;)
    {
        int k = 0;
        for (int i = 0; i < n; i++)
            if (freq[i])
            {
                int j = k++;
                while (j > 0 && freq[p->order[j - 1]] > freq[i]) { p->order[j] = p->order[j - 1]; j--; }
                p->order[j] = i;
            }
        for (int i = 0; i < k; i++) p->weight[i] = freq[p->order[i]];
        int leaf = 0, node = k, end = k;
        while (end < 2 * k - 1)
        {
            uint32_t sum = 0;
            for (int two = 0; two < 2; two++)
            {
                int take = leaf < k && (node == end || p->weight[leaf] <= p->weight[node]) ? leaf++ : node++;
                sum += p->weight[take];
                p->parent[take] = end;
            }
            p->weight[end++] = sum;
        }
        memset(len, 0, n);
        int most = 0;
        p->weight[end - 1] = 0;     // from here on: depth
        for (int i = end - 2; i >= 0; i--)
        {
            p->weight[i] = p->weight[p->parent[i]] + 1;
            if (i < k)
            {
                len[p->order[i]] = p->weight[i];
                if ((int)p->weight[i] > most) most = p->weight[i];
            }
        }
        if (most <= limit) break;
        for (int i = 0; i < n; i++)
            if (freq[i]) freq[i] = freq[i] / 2 + 1;
    }
    uint16_t next[17] = {0}, count[17] = {0};
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    for (int b = 1; b <= 16; b++) next[b] = (next[b - 1] + count[b - 1]) << 1;
    for (int i = 0; i < n; i++)
    {
        uint32_t v = len[i] ? next[len[i]]++ : 0, r = 0;
        for (int b = 0; b < len[i]; b++) { r = r << 1 | (v & 1); v >>= 1; }
        code[i] = r;
    }
}

static void block(pack_t *p, bool last)
{
    p->literal[256]++;
    tree(p, p->literal, 286, 15, p->len, p->code);
    tree(p, p->distance, 30, 15, p->len_d, p->code_d);
    int nl = 286, nd = 30;
    while (nl > 257 && !p->len[nl - 1]) nl--;
    while (nd > 1 && !p->len_d[nd - 1]) nd--;
    // Run lengths of the two tables: symbol, extra.
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t *all = p->row[2], *run = p->row[1];
    memcpy(all, p->len, nl);
    memcpy(all + nl, p->len_d, nd);
    int n = nl + nd, runs = 0;
    memset(p->lengths, 0, sizeof(p->lengths));
    for (int i = 0; i < n;)
    {
        int v = all[i], k = 1;
        while (i + k < n && all[i + k] == v) k++;
        i += k;
        if (v == 0)
            while (k >= 3)
            {
                int c = k > 138 ? 138 : k, s = c > 10 ? 18 : 17;
                run[runs * 2] = s; run[runs++ * 2 + 1] = c - (s == 18 ? 11 : 3);
                p->lengths[s]++;
                k -= c;
            }
        else
        {
            run[runs * 2] = v; run[runs++ * 2 + 1] = 0; p->lengths[v]++;
            k--;
            while (k >= 3)
            {
                int c = k > 6 ? 6 : k;
                run[runs * 2] = 16; run[runs++ * 2 + 1] = c - 3; p->lengths[16]++;
                k -= c;
            }
        }
        while (k-- > 0) { run[runs * 2] = v; run[runs++ * 2 + 1] = 0; p->lengths[v]++; }
    }
    tree(p, p->lengths, 19, 7, p->len_l, p->code_l);
    int nc = 19;
    while (nc > 4 && !p->len_l[order[nc - 1]]) nc--;
    put(p, last, 1); put(p, 2, 2);
    put(p, nl - 257, 5); put(p, nd - 1, 5); put(p, nc - 4, 4);
    for (int i = 0; i < nc; i++) put(p, p->len_l[order[i]], 3);
    for (int i = 0; i < runs; i++)
    {
        int s = run[i * 2];
        put(p, p->code_l[s], p->len_l[s]);
        if (s >= 16) put(p, run[i * 2 + 1], s == 16 ? 2 : s == 17 ? 3 : 7);
    }
    for (int i = 0; i < p->syms; i++)
    {
        uint32_t s = p->sym[i];
        int l = s >> 16, d = s & 0xffff;
        if (!l) { put(p, p->code[d], p->len[d]); continue; }
        int c = length_code(l);
        put(p, p->code[257 + c], p->len[257 + c]);
        put(p, l - length_base[c], length_bits[c]);
        c = distance_code(d + 1);
        put(p, p->code_d[c], p->len_d[c]);
        put(p, d + 1 - distance_base[c], distance_bits[c]);
        if (p->pump && !(i & 1023)) p->pump();
    }
    put(p, p->code[256], p->len[256]);
    p->syms = 0;
    memset(p->literal, 0, sizeof(p->literal));
    memset(p->distance, 0, sizeof(p->distance));
}

static void squeeze(pack_t *p, bool finish)
{
    const uint8_t *w = p->window;
    while (p->at < p->fill && (finish || p->fill - p->at >= 264))
    {
        int left = p->fill - p->at, best = 0, from = 0;
        if (left >= 4)
        {
            const uint8_t *s = w + p->at;
            uint32_t v = s[0] | s[1] << 8 | s[2] << 16 | (uint32_t)s[3] << 24;
            uint16_t *slot = p->head[v * 2654435761u >> 20];
            int most = left > 258 ? 258 : left;
            for (int i = 0; i < 2; i++)
            {
                // Position 0 stands for an empty slot.
                int c = slot[i];
                if (!c || c >= p->at || p->at - c > PACK_WINDOW) continue;
                const uint8_t *o = w + c;
                if (best && o[best] != s[best]) continue;
                int n = 0;
                while (n < most && o[n] == s[n]) n++;
                if (n > best) { best = n; from = p->at - c; if (n == most) break; }
            }
            slot[1] = slot[0];
            slot[0] = p->at;
        }
        if (best >= 4)
        {
            p->sym[p->syms++] = (uint32_t)best << 16 | (from - 1);
            p->literal[257 + length_code(best)]++;
            p->distance[distance_code(from)]++;
            p->at += best;
        }
        else
        {
            p->sym[p->syms++] = w[p->at];
            p->literal[w[p->at++]]++;
        }
        if (p->syms == PACK_SYMBOLS) block(p, false);
    }
}

static void deflate_start(pack_t *p, const char *type)
{
    memcpy(p->chunk, type, 5);
    p->bits = p->have = p->used = p->syms = 0;
    p->at = p->fill = 1;
    p->window[0] = 0;
    p->adler = 1;
    memset(p->head, 0, sizeof(p->head));
    memset(p->literal, 0, sizeof(p->literal));
    memset(p->distance, 0, sizeof(p->distance));
    put(p, 0x78, 8);
    put(p, 0x01, 8);
}

static void deflate_add(pack_t *p, const void *data, int n)
{
    const uint8_t *s = data;
    uint32_t a = p->adler & 0xffff, b = p->adler >> 16;
    for (int i = 0; i < n; i++)
    {
        a += s[i]; b += a;
        if ((i & 2047) == 2047 || i == n - 1) { a %= 65521; b %= 65521; }
    }
    p->adler = b << 16 | a;
    while (n)
    {
        int room = 2 * PACK_WINDOW - p->fill;
        if (!room)
        {
            squeeze(p, false);
            // Keep one window of history behind the next byte.
            int drop = p->at - PACK_WINDOW;
            memmove(p->window, p->window + drop, p->fill - drop);
            for (int i = 0; i < 4096; i++)
                for (int k = 0; k < 2; k++) p->head[i][k] = p->head[i][k] > drop ? p->head[i][k] - drop : 0;
            p->fill -= drop;
            p->at -= drop;
            if (p->pump) p->pump();
            continue;
        }
        if (room > n) room = n;
        memcpy(p->window + p->fill, s, room);
        p->fill += room;
        s += room;
        n -= room;
    }
}

static void deflate_end(pack_t *p)
{
    squeeze(p, true);
    block(p, true);
    if (p->have) put(p, 0, 8 - p->have);
    for (int i = 24; i >= 0; i -= 8) put(p, p->adler >> i & 255, 8);
    flush(p);
}

// ---------------------------------------------------------------------------
// PNG out

static inline uint8_t up5(unsigned v) { return v << 3 | v >> 2; }

static int cost(const uint8_t *row, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) sum += row[i] < 128 ? row[i] : 256 - row[i];
    return sum;
}

void png_thumb(const uint16_t *px, int w, int h, uint16_t out[THUMB_W * THUMB_H])
{
    int sh = w * THUMB_H / THUMB_W;
    if (sh > h) sh = h;
    for (int y = 0; y < THUMB_H; y++)
        for (int x = 0; x < THUMB_W; x++)
        {
            int x0 = x * w / THUMB_W, x1 = (x + 1) * w / THUMB_W, y0 = y * sh / THUMB_H, y1 = (y + 1) * sh / THUMB_H;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++)
                {
                    uint16_t v = px[j * w + i];
                    if (!(v & 0x8000)) v = 0xffff;
                    r += v & 31; g += v >> 5 & 31; b += v >> 10 & 31; n++;
                }
            out[y * THUMB_W + x] = 0x8000 | b / n << 10 | g / n << 5 | r / n;
        }
}

bool png_write(pack_t *p, const png_page_t *page, pack_sink_t sink, void *ctx, void (*pump)(void))
{
    const int w = page->w, h = page->h, n = w * h;
    if (w < 1 || h < 1 || w > 256 || !page->px || !sink) return false;
    p->sink = sink;
    p->ctx = ctx;
    p->pump = pump;
    p->ok = true;
    // A drawing has few colours: a palette file is a third of the size.
    uint8_t *const palette = p->palette, *const before = p->before, *const line = p->line;
    memset(p->map, 0, sizeof(p->map));
    bool clear = false;
    for (int i = 0; i < n && !clear; i++) clear = !(page->px[i] & 0x8000);
    int colors = clear;
    if (clear) memset(palette, 255, 3);
    for (int i = 0; i < n && colors <= 256; i++)
    {
        uint16_t v = page->px[i];
        if (!(v & 0x8000)) continue;
        v &= 0x7fff;
        // The first palette entry must stay distinguishable from "new".
        if (p->map[v] || (colors > clear && palette[clear * 3] == up5(v & 31) &&
                          palette[clear * 3 + 1] == up5(v >> 5 & 31) && palette[clear * 3 + 2] == up5(v >> 10))) continue;
        if (colors < 256)
        {
            p->map[v] = colors;
            palette[colors * 3] = up5(v & 31);
            palette[colors * 3 + 1] = up5(v >> 5 & 31);
            palette[colors * 3 + 2] = up5(v >> 10);
        }
        colors++;
    }
    if (pump) pump();
    const bool indexed = colors <= 256;
    static const uint8_t magic[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    p->ok = sink(ctx, magic, 8);
    uint8_t head[13] = {0};
    be32(head, w);
    be32(head + 4, h);
    head[8] = 8;
    head[9] = indexed ? 3 : clear ? 6 : 2;
    chunk(p, "IHDR", head, 13);
    static const uint8_t intent = 0;
    chunk(p, "sRGB", &intent, 1);
    if (indexed)
    {
        chunk(p, "PLTE", palette, colors * 3);
        if (clear) chunk(p, "tRNS", &intent, 1);
    }
    if (page->thumb) chunk(p, "dsTH", page->thumb, THUMB_W * THUMB_H * 2);
    deflate_start(p, "IDAT");
    const int size = indexed ? 1 : clear ? 4 : 3, bytes = w * size;
    uint8_t *now = p->row[0], *try_ = p->row[1], *last = p->row[2];
    memset(before, 0, bytes);
    for (int y = 0; y < h; y++)
    {
        const uint16_t *s = page->px + y * w;
        uint8_t *o = now + 1;
        now[0] = 0;
        if (indexed)
        {
            for (int x = 0; x < w; x++) *o++ = s[x] & 0x8000 ? p->map[s[x] & 0x7fff] ?: clear : 0;
            deflate_add(p, now, bytes + 1);
        }
        else
        {
            for (int x = 0; x < w; x++)
            {
                uint16_t v = s[x];
                *o++ = up5(v & 31); *o++ = up5(v >> 5 & 31); *o++ = up5(v >> 10 & 31);
                if (clear) *o++ = v & 0x8000 ? 255 : 0;
            }
            // Sub and Up cover what a photograph needs here.
            try_[0] = 1;
            last[0] = 2;
            for (int i = 0; i < bytes; i++)
            {
                try_[i + 1] = now[i + 1] - (i >= size ? now[i + 1 - size] : 0);
                last[i + 1] = now[i + 1] - before[i];
            }
            memcpy(before, now + 1, bytes);
            int a = cost(now + 1, bytes), b = cost(try_ + 1, bytes), c = cost(last + 1, bytes);
            const uint8_t *best = b <= a && b <= c ? try_ : c <= a ? last : now;
            // block() borrows row[1] and row[2]: hand over a copy that stays.
            memcpy(line, best, bytes + 1);
            deflate_add(p, line, bytes + 1);
        }
    }
    deflate_end(p);
    if (page->count)
    {
        // The checksum of the picture above: if another program has painted on
        // the file since, the layers are out of date and are not used.
        uint8_t info[12] = {1, page->count, page->active, page->paper, page->mark};
        be32(info + 8, p->adler);
        chunk(p, "dsPG", info, 12);
        if (page->trail && page->trail_bytes)
        {
            const uint8_t *t = page->trail;
            deflate_start(p, "dsRP");
            for (uint32_t at = 0, n; at < page->trail_bytes; at += n)
            {
                n = page->trail_bytes - at < 4096 ? page->trail_bytes - at : 4096;
                deflate_add(p, t + at, n);
            }
            deflate_end(p);
        }
        deflate_start(p, "dsLA");
        for (int l = 0; l < page->count; l++)
            for (int y = 0; y < h; y++) deflate_add(p, page->layer[l] + y * w, w * 2);
        deflate_end(p);
    }
    chunk(p, "IEND", NULL, 0);
    return p->ok;
}

// ---------------------------------------------------------------------------
// PNG in

// Calls for each chunk in order. Returns the offset of the next one, 0 at the end.
static size_t next_chunk(const uint8_t *f, size_t size, size_t at, const uint8_t **type, const uint8_t **data,
                         uint32_t *n)
{
    if (at + 12 > size) return 0;
    *n = rd32(f + at);
    *type = f + at + 4;
    *data = f + at + 8;
    return *n <= size - at - 12 ? at + 12 + *n : 0;
}

bool png_info(const uint8_t *f, size_t size, png_info_t *info)
{
    memset(info, 0, sizeof(*info));
    if (size < 45 || memcmp(f, "\x89PNG\r\n\x1a\n", 8) || memcmp(f + 12, "IHDR", 4) || rd32(f + 8) != 13) return false;
    uint32_t w = rd32(f + 16), h = rd32(f + 20);
    if (!w || !h || w > 4096 || h > 4096) return false;
    info->w = w; info->h = h;
    info->bits = f[24];
    info->type = f[25];
    info->interlaced = f[28];
    const uint8_t *type, *data;
    uint32_t n, sum = 0;
    for (size_t at = 8; (at = next_chunk(f, size, at, &type, &data, &n));)
        if (n >= 4 && !memcmp(type, "IDAT", 4)) sum = rd32(data + n - 4);
        else if (n && n < 4 && !memcmp(type, "IDAT", 4))
        {
            // The checksum lies across two chunks.
            for (uint32_t i = 0; i < n; i++) sum = sum << 8 | data[i];
        }
        else if (n == 12 && !memcmp(type, "dsPG", 4) && data[0] == 1 && data[1] >= 1 && data[1] <= 2 &&
                 rd32(data + 8) == sum)
        {
            info->layers = data[1];
            info->active = data[2] < data[1] ? data[2] : 0;
            info->paper = data[3];
            info->mark = data[4];
        }
    return true;
}

const uint16_t *png_find_thumb(const uint8_t *f, size_t size)
{
    const uint8_t *type, *data;
    uint32_t n;
    if (size < 45 || memcmp(f, "\x89PNG", 4)) return NULL;
    for (size_t at = 8; (at = next_chunk(f, size, at, &type, &data, &n));)
        if (n == THUMB_W * THUMB_H * 2 && !memcmp(type, "dsTH", 4)) return (const uint16_t *)(const void *)data;
        else if (!memcmp(type, "IDAT", 4)) break;
    return NULL;
}

static size_t gather(uint8_t *f, size_t size, const char *name, uint8_t **start)
{
    const uint8_t *type, *data;
    uint32_t n;
    size_t out = 0;
    *start = f;
    for (size_t at = 8, next; (next = next_chunk(f, size, at, &type, &data, &n)); at = next)
        if (!memcmp(type, name, 4))
        {
            // Always at or behind what is still to be read.
            if (!out) { *start = (uint8_t *)data; out = n; }
            else { memmove(*start + out, data, n); out += n; }
        }
        else if (out) break;    // they lie together
    return out;
}

bool png_read_layers(uint8_t *f, size_t size, const png_info_t *info, inflate_t inflate, void *work, uint16_t *out)
{
    if (!info->layers) return false;
    size_t want = (size_t)info->w * info->h * 2 * info->layers;
    uint8_t *data;
    size_t n = gather(f, size, "dsLA", &data);
    return n && inflate(work, data, n, (uint8_t *)out, want, true) == want;
}

size_t png_read_trail(uint8_t *f, size_t size, const png_info_t *info, inflate_t inflate, void *work, uint8_t *out,
                      size_t cap)
{
    const uint8_t *type, *data;
    uint32_t n;
    if (!info->layers) return 0;
    if (!out)
    {
        for (size_t at = 8; (at = next_chunk(f, size, at, &type, &data, &n));)
            if (!memcmp(type, "dsRP", 4)) return n;
            else if (!memcmp(type, "dsLA", 4)) break;
        return 0;
    }
    uint8_t *start;
    size_t have = gather(f, size, "dsRP", &start);
    size_t got = have ? inflate(work, start, have, out, cap, true) : 0;
    return got <= cap ? got : 0;
}

size_t png_raw_bytes(const png_info_t *i)
{
    int size = i->type == 0 || i->type == 3 ? 1 : i->type == 4 ? 2 : i->type == 2 ? 3 : i->type == 6 ? 4 : 0;
    if (!size || i->bits != 8 || i->interlaced) return 0;
    return ((size_t)i->w * size + 1) * i->h;
}

bool png_read(uint8_t *f, size_t size, const png_info_t *info, inflate_t inflate, void *work, uint8_t *raw,
              uint16_t *out)
{
    size_t want = png_raw_bytes(info);
    if (!want) return false;
    static uint8_t palette[1024];
    memset(palette, 255, sizeof(palette));
    const uint8_t *type, *data;
    uint32_t n;
    for (size_t at = 8; (at = next_chunk(f, size, at, &type, &data, &n));)
        if (!memcmp(type, "PLTE", 4))
            for (uint32_t i = 0; i < n / 3 && i < 256; i++) memcpy(palette + i * 4, data + i * 3, 3);
        else if (!memcmp(type, "tRNS", 4) && info->type == 3)
            for (uint32_t i = 0; i < n && i < 256; i++) palette[i * 4 + 3] = data[i];
    uint8_t *start;
    size_t have = gather(f, size, "IDAT", &start);
    if (!have || inflate(work, start, have, raw, want, true) != want) return false;
    const int px = info->type == 0 || info->type == 3 ? 1 : info->type == 4 ? 2 : info->type == 2 ? 3 : 4;
    const int stride = info->w * px;
    const uint8_t *up = NULL;
    for (int y = 0; y < info->h; y++)
    {
        uint8_t filter = *raw++;
        if (filter > 4) return false;
        for (int i = 0; i < stride; i++)
        {
            int a = i >= px ? raw[i - px] : 0, b = up ? up[i] : 0, c = up && i >= px ? up[i - px] : 0, v = 0;
            if (filter == 1) v = a;
            else if (filter == 2) v = b;
            else if (filter == 3) v = (a + b) >> 1;
            else if (filter == 4)
            {
                int pa = b - c, pb = a - c, pc = pa + pb;
                if (pa < 0) pa = -pa;
                if (pb < 0) pb = -pb;
                if (pc < 0) pc = -pc;
                v = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            raw[i] += v;
        }
        for (int x = 0; x < info->w; x++)
        {
            const uint8_t *s = raw + x * px;
            int r, g, b, a = 255;
            if (info->type == 3) { s = palette + *s * 4; r = s[0]; g = s[1]; b = s[2]; a = s[3]; }
            else if (px < 3) { r = g = b = s[0]; if (px == 2) a = s[1]; }
            else { r = s[0]; g = s[1]; b = s[2]; if (px == 4) a = s[3]; }
            *out++ = a < 128 ? 0 : 0x8000 | b >> 3 << 10 | g >> 3 << 5 | r >> 3;
        }
        up = raw;
        raw += stride;
    }
    return true;
}

// ---------------------------------------------------------------------------
// GIF

static void gif_bytes(gif_t *g, const void *data, size_t n) { if (g->ok) g->ok = g->sink(g->ctx, data, n); }

static bool gif_head(gif_t *g, int w, int h, const char *comment, const uint8_t *rgb, pack_sink_t sink, void *ctx)
{
    g->sink = sink; g->ctx = ctx; g->ok = true;
    g->w = w; g->h = h;
    uint8_t head[13] = {'G', 'I', 'F', '8', '9', 'a', w, w >> 8, h, h >> 8, rgb ? 0xf7 : 0x40, 0, 0};
    gif_bytes(g, head, 13);
    if (rgb) gif_bytes(g, rgb, 768);
    gif_bytes(g, "\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0", 19);
    size_t n = comment ? strlen(comment) : 0;
    if (n && n < 256)
    {
        uint8_t c[3] = {0x21, 0xfe, n};
        gif_bytes(g, c, 3);
        gif_bytes(g, comment, n);
        gif_bytes(g, "", 1);
    }
    return g->ok;
}

bool gif_begin(gif_t *g, int w, int h, const char *comment, pack_sink_t sink, void *ctx)
{
    return gif_head(g, w, h, comment, NULL, sink, ctx);
}

bool gif_begin_wide(gif_t *g, int w, int h, const char *comment, const uint8_t *rgb, pack_sink_t sink, void *ctx)
{
    return gif_head(g, w, h, comment, rgb, sink, ctx);
}

static void gif_code(gif_t *g, uint32_t v, int n)
{
    g->bits |= v << g->have;
    g->have += n;
    while (g->have >= 8)
    {
        g->out[1 + g->used++] = g->bits;
        g->bits >>= 8;
        g->have -= 8;
        if (g->used == 255) { g->out[0] = 255; gif_bytes(g, g->out, 256); g->used = 0; }
    }
}

bool gif_frame(gif_t *g, const uint8_t *index, const uint16_t palette[4], int hundredths)
{
    if (hundredths < 2) hundredths = 2;
    uint8_t control[8] = {0x21, 0xf9, 4, 4, hundredths, hundredths >> 8, 0, 0};
    gif_bytes(g, control, 8);
    uint8_t image[10] = {0x2c, 0, 0, 0, 0, g->w, g->w >> 8, g->h, g->h >> 8, 0x81};
    gif_bytes(g, image, 10);
    uint8_t colors[13];
    for (int i = 0; i < 4; i++)
    {
        colors[i * 3] = up5(palette[i] & 31);
        colors[i * 3 + 1] = up5(palette[i] >> 5 & 31);
        colors[i * 3 + 2] = up5(palette[i] >> 10 & 31);
    }
    colors[12] = 2;     // smallest code size
    gif_bytes(g, colors, 13);
    enum { CLEAR = 4, END = 5 };
    g->bits = g->have = g->used = 0;
    memset(g->child, 0, 4 * sizeof(g->child[0]));       // a new code clears its own row
    int next = END + 1, size = 3;
    gif_code(g, CLEAR, size);
    const int n = g->w * g->h;
    uint32_t prefix = index[0] & 3;
    for (int i = 1; i < n; i++)
    {
        const uint32_t c = index[i] & 3;
        uint16_t *to = &g->child[prefix][c];
        if (*to) { prefix = *to; continue; }
        gif_code(g, prefix, size);
        prefix = c;
        if (next < GIF_CODES)
        {
            *to = next;
            memset(g->child[next], 0, sizeof(g->child[next]));
            if (next == 1 << size && size < 12) size++;
            next++;
        }
        else
        {
            gif_code(g, CLEAR, size);
            memset(g->child, 0, 4 * sizeof(g->child[0]));
            next = END + 1;
            size = 3;
        }
    }
    gif_code(g, prefix, size);
    if (next == 1 << size && size < 12) size++;
    gif_code(g, END, size);
    if (g->have) gif_code(g, 0, 8 - g->have);
    if (g->used) { g->out[0] = g->used; gif_bytes(g, g->out, 1 + g->used); }
    gif_bytes(g, "", 1);
    return g->ok;
}

bool gif_frame_wide(gif_t *g, const uint8_t *index, int stride, int x, int y, int w, int h, int hundredths,
                    uint32_t *table)
{
    if (hundredths < 2) hundredths = 2;
    uint8_t head[19] = {0x21, 0xf9, 4, 4, hundredths, hundredths >> 8, 0, 0,
                        0x2c, x, x >> 8, y, y >> 8, w, w >> 8, h, h >> 8, 0, 8};
    gif_bytes(g, head, 19);
    enum { CLEAR = 256, END = 257 };
    g->bits = g->have = g->used = 0;
    memset(table, 0, GIF_SLOTS * sizeof(*table));
    int next = END + 1, size = 9;
    gif_code(g, CLEAR, size);
    index += y * stride + x;
    uint32_t prefix = index[0];
    for (int j = 0; j < h; j++, index += stride)
        for (int i = !j; i < w; i++)
        {
            // slot: prefix and byte above, the code of both below; 0 = free
            const uint32_t key = prefix << 8 | index[i];
            uint32_t at = (key * 2654435761u) >> 19;
            while (table[at] && table[at] >> 12 != key) at = (at + 1) & (GIF_SLOTS - 1);
            if (table[at]) { prefix = table[at] & 4095; continue; }
            gif_code(g, prefix, size);
            prefix = index[i];
            if (next < GIF_CODES)
            {
                table[at] = key << 12 | next;
                if (next == 1 << size && size < 12) size++;
                next++;
            }
            else
            {
                gif_code(g, CLEAR, size);
                memset(table, 0, GIF_SLOTS * sizeof(*table));
                next = END + 1;
                size = 9;
            }
        }
    gif_code(g, prefix, size);
    if (next == 1 << size && size < 12) size++;
    gif_code(g, END, size);
    if (g->have) gif_code(g, 0, 8 - g->have);
    if (g->used) { g->out[0] = g->used; gif_bytes(g, g->out, 1 + g->used); }
    gif_bytes(g, "", 1);
    return g->ok;
}

bool gif_end(gif_t *g)
{
    gif_bytes(g, ";", 1);
    return g->ok;
}

bool gif_open(gif_reader_t *r, const uint8_t *f, size_t size)
{
    memset(r, 0, sizeof(*r));
    if (size < 14 || memcmp(f, "GIF8", 4)) return false;
    r->file = f; r->size = size;
    r->w = f[6] | f[7] << 8;
    r->h = f[8] | f[9] << 8;
    r->at = 13;
    if (f[10] & 0x80)
    {
        r->global_count = 2 << (f[10] & 7);
        if (r->at + r->global_count * 3 > size) return false;
        for (int i = 0; i < r->global_count; i++)
        {
            const uint8_t *c = f + r->at + i * 3;
            r->global[i] = 0x8000 | c[2] >> 3 << 10 | c[1] >> 3 << 5 | c[0] >> 3;
        }
        r->at += r->global_count * 3;
    }
    return r->w && r->h && r->w <= 1024 && r->h <= 1024;
}

int gif_next(gif_reader_t *r, uint8_t *index, uint16_t palette[4], void *work)
{
    const uint8_t *f = r->file;
    uint16_t *prefix = work;                            // 4096
    uint8_t *suffix = (uint8_t *)work + 8192, *stack = suffix + 4096;   // 4096 each
    for (;;)
    {
        if (r->at >= r->size) return 0;
        uint8_t kind = f[r->at++];
        if (kind == 0x3b) return 0;
        if (kind == 0x21)
        {
            if (r->at >= r->size) return -1;
            uint8_t label = f[r->at++];
            for (bool first = true;; first = false)
            {
                if (r->at >= r->size) return -1;
                int n = f[r->at++];
                if (!n) break;
                if (r->at + n > r->size) return -1;
                if (label == 0xf9 && n >= 4) r->hundredths = f[r->at + 1] | f[r->at + 2] << 8;
                if (label == 0xfe && first && !r->comment[0])
                {
                    int k = n < (int)sizeof(r->comment) - 1 ? n : (int)sizeof(r->comment) - 1;
                    memcpy(r->comment, f + r->at, k);
                    r->comment[k] = 0;
                }
                r->at += n;
            }
            continue;
        }
        if (kind != 0x2c || r->at + 10 > r->size) return -1;
        const uint8_t *d = f + r->at;
        int x0 = d[0] | d[1] << 8, y0 = d[2] | d[3] << 8, w = d[4] | d[5] << 8, h = d[6] | d[7] << 8, flags = d[8];
        r->at += 9;
        if (!w || !h || x0 + w > r->w || y0 + h > r->h) return -1;
        r->colors = flags & 0x80 ? 2 << (flags & 7) : r->global_count;
        for (int i = 0; i < 4; i++) palette[i] = i < r->global_count ? r->global[i] : 0x8000;
        if (flags & 0x80)
        {
            if (r->at + r->colors * 3 >= r->size) return -1;
            for (int i = 0; i < 4 && i < r->colors; i++)
            {
                const uint8_t *c = f + r->at + i * 3;
                palette[i] = 0x8000 | c[2] >> 3 << 10 | c[1] >> 3 << 5 | c[0] >> 3;
            }
            r->at += r->colors * 3;
        }
        int least = f[r->at++];
        if (least < 2 || least > 8) return -1;
        const int clear = 1 << least, end = clear + 1;
        int next = end + 1, size = least + 1, old = -1, first = 0, total = w * h, done = 0, left = 0;
        uint32_t bits = 0;
        int have = 0;
        bool stop = false;
        for (int i = 0; i < clear; i++) { prefix[i] = 0; suffix[i] = i; }
        while (!stop)
        {
            while (have < size)
            {
                if (!left)
                {
                    if (r->at >= r->size) return -1;
                    left = f[r->at++];
                    if (!left) { stop = true; break; }
                    if (r->at + left > r->size) return -1;
                }
                bits |= (uint32_t)f[r->at++] << have;
                have += 8;
                left--;
            }
            if (stop) break;
            int code = bits & ((1 << size) - 1);
            bits >>= size;
            have -= size;
            if (code == clear) { next = end + 1; size = least + 1; old = -1; continue; }
            if (code == end) break;
            int n = 0, c = code;
            if (old < 0) { if (code >= clear) return -1; }
            else if (c >= next) { if (c > next) return -1; stack[n++] = first; c = old; }
            while (c >= clear) { if (n >= 4095) return -1; stack[n++] = suffix[c]; c = prefix[c]; }
            first = c;
            stack[n++] = c;
            if (old >= 0 && next < 4096)
            {
                prefix[next] = old;
                suffix[next++] = first;
                if (next == 1 << size && size < 12) size++;
            }
            old = code;
            while (n && done < total)
            {
                int row = done / w;
                if (flags & 0x40)
                {
                    int a = (h + 7) / 8, b = a + (h + 3) / 8, e = b + (h + 1) / 4;
                    row = row < a ? row * 8 : row < b ? (row - a) * 8 + 4 : row < e ? (row - b) * 4 + 2 : (row - e) * 2 + 1;
                }
                index[(y0 + row) * r->w + x0 + done % w] = stack[--n];
                done++;
            }
        }
        // Skip what is left of the data.
        if (!stop)
        {
            r->at += left;
            while (r->at < r->size && f[r->at]) r->at += 1 + f[r->at];
            r->at++;
        }
        return done == total ? 1 : -1;
    }
}
