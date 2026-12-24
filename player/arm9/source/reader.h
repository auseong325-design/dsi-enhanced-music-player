#ifndef MUSIC_READER_H
#define MUSIC_READER_H

#include "gallery.h"

enum { READER_HEIGHT=324, READER_ROWS=21, READER_MAX_ROWS=30, READER_ITEMS=9 };
enum {
    READ_PREV, READ_NEXT, READ_ZOOM, READ_STYLE, READ_UP, READ_DOWN, READ_LEFT, READ_RIGHT,
    READ_SHEET_BACK, READ_SHEET_NEXT, READ_MENU, READ_DUAL, READ_PLAY, READ_CANCEL,
    READ_GOTO=0x100, READ_CHOOSE=0x200, READ_DRAG=0x40000
};
enum { READING, READ_TOOLS, READ_CONTENTS, READ_MARKS };
enum { TOOL_LAYOUT, TOOL_PAPER, TOOL_SPACING, TOOL_INDEX, TOOL_MARK, TOOL_MARKS, TOOL_NOTE, TOOL_SEEK, TOOL_TIMER };

// One line of a page. The text starts "indent" pixels right of the usual
// edge. A table row has "cells" texts instead: number i starts at text+at[i]
// and is drawn x[i] pixels right of the usual edge.
enum { READ_CELLS=8 };
typedef struct {
    char text[256];
    bool heading, quote;
    bool code;              // program text: give it a tinted ground
    bool rule;              // horizontal line, no text
    bool head;              // heading of a table, or first line of a record
    uint8_t indent, cells;
    uint8_t x[READ_CELLS], at[READ_CELLS];
} read_line_t;

typedef struct {
    uint32_t kind, page, total, percent, sheet, sheets;
    unsigned zoom;
    bool plain, dark, error;
    unsigned x, y, width, height;
    gallery_t gallery;
    view_image_t image;
    read_line_t rows[READER_MAX_ROWS];
    unsigned turn, lines, split, step, menu, cursor, choices, seek, interval;
    bool wide, sepia, anchored, marked, book, save_failed;
    uint32_t serial;
} reader_t;

const reader_t *reader_state(void);
const char *reader_open(const char *path, int kind, void (*pump)(void));
void reader_move(int action);
void reader_photo_position(unsigned pos, unsigned count, bool dual);
bool reader_tick(unsigned elapsed_ms);
void reader_label(unsigned item, char *dst, size_t cap);
void reader_checkpoint(bool force);
// The page as a stretch of the book that stays the same with another font or
// direction, and the way back to it. False: nothing is shown.
bool reader_place(uint32_t *from, uint32_t *to);
void reader_go(uint32_t place);
void reader_close(void);
#endif
