#ifndef MUSIC_USB_MIRROR_H
#define MUSIC_USB_MIRROR_H
#include <stdint.h>
#include <stdbool.h>

#define USB_FRAMES 48
#define USB_PACKET (USB_FRAMES * 4)
#define USB_RING   8192
#define USB_DELAY  256
#define USB_STEP   64997  // round(33513982 * 65536 / (704 * 48000))

typedef struct {
    uint32_t position;     // Modulo 2^16 source frames, Q16
    int32_t smooth_error;
    uint32_t clips, resets;
    unsigned fade;
    bool locked;
} mirror_t;

void mirror_render(mirror_t *s, const volatile int16_t *left, const volatile int16_t *right,
                   uint16_t head, int16_t *stereo);

#endif
