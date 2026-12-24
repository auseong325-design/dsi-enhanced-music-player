// Sticker photos: frames, films, and pictures made small. Pure calculation;
// memory comes from the caller. Pictures are kept as 256 x 192 with 8 bits a
// colour, the sheet is BGR555 with bit 15 set.
#ifndef STUDIO_PHOTO_H
#define STUDIO_PHOTO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PHOTO_W = 256, PHOTO_H = 192, PHOTO_BYTES = PHOTO_W * PHOTO_H * 3, PHOTO_FRAMES = 12 };
enum { FILM_NONE, FILM_GRAY, FILM_SEPIA, FILM_BLUE, FILM_FADED, PHOTO_FILMS };

typedef struct { int16_t x, y, w, h; } slot_t;
// Three sums of 0..1023 in a word, then a curve for each colour.
typedef struct { uint32_t r[256], g[256], b[256]; uint8_t curve[3][1024]; } film_t;
void film_make(film_t *f, int film);

// Where the pictures go: 4 or 1.
int photo_slots(int frame, bool four, slot_t out[4]);
const char *photo_frame_name(int frame, bool english);
// The frame without its pictures; empty places are grey.
void photo_frame(uint16_t *sheet, int frame, bool four);
void photo_deco(uint16_t *sheet, int frame, bool four);     // what lies over the pictures
// A 27 x 25 sample for choosing.
void photo_swatch(uint16_t *px, int stride, int frame);
// One picture into its place.
#define SMALL_WORK(w) ((w) * 3 * 9)
enum { PHOTO_WORK = SMALL_WORK(256) + 2048 * 3 };           // bytes of memory for the next three, 4-byte aligned
void photo_put(uint16_t *sheet, const slot_t *s, const uint8_t *rgb, const film_t *f, void *work);

// To 256 x 192: averages, cut to 4:3 around the middle. pump may be NULL.
void photo_from_yuv(uint8_t *rgb, const uint8_t *yuv, int w, int h, void *work, void (*pump)(void));
// w and h <= 2048. turn: quarter turns to the right; mirror as the picture viewer does it.
void photo_from_pixels(uint8_t *rgb, const uint16_t *px, int w, int h, int turn, bool mirror, void *work, void (*pump)(void));
// Straight to its place, w x h and at most 256 wide, from 8 bits a colour that
// are at least as large when turned: averages, cut around the middle, dithered
// like the prints. sw and sh <= 2048; the work is PHOTO_WORK bytes.
void photo_fit(uint16_t *out, int w, int h, const uint8_t *rgb, int sw, int sh, int turn, bool mirror, const film_t *f, void *work, void (*pump)(void));
// The largest part around the middle of sw x sh that has the shape of w x h.
void photo_shape(int sw, int sh, int w, int h, slot_t *s);
// That part of a Y U Y V picture sw wide at w x h (up to 640 wide), dithered
// like the prints. The place and the width of the part are even.
enum { PHOTO_CUT_W = 640, PHOTO_CUT_WORK = SMALL_WORK(PHOTO_CUT_W) + PHOTO_CUT_W * 3 + 256 };
void photo_cut(uint16_t *out, int w, int h, const uint8_t *yuv, int sw, const slot_t *from, const film_t *f, void *work, void (*pump)(void));
// The same some rows of the source at a time; true when it is done. The work
// belongs to it until then.
void photo_cut_open(void *work, uint16_t *out, int w, int h, const uint8_t *yuv, int sw, const slot_t *from, const film_t *f);
bool photo_cut_rows(void *work, int rows);
void photo_to_yuv(uint8_t *yuv, const uint16_t *px, int n); // n pixels, even
void photo_film(uint8_t *yuv, int w, int h, const film_t *f, void (*pump)(void));   // the whole picture through a film
// The camera's view at 3/4: 256 x 192 to 192 x 144.
void photo_live(uint16_t *out, const uint16_t *in, const film_t *f, bool mirror);
void photo_small(uint16_t *out, const uint8_t *rgb, const film_t *f);       // the same of a finished picture

// The view in one ink, for the flipbook: bit 0 of a word is the left one of 32
// pixels, set = dark. range: the darkest and the brightest of a view, kept
// for a whole film so that it does not flicker.
enum { PHOTO_DOTS_WORK = 3 * 256 };
void photo_range(const uint16_t *view, uint8_t range[2]);
void photo_dots(uint32_t (*rows)[8], const uint16_t *view, const uint8_t range[2], void *work);

// A sticker cut out of a photo (photo_cutout.c). The line: n points in
// sixteenths of a pixel, closed by itself; mask is w * h bytes, 1 = inside.
void photo_outline(uint8_t *mask, int w, int h, const int16_t (*p)[2], int n);
// px: w << up x h << up pixels. The sticker with its white border, at most size
// x size (which out must hold), clear around it. False: too small a piece.
bool photo_sticker(uint16_t *out, int size, int *ow, int *oh, const uint16_t *px, const uint8_t *mask, int w, int h, int up, void (*pump)(void));

// A JPEG of 640 x 480 Y U Y V, for keeping the picture as it was taken.
// Returns its size, 0 if room is too small. (photo_jpeg.c)
typedef struct jpeg jpeg_t;
size_t photo_jpeg_work(void);
int photo_jpeg(void *work, const uint8_t *yuv, int w, int h, uint8_t *out, int room, int quality, void (*pump)(void));
#endif
