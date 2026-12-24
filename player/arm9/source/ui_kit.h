// The theme and the widgets of the player's screens for pages that live in
// files of their own (arm9/source/studio).
#ifndef UI_KIT_H
#define UI_KIT_H

#include <stdbool.h>
#include <stdint.h>
#include "app.h"
#include "gfx.h"
#include "utext.h"

typedef struct {
    // Flat drawing (built-in themes)
    uint16_t bg, panel, accent, accent_light, accent_dark, text, sub, line, button, on_accent;
    // Text on the various surfaces; shadow 0 = none
    uint16_t bar_text, btn_text, btn_on_text, tab_text, tab_on_text, sel_text, scroll, shadow, lock_text;
} theme_t;

const theme_t *kit_theme(void);
bool kit_skinned(void);
void kit_text(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, bool shadow);
// The theme's button image at any size: its corners stay, its middle row and
// column repeat. on: selected.
void kit_box(int s, const char *base, int x, int y, int w, int h, bool on);
void kit_button(int s, int x, int y, int w, int h, bool on, const char *label);
// The status bar with clock, song number and battery.
void kit_status(const app_model_t *m);
// The background picture of a screen by its name in the theme. True if it changed.
bool kit_chrome(int s, const char *name);
// The 13 x 11 emblem of the theme.
void kit_stamp(int s, int x, int y, uint16_t c);
void kit_triangle(int s, int x, int y, int w, int h, int dir, uint16_t c);
// Black or white, whichever reads on this colour.
uint16_t kit_ink(uint16_t face);
// Keyboard: one key of the 45 (keycaps.h), or an empty cap of any size.
void kit_key(int id, int page, bool shifted, int focus, const char *enter);
uint16_t kit_cap(int id, int x, int y, int w, int h, bool mark, bool control);

#endif
