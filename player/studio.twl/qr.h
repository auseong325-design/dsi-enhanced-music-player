// QR codes for short texts: bytes (UTF-8), versions 1 to 17, error level L,
// or M where the same size has room for it.
#ifndef STUDIO_QR_H
#define STUDIO_QR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { QR_VERSIONS = 17, QR_SIDE = 17 + 4 * QR_VERSIONS, QR_BYTES = QR_SIDE * QR_SIDE, QR_TEXT = 644 };

// modules: QR_BYTES of room; size x size bytes are used, row by row, 1 = dark.
// The four light modules around the code are not part of it. False: the text
// is empty or longer than QR_TEXT.
bool qr_make(const char *text, size_t n, uint8_t *modules, int *size);

// Called eight times during the work, about every 10 ms for a long text, so
// that the caller can refill the sound. NULL at first.
extern void (*qr_pause)(void);

#endif
