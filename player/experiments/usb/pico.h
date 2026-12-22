#ifndef MUSIC_USB_PICO_H
#define MUSIC_USB_PICO_H
#include <stdbool.h>
#include <stdint.h>

#define PICO_CHANNEL FIFO_USER_02
#define USB_CLOCK   0x44535543u
#define USB_REQUEST 0x44535542u
#define USB_CLOSE   0x44535545u
// While the PC listens, the console itself is silent or plays along.
#define USB_QUIET   0x44535551u
#define USB_LOUD    0x4453554cu
// USB_HOST: a host reset the port and is reading descriptors. USB_REPLUG:
// the device left the bus for a moment to make the host start over.
enum { USB_OFF=0, USB_WAIT, USB_READY, USB_STREAM, USB_SLEEP, USB_LOST, USB_IDLE, USB_END,
       USB_HOST, USB_REPLUG };
// Low byte of a USB_LOST report. USB_LOST_FINAL marks the answer to a
// USB_CLOSE: the cartridge did not respond, so Slot-1 must stay closed.
// USB_LOST_SPENT: the firmware was started too often since it got power.
enum { USB_LOST_UNKNOWN=0, USB_LOST_BUSY, USB_LOST_SLOT, USB_LOST_CARD, USB_LOST_SPENT };
#define USB_LOST_FINAL 0x100u
// VBlanks between a detach and the next attach.
#define USB_GAP 45u
#ifdef ARM7
#include "spu_ipc.h"
void pico_usb_init(void);
void pico_usb_vblank(void);
void pico_usb_step(void);
void pico_usb_exit(void);
void pico_usb_clock(const spu_msg_t *message);
unsigned pico_usb_level(void);  // SPU channel volume, 127 outside a session
#else
// Everything USB is reached from the PC panel (X, then Y). Nothing happens
// at launch, and nothing at all without a recognized, powered DSpico.
enum { USB_KIND_NONE, USB_KIND_SEND, USB_KIND_SPEAKER };
enum { USB_STEP_MENU, USB_STEP_LOADING, USB_STEP_STARTING, USB_STEP_LIVE,
       USB_STEP_ENDING, USB_STEP_FAULT, USB_STEP_DEAD };
// Why a row cannot start, or how the last attempt ended.
enum { USB_NOTE_NONE, USB_NOTE_NO_TRACK, USB_NOTE_VIEWER, USB_NOTE_OUTPUT, USB_NOTE_TOO_LARGE,
       USB_NOTE_NO_RAM, USB_NOTE_READ, USB_NOTE_NO_CART, USB_NOTE_IPC, USB_NOTE_CANCELLED,
       USB_NOTE_RELEASED };
enum { USB_LOST_SILENT=USB_LOST_SPENT+1 };      // the ARM7 stopped reporting

typedef struct {
    uint8_t step, kind, row, note, cause, state, replugs, volume;
    bool present, muted, ram, quiet;    // quiet: only the PC plays while it listens
    uint8_t send_note, speaker_note;  // USB_NOTE_NONE: the row can start
    uint16_t packets, errors;
    uint32_t done, size, revision;
    char name[96];
} usb_view_t;

bool pico_usb_present(void);    // a DSpico answers in Slot-1
bool pico_usb_reserved(void);   // Slot-1 belongs to USB: no cartridge files
bool pico_usb_speaker(void);    // PC audio owns the output
bool pico_usb_busy(void);       // a session holds the panel until released
unsigned pico_usb_state(void);
const usb_view_t *pico_usb_view(void);
void pico_usb_open(void);       // the USB page comes on screen
void pico_usb_input(uint32_t down, uint32_t repeat);
uint32_t pico_usb_touch(int x, int y);
void pico_usb_poll(void);       // once per frame
void pico_usb_pump(void);       // PC audio, at the output interrupt rate
void pico_usb_stop(void);       // blocking release before exit
const char *pico_usb_diagnostics(void);
// gate.c
bool usb_gate_close(void);
bool usb_gate_open(void);
#endif
#endif
