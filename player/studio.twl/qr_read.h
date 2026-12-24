// Reads a QR code out of a grey picture: any turn, seen at an angle, light on
// dark, in a mirror; versions 1 to 40 as far as the picture resolves them, and
// all four error levels. The other direction is qr.h.
#ifndef STUDIO_QR_READ_H
#define STUDIO_QR_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { QR_READ_SIDE = 1024, QR_READ_TEXT = 9216 };      // most pixels of a side; most bytes of a text

typedef enum { QR_NOTHING, QR_SEEN, QR_READ, QR_STOPPED } qr_state_t;       // SEEN: there is one, but it cannot be made out

typedef struct {
    int16_t x[4], y[4];         // the corners of the code in the picture, clockwise from its own first corner
    int module;                 // width of a module in 1/16 pixel
    uint8_t version, level;     // level: 0 L, 1 M, 2 Q, 3 H
    uint8_t mask, part, parts;  // of a text in several codes; parts 0 = whole
    bool mirrored, inverted;
    bool binary;                // no text; it is given as hexadecimal numbers
    size_t size;
    const char *text;           // UTF-8 with \n, in the room, until the next call
} qr_code_t;

// Bytes the reader needs for a picture of this size, 0 = too large or too
// small. The room has to be aligned to 8 bytes.
size_t qr_read_room(int w, int h);
// pause (or NULL) is called between pieces of the work, so that the caller can
// refill the sound; when it returns false the search ends with QR_STOPPED.
// The picture is only read.
qr_state_t qr_read(void *room, const uint8_t *grey, int w, int h, qr_code_t *out, bool (*pause)(void));

#endif
