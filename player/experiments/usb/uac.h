#ifndef MUSIC_UAC_H
#define MUSIC_UAC_H
#include "mirror.h"

typedef union {
    uint32_t words[128];
    int16_t pcm[256];
    uint8_t bytes[512];
} usb_block_t;

typedef struct {
    uint32_t packets, short_packets, rejected;
    uint16_t control_bytes; // of an endpoint 0 reply, still to be confirmed
    uint8_t cfg, alt, address, control, bank, prepared;
    bool suspended, pending, speaker;
    uint32_t early;
    bool buffered;
    // A SETUP that still has newer events queued behind it waits here.
    bool deferred;
    uint8_t waited;
    uint32_t held[2];
    // Finished transfers whose follow-up waits until the queue is empty.
    uint32_t done, iso;
    uint16_t quiet;        // VBlanks without control traffic, unconfigured
    // These survive a bus reset.
    bool inited;           // USB commands were sent: the D+ pull-up may be on
    bool spent;            // refused: the firmware takes no further INIT
    uint8_t beat;          // VBlanks since the cartridge last identified itself
    uint8_t host;          // bus resets since the last attach
    uint8_t replugs;       // automatic detach and attach cycles
    uint16_t detached;     // VBlanks left with the pull-up off
} uac_t;

enum { UAC_STUCK=120, UAC_REPLUGS=3, UAC_DETACH=30, UAC_BEAT=60 };
// Every INIT adds an interrupt handler in the firmware and nothing removes
// it before the RP2040 loses power. There are four places, the reset line of
// the slot has one of them, and a handler too many stops the cartridge. The
// count is kept in the cartridge, in a buffer of an endpoint nobody uses.
enum { UAC_INITS=3, UAC_NOTE=15 };

// False: device->spent, or the cartridge does not answer as it should.
bool uac_start(uac_t *device, bool speaker);
bool uac_event(uac_t *device, bool *more);
bool uac_rearm(uac_t *device, bool *more);
// True while the card IRQ may answer for the main loop: a full ISO packet
// or the status stage of SET_ADDRESS.
bool uac_urgent(const uac_t *device);
// Once per VBlank while no packets move. False on a cartridge fault.
bool uac_watch(uac_t *device);
// The cartridge identifies itself and is off the bus: Slot-1 may go back to
// the file system. Repeats a detach that was not confirmed.
bool uac_probe(void);
void pico_irq_budget(bool enable);
// False when the cartridge did not confirm the detach.
bool uac_stop(uac_t *device);

// Platform calls, supplied by Slot-1 on the ARM7 or by the protocol tests.
// Each nonempty payload is backed by a complete, initialized 512-byte block.
bool pico_control(uint32_t command, uint32_t argument);
bool pico_dequeue(uint32_t *event);
bool pico_identify(uint32_t *id);
bool pico_write(uint32_t command, uint32_t length, const usb_block_t *block);
bool pico_finish(void);
bool pico_read(unsigned ep, unsigned bank, usb_block_t *block);
void pico_receive(const int16_t *pcm);
void pico_render(int16_t *pcm);
void pico_resync(void);

#endif
