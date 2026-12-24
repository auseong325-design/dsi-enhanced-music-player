// What the tools of the desk share (desk*.twl.c).
#ifndef STUDIO_DESK_TOOLS_H
#define STUDIO_DESK_TOOLS_H
#include "shell.h"
#include "icons.h"
#include "desk.h"
#include "desk_core.h"

typedef struct {
    void (*enter)(void);            // the tool came on screen
    void (*draw)(bool all);
    void (*event)(int id);
    bool (*input)(const pad_t *p);
    bool (*tick)(void);             // true = redraw
} tool_t;
enum { TOOL_DAYS, TOOL_TIMER, TOOL_WATCH, TOOL_CALC, TOOL_ALARM, TOOLS };
extern const tool_t tool_days, tool_timer, tool_watch, tool_calc, tool_alarm;
void tool_go(int tool);
enum { TOOL_BUTTON = 200 };         // ids of the row at the bottom, and of the buttons that ring() draws
// Slots of part(): the page has 40..45, a tool 0..39.

// ---- Drawing (desk_draw.twl.c)
extern const sprite_t desk_icons[TOOLS], desk_bell, desk_check, desk_rub, desk_pencil;
void desk_head(const char *left, const char *right);    // instead of heading()
const uint16_t *desk_day_inks(void);        // Sunday and Saturday on T->panel
void desk_window(int x, int y, int w, int h);           // the glass of the display
uint16_t desk_ghost(void);                  // segments that are off
// Digits of seven segments, "0123456789-E:. " and space. w: of one digit.
typedef struct { uint8_t w, h, t, gap; } seg_t;     // t: thickness
int seg_width(const seg_t *f, const char *t);
void seg_text(int s, const seg_t *f, int x, int y, const char *t, uint16_t ink, uint16_t ghost);
// The same, but only digits that changed since the last call. was: 12 bytes.
void seg_update(const seg_t *f, int x, int y, const char *t, uint16_t ink, char was[12], bool all);
// A sticky note, 70 x 48, with a pin. big: the lower line, or NULL.
void desk_note(int x, int y, int color, const char *text, const char *big);

// ---- Clock and bell (desk_time.twl.c)
uint64_t desk_ms(void);                     // never goes back, runs with the drawer closed
bool desk_beat(void);                       // timers and alarm; true = something rang or stopped
bool desk_ringing(void);
void ring_draw(bool all);
void ring_event(int id);
void ring_stop(void);
bool desk_shown(void);                      // the desk is the page on screen
bool alarm_store(void);                     // false: the card refuses
bool desk_repeat(int id, bool *swallow);    // a held button: true each time it counts again
#endif
