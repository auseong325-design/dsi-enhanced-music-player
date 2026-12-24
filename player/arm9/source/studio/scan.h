// Reading QR codes: what the page and its list of pictures share.
#ifndef STUDIO_SCAN_H
#define STUDIO_SCAN_H
#include "shell.h"
#include "../../../studio.twl/qr_read.h"

// Reads the code in a picture of the card. text: QR_READ_TEXT bytes.
// QR_NOTHING also for a picture that does not open: *opened tells. B stops it.
qr_state_t scan_picture(const char *path, qr_code_t *code, char *text, bool *opened);

// The list (scan_pick.twl.c), on the lower screen from the strip down.
bool pick_open(void);
void pick_close(void);
void pick_draw(bool all);
bool pick_input(const pad_t *p);
void pick_event(int id);
const char *pick_chosen(void);      // a path, once, or NULL
bool pick_up(void);                 // the folder above; false: there is none
enum { B_PICK = 30 };               // its buttons begin here
#endif
