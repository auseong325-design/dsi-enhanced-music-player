// The sticker photo page: taking (photo_shoot), choosing (photo_pick),
// decorating (photo), and what is laid on with a pen (photo_pen).
#ifndef STUDIO_PHOTO_PAGE_H
#define STUDIO_PHOTO_PAGE_H
#include <stdbool.h>
#include <stdint.h>
#include "shell.h"
#include "files.h"
#include "../../../studio.twl/photo.h"

enum { BOOTH_SHOOT, BOOTH_PICK, BOOTH_DECO, BOOTH_MODES };
enum { SMALL_W = 192, SMALL_H = 144 };

typedef struct {
    int mode;
    bool four, keep;                // 4 pictures or 1; the original goes to the card too
    bool dirty, fixed;              // fixed: opened again, its pictures are one with the frame
    int frame, cuts;
    uint8_t film[4], *cut[4];       // the pictures, PHOTO_BYTES each
    uint8_t shot;                   // a bit for each that the camera took: it is nowhere else
    canvas_t cv;                    // lower layer: frame and pictures; upper layer: what is put on
    void *room, *ring, *work;
    film_t curve;
    uint16_t *small;                // 192 x 144: the view, or the sheet
    uint32_t sheets;                // counts the changes of the sheet
    note_t note;
    char file[NOTE_PATH];
} booth_t;
extern booth_t *b;

typedef struct {
    bool (*open)(void);
    void (*close)(void);
    void (*draw)(bool all);
    void (*event)(int id);
    bool (*input)(const pad_t *p);
    bool (*tick)(void);
} booth_mode_t;
extern const booth_mode_t booth_shoot, booth_pick;

bool booth_go(int mode);            // false: stays where it is
bool booth_cut(void);               // memory for the next picture
void booth_drop(void);              // without the last picture
void booth_compose(void);           // frame, pictures, pieces of the frame
void booth_print(int x0, int y0, int x1, int y1);   // the sheet on the upper screen
void booth_table(void);             // what the print lies on
const char *film_name(int film);
void booth_prefs(void);

// ---- photo_pick
// Any picture of the card into 256 x 192 x 3. keys: a key ends it.
bool photo_load(const char *path, uint8_t *rgb, bool keys);
// The same at any size up to 256 x 192, without the page: for lists.
bool photo_thumb(const char *path, uint16_t *px, int w, int h);
// 1: done, 0: no picture, -1: a key ended it, try again when all is quiet.
int photo_thumb_idle(const char *path, uint16_t *px, int w, int h);

// ---- photo_pen
enum { PENS = 11, PEN_ERASER = PENS, SPARKLES = 12 };
void deco_pen_down(int pen, int size, int x, int y);        // Q4 pixels of the sheet
void deco_pen_move(int x, int y);
void deco_pen_up(void);
void deco_sparkle_down(int kind, int size, int x, int y);
void deco_sparkle_move(int x, int y);
void deco_sparkle_up(void);
// A line of text in a pen's colours, from malloc.
uint16_t *deco_text(const char *text, int pen, int *w, int *h);
// Twice or three times the size with its slopes kept, from malloc.
uint16_t *deco_big(const uint16_t *px, int w, int h, int by);
void deco_pen_cell(int pen, int x, int y);          // samples of 27 x 27, on the lower screen
void deco_sparkle_cell(int kind, int x, int y);
#endif
