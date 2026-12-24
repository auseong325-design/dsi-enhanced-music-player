// Rows on the lower screen that behave like the player's own lists: a tap
// selects, a tap on the selected row opens, a drag scrolls.
#ifndef STUDIO_LIST_H
#define STUDIO_LIST_H
#include <stdbool.h>
#include "shell.h"
#include "icons.h"

typedef struct {
    int y, rows, count, cursor, top, bottom_part;
    // Draws one row; the background is done. Text may use x .. x + w.
    void (*row)(int i, int x, int y, int w, bool on);
    // Changes when the row looks different.
    uint32_t (*key)(int i);
    bool touch, drag;
    int y0, top0;
    uint32_t drawn[10];
    int thumb;
} list_t;
enum { LIST_ROW = 20 };
void list_draw(list_t *l, bool all, const char *empty);
// -1 = nothing, -2 = the cursor moved, else the row to open.
int list_input(list_t *l, const pad_t *p);
void list_at(list_t *l, int cursor);
#endif
