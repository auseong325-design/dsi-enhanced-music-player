// What the linked speaker adds to the plain one: media keys to the PC, and
// the volume the PC sets. Shared by the ARM9, the ARM7 and the descriptors.
#ifndef MUSIC_USB_REMOTE_H
#define MUSIC_USB_REMOTE_H

// Bits of the one-byte report, in the order of the report descriptor.
enum { USB_KEY_NEXT=1, USB_KEY_PREV=2, USB_KEY_PLAY=4, USB_KEY_LOUDER=8, USB_KEY_SOFTER=16,
       USB_KEY_MUTE=32, USB_KEYS=63 };

// The Feature Unit counts in 1/256 dB. The first value a host reads is what
// a session starts with: a quarter of full scale.
enum { USB_DB_MIN=-60*256, USB_DB_MAX=0, USB_DB_STEP=16, USB_DB_START=-3082 };

// FIFO words of the ARM9. The pointer tag of the linked speaker is
// USB_LINKED in input.h.
#define USB_PRESS     0x4b000000u       // plus the keys of one press
#define USB_WAKE      0x57000000u       // resume a sleeping PC
#define USB_TOP       0x5a000000u       // plus 1 while the PC is at its maximum

// ARM7 report about the volume buttons: they are in use, and one was pressed.
#define USB_KNOB_LOUDER  1u
#define USB_KNOB_SOFTER  2u

// ARM7 report with this state (see pico.h): the low half is the volume.
#define USB_MIXER_MUTE   0x00010000u
#define USB_MIXER_SET    0x00020000u    // the PC has set the volume
#define USB_MIXER_MUTED  0x00040000u    // the PC has set the mute control
#define USB_MIXER_READY  0x00080000u    // the PC reads the keys
#define USB_MIXER_ROUSE  0x00100000u    // the PC lets this device wake it
// Counters: configurations, and how often either control was set.
#define USB_MIXER_LIFE(w)   ((w)>>21&7)
#define USB_MIXER_LEVELS(w) ((w)>>24&3)
#define USB_MIXER_MUTES(w)  ((w)>>26&3)
#endif
