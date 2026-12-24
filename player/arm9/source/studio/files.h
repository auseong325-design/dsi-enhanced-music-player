#ifndef STUDIO_FILES_H
#define STUDIO_FILES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../../../studio.twl/canvas.h"
#include "../../../studio.twl/pack.h"

enum { TEXT_LIMIT = 65000 };
enum { TEXT_UTF8, TEXT_BOM, TEXT_CP949, TEXT_UTF16LE, TEXT_UTF16BE };
typedef struct { uint8_t encoding; bool crlf; } text_form_t;
// UTF-8 with \n, from malloc. NULL if the file is too long (EFBIG) or could
// not be written back exactly as it was.
char *text_read(const char *path, size_t *size, text_form_t *form);
bool text_write(const char *path, const char *text, size_t n, text_form_t *form);
uint32_t next_char(const char **p, const char *end);

enum { TRAIL_ROOM = 256 * 1024 };
// False with errno ENOMEM: the picture is good, the memory is short.
// trail: how it was drawn, in a buffer of TRAIL_ROOM. Without layers only
// trail_bytes tells that there is one.
typedef struct { int w, h, layers, active, paper, mark; uint16_t *px; uint8_t *trail; uint32_t trail_bytes; } drawing_t;
// layers: the drawing as it was, layer after layer; false if there is none.
bool drawing_read(const char *path, drawing_t *p, bool layers);
void drawing_free(drawing_t *p);
bool drawing_write(const char *path, png_page_t *page);
// The same file in memory, after head free bytes; from malloc.
void *drawing_pack(png_page_t *page, size_t head, size_t *n);
bool drawing_unpack(uint8_t *file, size_t n, drawing_t *p, bool layers);    // file is overwritten
// Averages down (or repeats up) to dw x dh. back: colour for clear pixels.
void shrink(const uint16_t *src, int w, int h, uint16_t *dst, int dw, int dh, uint16_t back);

enum { STICKY_W = 96, STICKY_H = 72 };
void sticky_paper(uint16_t *px, int w, int h, int color, int fold);
void sticky_text(uint16_t *px, int w, int h, const char *text);
// One line of text as paint, from malloc; h is 16.
uint16_t *text_pixels(const char *text, int font, uint16_t color, int *w, int *h);
// A drawing of any size on its note, at the size of the note on the play page.
void sticky_small(const uint16_t *big, int w, int h, int color, uint16_t *px);
bool sticky_read(const char *path, int color, uint16_t *px);    // 96 x 72

#define CLEAR_A 0xEF7B    // the check under clear pixels
#define CLEAR_B 0xFBDE
void canvas_view(int s, const canvas_t *c, int vx, int vy, int zoom, int x, int y, int w, int h, uint16_t back);
// The picture at any smaller size: x, y, w, h is all of it on the screen. Only
// the part x0, y0 .. x1, y1 of the canvas is drawn.
void canvas_small(int s, const canvas_t *c, int x, int y, int w, int h, int x0, int y0, int x1, int y1);
#endif
