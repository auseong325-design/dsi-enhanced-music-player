// Line editing for the stylus keyboard: UTF-8 caret, two-set Hangul
// composition and jamo-aware deletion. Fixed buffers, no allocation.
#ifndef MUSIC_TYPING_H
#define MUSIC_TYPING_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *text;      // NUL terminated UTF-8, cap bytes including the NUL
    size_t cap;
    int caret;       // byte offset, always on a character boundary
    bool composing;  // the character just before the caret is still open
} type_edit_t;

// Insert a key's text. A single compatibility jamo (ㄱ..ㅣ) is composed with
// the open syllable; anything else closes it first. False leaves e unchanged.
bool type_put(type_edit_t *e, const char *s);
// Remove one jamo from the open syllable, otherwise one whole character.
bool type_erase(type_edit_t *e);
void type_commit(type_edit_t *e);
// Close the syllable and move one character left (dir < 0) or right.
bool type_step(type_edit_t *e, int dir);
// Close the syllable and place the caret at a character boundary <= at.
void type_seek(type_edit_t *e, int at);

#endif
