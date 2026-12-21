#ifndef MUSIC_EBOOK_H
#define MUSIC_EBOOK_H

#include "picture.h"

// Synchronous, one open book and one live chapter. No archive is unpacked
// to the card. On success the reader owns the chapter text or picture.
typedef struct ebook ebook_t;
ebook_t *ebook_open(view_stream_t *s, const char *path, bool comic);
unsigned ebook_count(const ebook_t *book);
const char *ebook_label(const ebook_t *book, unsigned chapter);
bool ebook_chapter(ebook_t *book, unsigned chapter, char **text, uint32_t *n, picture_t *image);
void ebook_close(ebook_t *book);
#endif
