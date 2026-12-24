// Sticker photos: averages, films, frames and the JPEG writer.
// usage: test_photo DIR. Writes contact sheets and pictures there.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../studio.twl/photo.h"
#include "photo_scene.h"

static const char *dir;
static void ppm(const char *name, const uint16_t *px, int w, int h)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) for (int k = 0; k < 3; k++) { const int v = px[i] >> (5 * k) & 31; fputc(v << 3 | v >> 2, f); }
    fclose(f);
}

static uint8_t *yuv_scene(int frame, int which)
{
    uint8_t *y = malloc(640 * 480 * 2);
    for (int j = 0; j < 480; j++) for (int i = 0; i < 640; i++)
    {
        uint8_t c[3];
        scene(c, i, j, 640, 480, frame, which);
        uint8_t *p = y + (j * 640 + i) * 2;
        p[0] = (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
        const int v = (i & 1 ? (128 * c[0] - 107 * c[1] - 21 * c[2]) >> 8 : (-43 * c[0] - 85 * c[1] + 128 * c[2]) >> 8) + 128;
        p[1] = v < 0 ? 0 : v > 255 ? 255 : v;
    }
    return y;
}

// The parts that the pages with the camera use: the piece of a picture, the
// one ink of the flipbook, the sticker cut out along a line.
static void pages(const uint8_t *yuv, film_t *film)
{
    slot_t s;
    for (int sw = 256; sw <= 640; sw += 384) for (int w = 8; w <= sw; w += 13) for (int h = 8; h <= sw * 3 / 4; h += 11)
    {
        const int sh = sw * 3 / 4;
        photo_shape(sw, sh, w, h, &s);
        assert(s.x >= 0 && s.y >= 0 && !(s.x & 1) && !(s.w & 1) && s.w >= 2 && s.h >= 1 && s.x + s.w <= sw && s.y + s.h <= sh);
        assert((s.w >= sw - 2 || s.h == sh) && abs(s.w * h - s.h * w) <= 3 * (w > h ? w : h));
    }

    // The part made small: near the true average, and the same in one go as in pieces.
    static const int sizes[][2] = {{232, 128}, {88, 66}, {384, 288}, {192, 192}, {640, 480}, {8, 100}};
    uint32_t *work = malloc(PHOTO_CUT_WORK);
    film_make(film, FILM_NONE);
    int most = 0;
    for (unsigned k = 0; k < sizeof(sizes) / sizeof(*sizes); k++)
    {
        const int w = sizes[k][0], h = sizes[k][1];
        uint16_t *a = malloc(w * h * 2), *b = malloc(w * h * 2);
        photo_shape(640, 480, w, h, &s);
        photo_cut(a, w, h, yuv, 640, &s, film, work, NULL);
        photo_cut_open(work, b, w, h, yuv, 640, &s, film);
        for (int n = 1; !photo_cut_rows(work, n); n = n * 5 % 37) {}
        assert(!memcmp(a, b, w * h * 2));
        const double fx = (double)s.w / w, fy = (double)s.h / h;
        for (int y = 1; y < h - 4; y += 4 + h / 30) for (int x = 1; x < w - 4; x += 4 + w / 30)
        {
            // 4 x 4 pixels together, as they are dithered; green has the least of the colour difference.
            double sum = 0, area = 0;
            int got = 0;
            for (int j = 0; j < 16; j++) got += a[(y + j / 4) * w + x + j % 4] >> 5 & 31;
            for (int j = (int)(y * fy); j < (y + 4) * fy; j++) for (int i = (int)(x * fx); i < (x + 4) * fx; i++)
            {
                const double e = (fmin(i + 1, (x + 4) * fx) - fmax(i, x * fx)) * (fmin(j + 1, (y + 4) * fy) - fmax(j, y * fy));
                const uint8_t *p = yuv + ((s.y + j) * 640 + s.x + (i & ~1)) * 2;
                sum += e * fmax(0, fmin(255, p[(i & 1) * 2] - (88 * (p[1] - 128) + 183 * (p[3] - 128)) / 256.));
                area += e;
            }
            const int off = abs((int)(got * 255 / 31. / 16 - sum / area));
            if (off > most) most = off;
        }
        free(a); free(b);
    }
    printf("parts of a picture: at most %d of 255 beside the true average\n", most);
    assert(most <= 6);

    // From the view to a picture and through a film.
    static uint16_t px[256 * 192], back[256 * 192];
    static uint8_t y[256 * 192 * 2];
    for (int i = 0; i < 256 * 192; i++) { const int v = (i & ~1) * 2654435761u >> 27; px[i] = 0x8000 | v | v << 5 | v << 10; }
    photo_to_yuv(y, px, 256 * 192);
    photo_cut(back, 256, 192, y, 256, &(slot_t){0, 0, 256, 192}, film, work, NULL);
    for (int i = 0; i < 256 * 192; i++) for (int k = 0; k < 15; k += 5) assert(abs((px[i] >> k & 31) - (back[i] >> k & 31)) <= 1);
    uint8_t *copy = malloc(640 * 480 * 2);
    memcpy(copy, yuv, 640 * 480 * 2);
    photo_film(copy, 640, 480, film, NULL);
    double off = 0;
    for (int i = 0; i < 640 * 480 * 2; i += 2) off += abs(copy[i] - yuv[i]);
    assert(off / (640 * 480) < 2);
    film_make(film, FILM_GRAY);
    photo_film(copy, 640, 480, film, NULL);
    // Grey has a trace of blue in the shadows.
    for (int i = 1; i < 640 * 480 * 2; i += 2) assert(abs(copy[i] - 128) <= 4);
    free(copy);

    // One ink: empty for white, full for black, more of it the darker it is.
    static uint32_t dots[192][8];
    static uint8_t line[PHOTO_DOTS_WORK];
    uint8_t range[2] = {0, 255};
    int before = -1;
    for (int v = 31; v >= 0; v--)
    {
        int n = 0;
        for (int i = 0; i < 256 * 192; i++) px[i] = 0x8000 | v | v << 5 | v << 10;
        photo_dots(dots, px, range, line);
        for (int i = 0; i < 192 * 8; i++) n += __builtin_popcount(dots[i >> 3][i & 7]);
        assert(n >= before && (v != 31 || !n) && (v || n == 256 * 192));
        before = n;
        uint8_t own[2];
        photo_range(px, own);
        assert(own[1] > own[0] && own[1] - own[0] >= 60);
    }

    // The line against the winding rule, worked out for each pixel by itself.
    enum { W = 97, H = 61 };
    uint8_t *mask = malloc(W * H);
    for (int t = 0; t < 300; t++)
    {
        int16_t p[24][2];
        const int n = 3 + rand() % 22;
        for (int i = 0; i < n; i++) { p[i][0] = rand() % ((W + 40) * 16) - 320; p[i][1] = rand() % ((H + 40) * 16) - 320; }
        photo_outline(mask, W, H, p, n);
        for (int yy = 0; yy < H; yy++) for (int x = 0; x < W; x++)
        {
            int wind = 0;
            bool edge = false;
            for (int i = 0, j = n - 1; i < n; j = i++)
            {
                const int at = yy * 16 + 8, y0 = p[j][1], y1 = p[i][1];
                if ((y0 <= at) == (y1 <= at)) continue;
                const double v = p[j][0] + (double)(p[i][0] - p[j][0]) * (at - y0) / (y1 - y0) - (x * 16 + 8);
                if (fabs(v) < 1.01) edge = true;
                if (v < 0) wind += y1 > y0 ? 1 : -1;
            }
            assert(edge || mask[yy * W + x] == (wind != 0));
        }
    }
    photo_outline(mask, W, H, NULL, 0);
    for (int i = 0; i < W * H; i++) assert(!mask[i]);

    // Stickers of every shape: clear at the rim, white around, the colour inside.
    int ow, oh, made = 0;
    for (int up = 0; up < 2; up++) for (int t = 0; t < 200; t++)
    {
        const int w = 4 + rand() % (W - 4), h = 4 + rand() % (H - 4), size = 24 + rand() % 41;
        uint8_t *m = malloc(w * h);
        uint16_t *in = malloc((w * h * 2) << 2 * up), *o = malloc(size * size * 2);
        int area = 0;
        for (int i = 0; i < w * h; i++) area += m[i] = t < 20 ? 1 : (i % w - w / 2) * (i % w - w / 2) * h * h + (i / w - h / 2) * (i / w - h / 2) * w * w < w * w * h * h / 4;
        for (int i = 0; i < (w * h) << 2 * up; i++) in[i] = 0x8000 | 21 | 9 << 5 | 14 << 10;
        if (photo_sticker(o, size, &ow, &oh, in, m, w, h, up, NULL))
        {
            made++;
            assert(ow <= size && oh <= size && ow > 6 && oh > 6);
            for (int i = 0; i < ow * oh; i++)
                assert(!o[i] || o[i] == 0xffff || o[i] == (0x8000 | 18 | 17 << 5 | 18 << 10) || o[i] == (0x8000 | 21 | 9 << 5 | 14 << 10));
            assert(o[oh / 2 * ow + ow / 2] == (0x8000 | 21 | 9 << 5 | 14 << 10) && !o[0]);
            assert(o[oh / 2 * ow + 1] == 0xffff || o[oh / 2 * ow + 2] == 0xffff);
        }
        else assert(area < 40 || w < 6 || h < 6 || w > 4 * h || h > 4 * w);        // under 4 pixels when made small
        free(m); free(in); free(o);
    }
    assert(made > 300);
    memset(mask, 0, W * H);
    assert(!photo_sticker(px, 64, &ow, &oh, px, mask, W, H, 0, NULL));
    free(mask); free(work);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    dir = argv[1];
    void *work = malloc(PHOTO_WORK);
    film_t *film = malloc(sizeof(film_t));
    uint8_t *rgb[4], *yuv[4];
    for (int i = 0; i < 4; i++)
    {
        yuv[i] = yuv_scene(i * 13 + 2, i);
        rgb[i] = malloc(PHOTO_BYTES);
        photo_from_yuv(rgb[i], yuv[i], 640, 480, work, NULL);
    }

    // The average against one worked out directly.
    double worst = 0;
    for (int y = 0; y < 192; y += 7) for (int x = 0; x < 256; x += 5)
    {
        double sum = 0, area = 0;
        for (int j = (int)(y * 2.5); j < (y + 1) * 2.5; j++) for (int i = (int)(x * 2.5); i < (x + 1) * 2.5; i++)
        {
            const double a = fmin(i + 1, (x + 1) * 2.5) - fmax(i, x * 2.5), b = fmin(j + 1, (y + 1) * 2.5) - fmax(j, y * 2.5);
            const uint8_t *p = yuv[0] + (j * 640 + (i & ~1)) * 2;
            const double Y = p[(i & 1) * 2], V = p[3] - 128;
            double r = Y + floor(359 * V / 256);
            sum += a * b * fmax(0, fmin(255, r));
            area += a * b;
        }
        worst = fmax(worst, fabs(sum / area - rgb[0][(y * 256 + x) * 3]));
    }
    printf("640 x 480 to 256 x 192: at most %.2f of 255 beside the true average\n", worst);
    assert(worst < 1.1);

    // Every size of card pictures, flat colours stay flat.
    static const int sizes[][2] = {{1, 1}, {2, 300}, {300, 2}, {256, 192}, {255, 191}, {257, 193}, {97, 400}, {2048, 33}, {1024, 768}, {64, 48}, {3, 4}};
    uint8_t *out = malloc(PHOTO_BYTES);
    for (unsigned k = 0; k < sizeof(sizes) / sizeof(*sizes); k++)
    {
        const int w = sizes[k][0], h = sizes[k][1];
        uint16_t *px = malloc(w * h * 2);
        for (int c = 0; c < 3; c++)
        {
            const uint16_t v = c == 0 ? 0x7fff : c == 1 ? 0 : 0x1234;
            for (int i = 0; i < w * h; i++) px[i] = v;
            memset(out, 0x55, PHOTO_BYTES);
            photo_from_pixels(out, px, w, h, 0, false, work, NULL);
            const int r = v & 31;
            for (int i = 0; i < PHOTO_BYTES; i += 3) assert(abs(out[i] - (r << 3 | r >> 2)) <= 1);
        }
        free(px);
    }

    // Turned and mirrored as the picture viewer shows it.
    {
        enum { A = 130, B = 60 };
        static uint16_t px[A * B], turned[A * B];
        uint8_t *one = malloc(PHOTO_BYTES);
        for (int i = 0; i < A * B; i++) px[i] = i * 2654435761u >> 17;
        for (int t = 0; t < 8; t++)
        {
            const int turn = t & 3, w = turn & 1 ? B : A, h = turn & 1 ? A : B;
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
            {
                int sx = turn == 0 ? x : turn == 1 ? y : turn == 2 ? A - 1 - x : A - 1 - y;
                const int sy = turn == 0 ? y : turn == 1 ? B - 1 - x : turn == 2 ? B - 1 - y : x;
                if (t & 4) sx = A - 1 - sx;     // the mirror comes before the turn
                turned[y * w + x] = px[sy * A + sx];
            }
            photo_from_pixels(out, px, A, B, turn, t & 4, work, NULL);
            photo_from_pixels(one, turned, w, h, 0, false, work, NULL);
            assert(!memcmp(out, one, PHOTO_BYTES));
        }
        // The reduced copy for the screen: every pixel lies among those it stands for.
        uint16_t *small = malloc(192 * 144 * 2);
        film_make(film, FILM_NONE);
        photo_small(small, one, film);
        for (int y = 0; y < 144; y++) for (int x = 0; x < 192; x++)
        {
            int low = 255, high = 0;
            for (int j = y * 4 / 3; j <= (y * 4 + 2) / 3; j++) for (int i = x * 4 / 3; i <= (x * 4 + 2) / 3; i++)
            {
                const int v = one[(j * 256 + i) * 3];
                if (v < low) low = v;
                if (v > high) high = v;
            }
            const int v = (small[y * 192 + x] & 31) << 3;
            assert(v >= low - 9 && v <= high + 1);
        }
        free(small); free(one);
    }

    // Films: grey stays between its neighbours, nothing turns over.
    for (int f = 0; f < PHOTO_FILMS; f++)
    {
        film_make(film, f);
        int before[3] = {-1, -1, -1};
        for (int i = 0; i < 256; i++)
        {
            const uint32_t v = film->r[i] + film->g[i] + film->b[i];
            assert((v >> 20) <= 1023 && (v >> 10 & 1023) + 12 >= (uint32_t)i * 4 && (v & 1023) + 12 >= (uint32_t)i * 4);
            for (int c = 0; c < 3; c++) { const int o = film->curve[c][v >> (20 - 10 * c) & 1023]; assert(o >= before[c]); before[c] = o; }
        }
        for (uint32_t r = 0; r < 256; r += 15) for (uint32_t g = 0; g < 256; g += 15) for (uint32_t b = 0; b < 256; b += 15)
        {
            // The three sums never run into each other.
            const uint64_t v = (uint64_t)film->r[r] + film->g[g] + film->b[b];
            assert(v < 1ull << 30);
            assert((film->r[r] & 1023) + (film->g[g] & 1023) + (film->b[b] & 1023) < 1024);
            assert((film->r[r] >> 10 & 1023) + (film->g[g] >> 10 & 1023) + (film->b[b] >> 10 & 1023) < 1024);
            if (f == FILM_NONE) assert(abs((int)(v >> 20) / 4 - (int)r) <= 1);
        }
    }

    // All frames, both ways, with the films.
    uint16_t *sheet = malloc(PHOTO_W * PHOTO_H * 2), *all = malloc(4 * 264 * 6 * 200 * 2);
    for (int i = 0; i < 4 * 264 * 6 * 200; i++) all[i] = 0x9ce7;
    for (int f = 0; f < PHOTO_FRAMES * 2; f++)
    {
        const bool four = f < PHOTO_FRAMES;
        const int k = f % PHOTO_FRAMES;
        slot_t s[4];
        const int n = photo_slots(k, four, s);
        photo_frame(sheet, k, four);
        for (int i = 0; i < n; i++)
        {
            assert(s[i].x >= 0 && s[i].y >= 0 && s[i].x + s[i].w <= PHOTO_W && s[i].y + s[i].h <= PHOTO_H && s[i].w * 3 == s[i].h * 4);
            film_make(film, (k + i) % 3 ? 0 : (k + i) % PHOTO_FILMS);
            photo_put(sheet, &s[i], rgb[(i + k) % 4], film, work);
        }
        photo_deco(sheet, k, four);
        for (int i = 0; i < PHOTO_W * PHOTO_H; i++) assert(sheet[i] & 0x8000);
        for (int y = 0; y < 192; y++) memcpy(all + ((f / 4 * 200 + 4 + y) * 1056 + f % 4 * 264 + 4), sheet + y * 256, 512);
    }
    ppm("frames", all, 1056, 1200);
    for (int f = 0; f < PHOTO_FILMS; f++)
    {
        uint16_t view[192 * 144], small[256 * 192];
        film_make(film, f);
        for (int i = 0; i < 256 * 192; i++) small[i] = rgb[1][i * 3 + 2] >> 3 << 10 | rgb[1][i * 3 + 1] >> 3 << 5 | rgb[1][i * 3] >> 3;
        photo_live(view, small, film, f & 1);
        for (int y = 0; y < 144; y++) memcpy(all + (y * 1056 + f * 200), view + y * 192, 384);
        slot_t s = {f * 0, 0, 256, 192};
        photo_put(sheet, &s, rgb[2], film, work);
        for (int y = 0; y < 192; y++) memcpy(all + ((y + 150) * 1056 + f * 200), sheet + y * 256, 400);
    }
    ppm("films", all, 1056, 344);
    for (int f = 0; f < PHOTO_FRAMES; f++) photo_swatch(all + (f / 3 * 28) * 1056 + f % 3 * 30, 1056, f);
    uint16_t *sw = malloc(90 * 112 * 2);
    for (int y = 0; y < 112; y++) memcpy(sw + y * 90, all + y * 1056, 180);
    ppm("swatches", sw, 90, 112);

    // JPEG: files for ffmpeg, noise, and room that ends.
    uint8_t *file = malloc(400000);
    void *jw = malloc(photo_jpeg_work());
    for (int q = 0; q < 3; q++)
    {
        const int n = photo_jpeg(jw, yuv[q], 640, 480, file, 400000, 75 + q * 10, NULL);
        assert(n > 5000);
        char path[512];
        snprintf(path, sizeof(path), "%s/p%d.jpg", dir, q);
        FILE *o = fopen(path, "wb");
        fwrite(file, 1, n, o);
        fclose(o);
        snprintf(path, sizeof(path), "%s/p%d.yuv", dir, q);
        o = fopen(path, "wb");
        fwrite(yuv[q], 1, 640 * 480 * 2, o);
        fclose(o);
        printf("JPEG quality %d: %d bytes\n", 75 + q * 10, n);
    }
    uint8_t *noise = malloc(640 * 480 * 2);
    for (int i = 0; i < 640 * 480 * 2; i++) noise[i] = rand() & 1 ? 255 : 0;
    for (int room = 0; room < 400000; room += 7919)
    {
        uint8_t *tight = malloc(room ? room : 1);
        const int n = photo_jpeg(jw, noise, 640, 480, tight, room, 95, NULL);
        assert(n <= room);
        const int m = photo_jpeg(jw, yuv[0], 640, 480, tight, room, 85, NULL);
        assert(m <= room);
        free(tight);
    }
    pages(yuv[1], film);
    puts("photo PASS");
    for (int i = 0; i < 4; i++) { free(rgb[i]); free(yuv[i]); }
    free(work); free(film); free(out); free(sheet); free(all); free(sw); free(file); free(jw); free(noise);
}
