// The volume of a linked USB speaker session. It has one owner, the PC: the
// keys of the DSi are sent there, and the DSi plays what the PC then sets.
// Pure state, no hardware: run on the host by tests/test_usb_volume.c.
#ifndef MUSIC_USB_VOLUME_H
#define MUSIC_USB_VOLUME_H
#include <stdbool.h>
#include <stdint.h>
#include "remote.h"

#define VOLUME_FULL 32768         // 0 dB
enum {
    VOLUME_STEPS=20,              // the DSi's own steps, 5 % each
    VOLUME_WAIT=18,               // frames until the DSi helps itself: 0.3 s
    VOLUME_LATE=60,               // frames an answer may still come after that
    VOLUME_DEAF=2,                // unanswered tries before the PC is no longer asked
    VOLUME_OPENING=120,           // frames in which the PC can only make it quieter
    VOLUME_RISE=VOLUME_FULL/60      // per frame: silence to full in a second
};

typedef struct {
    int32_t level, heard;       // what the DSi wants to play, and plays now
    int32_t host;               // last volume of the PC, -1 before the first
    int32_t cap;                // the level when the PC opened the device
    bool muted, host_muted, cap_muted, known_mute;
    bool ready, rouse;          // the PC reads keys, may be woken
    int8_t asked, late;         // steps the PC has not answered yet
    uint8_t mutes;              // mute keys the PC has not answered yet
    uint8_t wait, mute_wait, late_wait, opening;
    uint8_t deaf, mute_deaf;    // tries without an answer in a row
    bool fresh;                 // a new configuration, nothing set yet
    bool opened;                // its sound has started before
    uint32_t word;              // last report of the ARM7
} usb_volume_t;

void volume_init(usb_volume_t *l, int32_t level);
// Louder, softer or mute was pressed. Returns the keys to send to the PC,
// or 0 when the DSi did it itself.
unsigned volume_press(usb_volume_t *l, unsigned key);
// A USB_MIXER report of the ARM7.
void volume_report(usb_volume_t *l, uint32_t word);
// The PC's sound is on. Only the first time in a configuration counts.
void volume_open(usb_volume_t *l);
// Once per frame.
void volume_tick(usb_volume_t *l);
uint16_t volume_gain(const usb_volume_t *l);
unsigned volume_percent(const usb_volume_t *l);
int32_t volume_amplitude(int decibel256);
#endif
