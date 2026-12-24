// Only what the USB session uses from the player. See test_usb_session.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef enum { MODE_BROWSER, MODE_PLAYER, MODE_READER, MODE_MOVIE, MODE_STUDIO } app_mode_t;
typedef enum { ACT_PLAY_PAUSE, ACT_PREV, ACT_NEXT, ACT_SEEK_REL, ACT_VOLUME, ACT_WAKE } action_t;
void app_do(action_t act, int32_t arg);
app_mode_t app_mode(void);
void app_activity(void);
enum { USB_PREF_SPEAKER = 1, USB_PREF_PLAIN = 2, USB_PREF_KEYS = 4, USB_PREF_QUICK = 8 };
#define USB_TONE(sound) ((sound) >> 4)
const int8_t *app_usb_sound(uint8_t *choice);
unsigned app_usb_memory(void);
void app_usb_remember(unsigned bits);
bool app_rest(void);
bool app_screens_visible(void);
