// What the drawer asks while the console is the speaker of a PC
// (experiments/usb). Without USB in the build: nothing of it ever holds.
#ifndef MUSIC_PC_SOUND_H
#define MUSIC_PC_SOUND_H
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#else
#include <stdbool.h>
#include <stddef.h>
#include "app.h"
#include "../../studio.twl/notes.h"
static inline bool pico_usb_speaker(void) { return false; }
static inline bool pico_usb_shut(void) { return false; }
static inline const char *pico_usb_closed(int page) { (void)page; return NULL; }
static inline void pico_usb_pump(void) {}
static inline bool pico_usb_hush(void) { return false; }
static inline void pico_usb_go_on(void) {}
static inline uint32_t pico_usb_tag(const app_model_t *m) { (void)m; return 0; }
static inline void app_say(const char *s) { (void)s; }
static inline bool pc_desk_do(int act, int32_t arg) { (void)act; (void)arg; return false; }
static inline void *pico_usb_file(const char *path, size_t *n) { (void)path; *n = 0; return NULL; }
static inline bool pico_usb_small(const char *path, uint16_t *px) { (void)path; (void)px; return false; }
static inline bool pico_usb_write(note_t *n, const char *end, const void *data, size_t size) { (void)n; (void)end; (void)data; (void)size; return false; }
static inline unsigned pico_usb_waiting(unsigned *put) { if (put) *put = 0; return 0; }
#endif
#endif
