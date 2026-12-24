#ifndef MUSIC_UAC_H
#define MUSIC_UAC_H
#include "mirror.h"
#include "remote.h"
#include "mail.h"

typedef union {
    uint32_t words[128];
    int16_t pcm[256];
    uint8_t bytes[512];
} usb_block_t;

enum { UAC_EARLY=8 };
typedef struct {
    uint32_t packets, short_packets, rejected;
    uint16_t control_bytes; // of an endpoint 0 reply, still to be confirmed
    uint8_t cfg, alt, address, control, bank, prepared;
    bool suspended, pending, speaker;
    uint32_t early[UAC_EARLY];     // words the card IRQ took and the main loop has to handle
    uint8_t buffered;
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
    // The linked speaker only: a remote control and the volume of the PC.
    bool link;
    bool opened, remote;   // the audio and the key endpoint are open
    bool wakeable;         // the host lets this device wake it
    uint8_t waking;        // 1: woke it, 2: waits for the bus to run
    uint8_t called;        // VBlanks until it may be woken once more
    bool halted;           // the host stopped the key endpoint
    uint16_t expected, received;    // of a data stage from the host
    uint8_t press[8], first, count; // presses still to be sent
    uint8_t staged;        // the next one, already in the cartridge
    bool blank;            // the empty report is in the cartridge
    uint8_t sending;       // keys of the report under way
    bool sent;             // a report is under way
    bool down;             // the host may believe a key is held
    int16_t volume;        // 1/256 dB
    bool mute, volume_set, mute_set;
    uint8_t levels, mutes, life;
    // The one that also takes messages from the PC application.
    bool app;
    uint8_t letter;        // a message to it: 1 waits, 2 is in the cartridge
    bool telling;          // the report under way is that message
    uint8_t say[MAIL_OUT], said[MAIL_OUT];
} uac_t;

// What a session shows the host. The first two are complete devices of their
// own and know nothing of the third. UAC_APP is UAC_LINK with the messages of
// the PC application.
enum { UAC_SEND, UAC_SPEAKER, UAC_LINK, UAC_APP };

enum { UAC_STUCK=120, UAC_REPLUGS=3, UAC_DETACH=30, UAC_BEAT=60, UAC_CALL=60 };
// Every INIT adds an interrupt handler in the firmware and nothing removes
// it before the RP2040 loses power. There are four places, the reset line of
// the slot has one of them, and a handler too many stops the cartridge. The
// count is kept in the cartridge, in a buffer of an endpoint nobody uses.
enum { UAC_INITS=3, UAC_NOTE=15 };

// False: device->spent, or the cartridge does not answer as it should.
bool uac_start(uac_t *device, unsigned kind);
bool uac_event(uac_t *device, bool *more);
bool uac_rearm(uac_t *device, bool *more);
// True while the card IRQ may answer for the main loop: a full ISO packet
// or the status stage of SET_ADDRESS.
bool uac_urgent(const uac_t *device);
// Once per VBlank while no packets move. False on a cartridge fault.
bool uac_watch(uac_t *device);
// Media keys of the linked speaker. Every press is sent as two reports, the
// second one empty, and only while a host reads them: never kept for later.
void uac_press(uac_t *device, unsigned keys);
// One message of MAIL_OUT bytes to the application, on the same endpoint. False
// while another one waits, or without a host that reads: try again later.
bool uac_say(uac_t *device, const uint8_t *letter);
// Something can go out now. Then call uac_load and uac_event, in this order
// and with the card IRQ kept out.
bool uac_eager(const uac_t *device);
bool uac_load(uac_t *device);
// No more presses. True while a release still has to reach the host.
bool uac_settle(uac_t *device);
// Resume a suspended host, if it asked for that. False on a cartridge fault.
// Call it with an empty event queue: the host may have resumed by itself.
bool uac_wake(uac_t *device);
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
void pico_mail(const uint8_t *report);      // MAIL_IN bytes from the PC application

#endif
