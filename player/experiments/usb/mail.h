// Messages between the PC application and the DSi while it is the speaker of
// the PC (the song that plays, its cover and words, notes, and what the DSi
// asks for). USB product 5D1D carries them as reports 2 and 3, see uac.c. The
// ARM7 only passes them on: song.twl.c on the ARM9 reads and writes them.
#ifndef MUSIC_USB_MAIL_H
#define MUSIC_USB_MAIL_H
#include <stdint.h>

// Bytes of a report without its number.
enum { MAIL_IN=63, MAIL_OUT=15 };
// Reports that wait for the other processor. The PC sends one every 4 ms at
// most, so the first ring holds more than a full repaint of both screens.
enum { MAIL_WAITING=32, MAIL_ANSWERS=8 };

// Each ring has one writer and one reader, and lies in main RAM that neither
// of them caches. The writer alone moves `put`, the reader alone `got`.
typedef struct {
    uint32_t in_put, in_got, out_put, out_got;
    uint32_t lost, padding[3];
    uint8_t in[MAIL_WAITING][MAIL_IN+1];
    uint8_t out[MAIL_ANSWERS][MAIL_OUT+1];
} usb_mail_t;
_Static_assert(sizeof(usb_mail_t)%32==0 && !(MAIL_WAITING&(MAIL_WAITING-1)) &&
               !(MAIL_ANSWERS&(MAIL_ANSWERS-1)), "USB mail rings");
#endif
