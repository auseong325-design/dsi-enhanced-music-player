#ifndef MUSIC_DIAGNOSTICS_H
#define MUSIC_DIAGNOSTICS_H
#include "player.h"

enum { LOG_WINDOWS = 180 };
typedef struct {
    uint32_t span, stack, decode, resample, irq, draw;
    int volume, view;
    bool visible, economy;
} diagnostic_window_t;

// Fixed, volatile history of active windows. No card I/O until an explicit save.
void diagnostics_sample(const now_playing_t *np, const diagnostic_window_t *window);
unsigned diagnostics_count(void);
bool diagnostics_save(char *name, size_t capacity);
bool diagnostics_save_read(const char *source, const char *report, char *name, size_t capacity);
#endif
