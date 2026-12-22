// Persistent settings and resume point, stored as a small text file in the
// root of the storage the file browser opened ("fat:/" or "sd:/").
#ifndef CONFIG_H__
#define CONFIG_H__

#include <stdbool.h>
#include <stdint.h>
#include "mp3_point.h"
#include "preferences.h"

typedef struct {
    int vol_db;             // 0 .. -41 (mute)
    int headroom_step;      // 0 / 1 / 2 = 0 / -1 / -3 dB
    int replaygain;         // 0 / 1 / 2 = off / track / album
    int list_big;
    int top_view;
    int repeat;
    int shuffle;
    int theme;              // Built-in theme: 0 = bright, 1 = dark
    int list_flow;
    int eq_on;
    int eq_preset;
    int block;              // 0 = automatic, then 16/32/64/128 KiB
    int idle;               // 0 = never, 1..4 = 15/30/60/120 seconds
    int economy;            // Reduce display refresh and optional work
    int tone;               // Sound mode, TONE_*
    uint32_t pos_ms;
    uint32_t queue_crc;     // Match resume data to the saved queue
    uint32_t queue_track;
    int8_t eq_custom[10];
    char theme_id[32];
    char path[512];
    mp3_point_t point;
    preferences_t prefs;
} config_t;

// Sets the storage root ("fat:/"...) the file lives in.
void config_set_root(const char *root);
const char *config_root(void);
// Fills *c with defaults, then with what the file holds. False if no file.
bool config_load(config_t *c);
bool config_save(const config_t *c);

#endif // CONFIG_H__
