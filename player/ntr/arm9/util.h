// Small pure helpers of the DS player core: no libnds, no storage, no
// allocation. Built into the ROM and into the host tests unchanged.
#ifndef NTR_UTIL_H__
#define NTR_UTIL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "song_name.h"

// Copies at most 'n' bytes of 'src' (or up to its NUL) into 'dst' ('size'
// bytes including the terminator) as well-formed UTF-8. The copy never ends
// inside a character; a byte that is not part of a valid sequence becomes
// '?'. Returns the length written, without the terminator.
size_t utf8_copy(char *dst, size_t size, const char *src, size_t n);

// List position for a touch on the scroll strip at bottom-screen row 'y':
// the thumb (as the skin draws it) is centred under the finger, so the
// first and last pages are reached a few pixels before the ends of the
// strip. 'total' is the number of rows in the list. Returns 0..total-UI_ROWS.
int scroll_top_at(int y, int total);

// True if 'rel' is a usable path below the card root: components separated
// by '/', none empty, "." or "..", and no character that a FAT long name
// cannot hold. Dots inside a name ("01 A..B.mp3") are fine, and so is the
// number of a song in its file at the end ("Game.nsf*3").
bool fav_path_ok(const char *rel);
// The same test for the 'n' bytes at 'rel', which need no terminator.
bool path_ok(const char *rel, size_t n);

// True if the 'n' bytes at 's' are well-formed UTF-8 by the strict rules of
// utf8_copy(): nothing in them would be replaced.
bool utf8_ok(const char *s, size_t n);

#endif // NTR_UTIL_H__
