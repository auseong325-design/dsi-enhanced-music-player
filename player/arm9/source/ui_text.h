// Text UI (8x8 console + 12 px Unicode lines). The graphical UI (ui_gui.c)
// uses it for boot/error text and the detailed diagnostics view
// of the top screen.
#ifndef UI_TEXT_H__
#define UI_TEXT_H__

#include <stdbool.h>
#include <stdint.h>

#include "app.h"

void uit_init(void);
void uit_boot(const char *text);
void uit_repaint(void);
__attribute__((noreturn)) void uit_fatal(const char *msg);
bool uit_busy(void);
int uit_list_page(void);
void uit_draw(const app_model_t *m);
app_action_t uit_touch(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up);

// Diagnostics view of the top screen (console text).
void uit_draw_top(const app_model_t *m);
// Clears a screen's console and bitmap (0 = top, 1 = bottom).
void uit_clear(int screen);

#endif // UI_TEXT_H__
