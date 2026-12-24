// Player interface. ui_gui.c owns the bitmaps and uses ui_text.c for the console.
#ifndef UI_H__
#define UI_H__

#include <stdint.h>

#include "app.h"
#include "readcheck.h"
#include "cardtest.h"

void ui_init(void);
void ui_cancel_touch(void);
bool ui_pick_theme(int i);
// Forgets everything on screen and repaints on the next ui_draw().
void ui_repaint(void);
void ui_wall_changed(void);             // the picture behind the upper screen (studio/wall.h)
void ui_draw(const app_model_t *m);
// Once per turn of the main loop, after the drawing: covers are read here, a
// few milliseconds at a time, while nothing is touched or moves. True when
// there is something new to draw.
bool ui_rest(const app_model_t *m);
void ui_view_wait(unsigned step, bool cancel);
// The same for a long seek in a song. The next ui_draw() removes it.
void ui_seek_wait(void);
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
void ui_card_progress(const char *card, unsigned percent);
void ui_card_result(const char *card, const card_report_t *report);
__attribute__((noreturn)) void ui_fatal(const char *msg);

#endif // UI_H__
