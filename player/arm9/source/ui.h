// Player interface. ui_gui.c owns the bitmaps and uses ui_text.c for the console.
#ifndef UI_H__
#define UI_H__

#include <stdint.h>

#include "app.h"
#include "readcheck.h"

void ui_init(void);
void ui_cancel_touch(void);
bool ui_pick_theme(int i);
// Boot progress text (before the main loop).
void ui_boot(const char *text);
// Forgets everything on screen and repaints on the next ui_draw().
void ui_repaint(void);
void ui_draw(const app_model_t *m);
void ui_view_wait(unsigned step, bool cancel);
// Load the player theme before the first frame.
void ui_startup(const app_model_t *m);
// Touch input on the current screen -> action (at most one per frame).
app_action_t ui_touch(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up);
// True while the UI animates (e.g. seek bar drag): redraw every frame.
bool ui_busy(void);
// Entries per page, for the paging keys.
int ui_list_page(void);
// Both file and built-in themes support EQ.
bool ui_eq_available(void);
void ui_read_progress(const char *name, int pass, uint32_t done, uint32_t total);
void ui_read_result(const char *name, const read_report_t *report);
__attribute__((noreturn)) void ui_fatal(const char *msg);

#endif // UI_H__
