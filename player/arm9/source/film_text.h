// Subtitles over the picture of a film (subtitle.h). Their pixels are made
// once for each text. Every frame then takes them along on its way to the LCD,
// so that they never flicker.
#ifndef FILM_TEXT_H
#define FILM_TEXT_H
#include "view_stream.h"

enum { FILM_TEXT_ROWS = 35, FILM_TEXT_Y = 192 - FILM_TEXT_ROWS };

void film_text_open(const char *movie_path, void (*pump)(void));
void film_text_close(void);
bool film_text_any(void);               // the film has a subtitle file

void film_text_next(void);              // the next language, off, the first again
void film_text_shift(int ms);
void film_text_label(char *out, int size);

// The text of this moment. True if the rows from FILM_TEXT_Y have to be shown
// again even without a new frame.
bool film_text_at(uint32_t ms);
bool film_text_shown(void);             // there is a text on the picture
// The rows from FILM_TEXT_Y to the end of the screen: picture, borders, text.
void film_text_blit(uint16_t *screen, const view_image_t *picture);
#endif
