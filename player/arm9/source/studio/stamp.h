// Stamps: the 24 that are built in and the pictures in Drawer/Stickers.
#ifndef STUDIO_STAMP_H
#define STUDIO_STAMP_H
#include <stdbool.h>
#include <stdint.h>

enum { STAMP_SIZE = 64, STAMPS_OWN = 256 };
typedef struct { int w, h; const uint16_t *px; } stamp_t;   // bit 15 = paint

bool stamps_open(void);             // reads the folder; can be called again
void stamps_free(void);
int stamps_count(void);
int stamps_at(int place);           // place in the box, own ones first: the stamp's number
bool stamps_own(int stamp);
// Valid until some others are read. load: also from the card.
bool stamps_get(int stamp, stamp_t *out, bool load);
const char *stamps_path(int stamp); // of an own one
bool stamps_save(const uint16_t *px, int w, int h, const char *path);   // path NULL: a new one
// Takes a photo and cuts a stamp out of it (stamp_cut.twl.c), from the page of
// stamps, which gets stamp_made() when there is a new one.
void stamp_photo(void);
void stamp_made(void);

// A box of stamps on the lower screen. True while some pictures are still
// to be read: draw again.
typedef struct { int x, y, cols, rows, cell, page, chosen; } stamp_box_t;
bool stamp_box_draw(stamp_box_t *b, int id);    // ids id .. id + cols * rows - 1
int stamp_box_pages(const stamp_box_t *b);
bool stamp_box_event(stamp_box_t *b, int k);    // k = id of the cell - id
#endif
