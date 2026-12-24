#ifndef MUSIC_EBOOK_H
#define MUSIC_EBOOK_H

#include "picture.h"

// Synchronous, one open book and one live chapter. No archive is unpacked
// to the card. On success the reader owns the chapter text or picture.
typedef struct ebook ebook_t;
// Double-byte characters for the parsers. The Japanese tables are missing
// where the music formats are not linked.
typedef struct {
    const uint16_t *korean;
    const uint8_t *rows;
    const uint16_t *japanese;
} codepage_t;
const codepage_t *ebook_codepage(void);
ebook_t *ebook_open(view_stream_t *s, const char *path, bool comic);
// What to tell about the last ebook_open() that failed, or the last chapter
typedef enum {
    EBOOK_FINE, EBOOK_PASSWORD, EBOOK_LOCKED, EBOOK_OLD, EBOOK_PREVIEW, EBOOK_CUT, EBOOK_EMPTY
} ebook_state_t;
ebook_state_t ebook_state(void);
unsigned ebook_count(const ebook_t *book);
const char *ebook_label(const ebook_t *book, unsigned chapter);
bool ebook_chapter(ebook_t *book, unsigned chapter, char **text, uint32_t *n, picture_t *image);
void ebook_close(ebook_t *book);
#endif
