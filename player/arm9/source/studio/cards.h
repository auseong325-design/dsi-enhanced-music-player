// One thing from the drawer, shown on the upper screen of the first page
// and of the list: a photo print, a sticky note or a sheet of paper on the
// left, date and song on the right.
#ifndef STUDIO_CARDS_H
#define STUDIO_CARDS_H
#include <stdbool.h>
#include "../../../studio.twl/notes.h"

// What it says is there at once, and so is a picture that was seen before. A
// new one is an empty print until card_tick() has made it: the page is shown
// first. False: the file cannot be read.
bool card_show(int index);
bool card_waits(void);              // still an empty print
bool card_tick(void);               // makes the picture, turns a flipbook's pages; true = draw
void card_clear(void);
void card_free(void);
int card_index(void);               // -1 = none
bool card_making(void);             // a drawing whose making can be seen
const note_t *card_note(void);
// key: the button that does what is written beside the song or the book.
void card_draw(const char *caption, char key, bool all);
// Plays the song a note remembers, or opens the page, picture or list it is
// stuck to.
void note_follow(const note_t *n);
const char *kind_name(int kind);
int kind_icon(int kind);
int kind_page(int kind);
// "12월 23일 (수)" and "2025년 12월 23일"
void date_text(uint32_t minutes, bool year, char *out, size_t size);
// The first line of a text note, or the song of anything else.
bool note_label(const note_rec_t *r, char *out, size_t size);
void open_note(int index);
#endif
