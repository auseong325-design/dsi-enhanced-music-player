// The picture on the upper screen while the player starts: white lines draw
// the music box and the name, colour comes in, the version appears. A sound
// goes with it: a chord while the lines grow, two bells when all is there. It runs
// from the VBlank interrupt beside the loading, so it costs no time unless
// the card is faster than the pen.
#ifndef OPENING_H__
#define OPENING_H__

#include <stdbool.h>
#include <stdint.h>

// The sound chip must be on, at its final rate. Takes the layers and the palette of the upper screen. restore() sets them
// up again for the player. The lower screen stays black. sound: the setting.
void opening_begin(const char *version, void (*restore)(void), bool sound);
// From the VBlank interrupt.
void opening_vblank(void);
// Once everything is loaded: waits for the rest of the picture, fades it out
// and restores the screen. work() is called while it waits and returns false
// when it has nothing to do. A button or the stylus ends the wait, and the
// sound with it. Afterwards
// both screens are dark (master brightness) until opening_reveal().
void opening_end(bool (*work)(void), uint32_t (*presses)(void));
// The first picture of the player is on the screens: light them up.
void opening_reveal(void);
// For an error message: the screens at once as the player has them.
void opening_stop(void);

// The picture itself, without hardware (tests/test_opening.c).
#define OPENING_W 256
#define OPENING_H 192
// The two layers, one byte per pixel, 0 = clear.
void opening_paint(uint8_t *lines, uint8_t *art, const char *version);
// Their common palette in a frame; returns the strength of the lines, 0..16.
int opening_palette(int frame, uint16_t colours[256]);
// From this frame on nothing changes any more.
int opening_length(void);

#endif // OPENING_H__
