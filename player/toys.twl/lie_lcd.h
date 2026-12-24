// The screen of the lying telephone: 110 x 146 dots upright, 195 x 146 lying,
// in rows of 256, drawn by the skin of player/pocket through five functions.
#ifndef TOY_LIE_LCD_H
#define TOY_LIE_LCD_H

#include "toy.h"
#include "../pocket/core/pocket.h"
#include "../pocket/skin/small.h"

enum { LIE_ROW = 256, LIE_SMALL = 64 };
bool lie_lcd_open(const uint8_t *art);      // gen/art.bin; false: no memory, the telephone works with a dark screen
void lie_lcd_close(void);
bool lie_lcd_draw(const pocket_t *p, bool lying, int beat, bool all);     // true: a long title is on its way round
void lie_lcd_shrink(bool lying);            // a third as large, for the glass of the model
bool lie_lcd_live(void);                    // into the picture of that glass, in the pause of the display; false: not now
extern const uint16_t *lie_pix;             // NULL without memory
extern unsigned lie_count;                  // another number for another picture

#endif
