// The volume buttons of the DSi while it is linked to a PC. The power chip
// moves the level of the amplifier by itself. Here a press becomes a key for
// the PC and the level goes back to where it was, so that the slider of the
// PC, the page and the buttons are one volume. With the PC at its maximum the
// buttons go on and make the amplifier louder.
//
// Pure state: run on the host by tests/test_usb_knob.c.
#ifndef MUSIC_USB_KNOB_H
#define MUSIC_USB_KNOB_H
#include <stdbool.h>
#include <stdint.h>

// Registers of the power chip (GBATEK, "DSi I2C Device 4Ah").
enum { KNOB_BLANK=0x03, KNOB_LEVEL=0x40, KNOB_FULL=31 };
enum { KNOB_EVERY=2 };          // VBlanks between two looks

typedef struct {
    bool on;
    bool settling;              // written, not seen yet
    bool moved;                 // the buttons changed the amplifier itself
    uint8_t start, rest;        // before the session, and between two presses
    uint8_t wait, bad;
} knob_t;

// False on everything that is not the power chip of a DSi: a 3DS answers
// for its slider and leaves the blank registers at FFh.
bool knob_open(knob_t *k);
// -1 softer, 1 louder, 0 nothing. top: the PC cannot go any louder.
int knob_look(knob_t *k,bool top);
void knob_close(knob_t *k);

// Supplied by the ARM7 or by the test.
bool knob_read(uint8_t reg,uint8_t *value);
bool knob_write(uint8_t reg,uint8_t value);
#endif
