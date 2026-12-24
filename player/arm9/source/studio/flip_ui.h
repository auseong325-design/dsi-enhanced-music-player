// Between the files of the flipbook page: the open book, its small pictures,
// and the view of all pages.
#ifndef STUDIO_FLIP_UI_H
#define STUDIO_FLIP_UI_H

#include "shell.h"
#include "../../../studio.twl/flip.h"

enum { VIEW_DRAW, VIEW_PLAY, VIEW_SHEET, VIEW_SHOOT };
enum { K_PEN, K_HALF, K_LIGHT, K_ERASER, K_FILL, K_SELECT, K_COUNT };
enum { TINY_W = 44, TINY_H = 33, THUMBS = 24, STRIP_N = 5, SHOW_W = 136, SHOW_H = 102, SHOW_X = 60, SHOW_Y = 43 };
enum { BAR = 164, TRAY = 137 };
enum { B_PREV = 1, B_NEXT, B_PLAY, B_ADD, B_ONION, B_UNDO, B_REDO, B_MENU, B_HANDLE, B_INK, B_TOOL = 20, B_KIND = 30, B_SIZE = 40,
       B_PASTE = 70, B_WHOLE, B_COPY, B_CUT, B_WIPE, B_PUT, B_SLOW, B_FAST, B_LOOP,
       B_S_COPY = 90, B_S_PASTE, B_S_TWICE, B_S_DROP, B_S_BACK, B_S_ON, B_S_EMPTY, B_S_DRAW,
       B_C_SHOOT = 100, B_C_SIDE, B_C_TIMER, B_C_TRACE, B_C_GRID, B_C_DROP, B_C_PLAY };

typedef struct { uint32_t serial, used; uint8_t look; uint16_t px[TINY_W * TINY_H]; } thumb_t;

// One piece of memory for as long as the page is open.
typedef struct {
    flip_t book;
    flip_bits_t page, shown;            // for reading, and the page on screen while playing
    flip_row_t ghost[2][FLIP_H];
    thumb_t thumb[THUMBS], live;        // live: the open page
    uint32_t clock;
    int budget;                         // small pictures that may still be made in this frame
    bool waiting;                       // some are missing
    int view, kind, layer;
    uint8_t size[K_COUNT];
    bool tray, hidden, handle, one_ink; // one_ink: a colour is still free on this page
    uint32_t edits;                     // counts every change of the open page
    bool below, above;                  // the whole lower or upper picture has to be drawn
    int film, film_from;                // the page on screen while playing, and where it began
    uint32_t film_at;
    int anchor;                         // other end of the chosen pages
    bool range;
    uint8_t work[FLIP_WRITE_WORK] __attribute__((aligned(32)));
} flip_ui_t;
extern flip_ui_t *fu;

static inline flip_t *book(void) { return &fu->book; }
int flip_side(int x, int w);            // the place of a button for this hand
void flip_changed(void);                // the book has to be saved
void flip_turned(void);                 // another page is open
void flip_full(void);                   // says why nothing was added
void flip_view_set(int view);

// flip_look.twl.c
void look_paper(int x0, int y0, int x1, int y1);        // the open page or the film, below
int look_floor(void);                   // where the paper ends
void look_show(const flip_bits_t *p, int look, int x0, int y0, int x1, int y1);     // above, in pixels of the page
void look_strip(void);                  // the neighbours
void look_frame(void);
void look_bar(bool all);
void look_ghosts(void);
void look_cell(int s, int slot, int x, int y, int page, bool on, bool faint);
void look_saving(int done, int all);
void look_opening(void);

// flip_sheet.twl.c
void sheet_open(void);
void sheet_draw(bool all);
void sheet_event(int id);
bool sheet_input(const pad_t *p);
void sheet_menu(void);

// flip_shoot.twl.c: pages taken with the camera, one after the other
bool shoot_open(void);                  // false: no memory
void shoot_close(void);                 // the camera is off; can be called again
void shoot_draw(bool all);
bool shoot_event(int id);               // true: play the film
bool shoot_input(const pad_t *p);
bool shoot_tick(void);
int shoot_more(void);                   // pages that still fit, about

#endif
