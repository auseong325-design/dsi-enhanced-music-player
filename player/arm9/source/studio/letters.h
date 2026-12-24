// Typing with keys alone. In a page with a long text the arrows move the
// caret. A tap on the free shoulder turns the arrows and A to the letters and
// back; a page that was opened with keys starts at the letters, and the stylus
// always gives the arrows back.
#ifndef STUDIO_LETTERS_H
#define STUDIO_LETTERS_H
#include "shell.h"
void letters_pressed(uint32_t down);    // any press: was it the stylus?
void letters_begin(void);
bool letters_input(editor_t *ed, const pad_t *p);   // true: used
#endif
