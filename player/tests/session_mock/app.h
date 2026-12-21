// Only what the USB session uses from the player. See test_usb_session.c.
#pragma once
#include <stdint.h>
typedef enum { MODE_BROWSER, MODE_PLAYER, MODE_READER, MODE_MOVIE } app_mode_t;
typedef enum { ACT_PLAY_PAUSE, ACT_PREV, ACT_NEXT, ACT_SEEK_REL, ACT_VOLUME } action_t;
void app_do(action_t act, int32_t arg);
app_mode_t app_mode(void);
void app_activity(void);
