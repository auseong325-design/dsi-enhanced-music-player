#ifndef MUSIC_USB_PICO_H
#define MUSIC_USB_PICO_H
#include <stdbool.h>
#include <stdint.h>

#define PICO_CHANNEL FIFO_USER_02
#define USB_CLOCK   0x44535543u
#define USB_REQUEST 0x44535542u
#define USB_CLOSE   0x44535545u
enum { USB_OFF=0, USB_WAIT, USB_READY, USB_STREAM, USB_SLEEP, USB_LOST, USB_IDLE, USB_END };
#ifdef ARM7
#include "spu_ipc.h"
void pico_usb_init(void);
void pico_usb_vblank(void);
void pico_usb_step(void);
void pico_usb_exit(void);
void pico_usb_clock(const spu_msg_t *message);
#else
void pico_usb_choose(void);
void pico_usb_start(void);
void pico_usb_connect(void);
void pico_usb_poll(void);
void pico_usb_stop(void);
bool pico_usb_reserved(void);
bool pico_usb_speaker(void);
unsigned pico_usb_state(void);
void pico_speaker_run(void);
bool pico_usb_pick(void);
bool pico_cache_pick(void);
void pico_cache_run(void);
const char *pico_usb_diagnostics(void);
#endif
#endif
