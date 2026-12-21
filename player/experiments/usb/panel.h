#ifndef MUSIC_USB_PANEL_H
#define MUSIC_USB_PANEL_H
#include <stdbool.h>
#include <stdint.h>

enum { USB_CHOICE_NONE, USB_CHOICE_SEND, USB_CHOICE_SPEAKER, USB_CHOICE_RAM, USB_CHOICE_LOCAL };

void usb_menu_open(void);
void usb_menu_draw(unsigned mode,unsigned hold,unsigned seconds);
void usb_menu_close(void);
unsigned usb_menu_touch(unsigned keys);
uint32_t speaker_request(void);
void speaker_display(unsigned volume,bool muted,unsigned left,unsigned right,unsigned errors);
#endif
