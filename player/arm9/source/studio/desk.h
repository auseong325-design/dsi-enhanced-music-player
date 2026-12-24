// The desk: calendar with to-dos, timer, stopwatch, calculator, alarm. This
// is all the rest of the player and the drawer know about it.
#ifndef STUDIO_DESK_H
#define STUDIO_DESK_H
#include <stdbool.h>

// About once a second from the main loop, also with the drawer closed: rings
// the alarm and the end of the timer. True: the desk should come on screen.
bool desk_tick(void);

// A QR code of the text over the whole upper screen, black on white. For a
// page's draw(), in every pass while it is shown; NULL when it goes away.
// False: too long (644 bytes) or empty.
bool desk_qr(const char *text);

// The month sheet opens a day in the list with this, if browse.twl.c has it.
// Without it the desk asks which of the day's notes to open.
extern void browse_day(int year, int month, int day) __attribute__((weak));
#endif
