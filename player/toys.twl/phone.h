// The folding telephone: what its keys (phone.c) and its two screens (phone_lcd.c) share.
#ifndef TOY_PHONE_H
#define TOY_PHONE_H

#include "toy.h"
#include "phone_text.h"

enum { IDLE, DIAL, CALLING, TALK, RINGING, MENU, WRITE, SENDING, NOTICE, MUSIC, MAKE };
enum { TONE_DTMF, TONE_CLICK, TONE_BEEP, TONE_PIANO, TONE_DRUM, TONE_OFF, TONES };
enum { MENU_TONE, MENU_RING, MENU_WRITE, MENU_MANNER, MENU_MUSIC, MENU_MAKE, MENU_LINES };
enum { NOTES = 40, NOTE_REST = 0, NOTE_HIGH = 24 };         // a note: half tone 1..24 above b, 0 a rest; bits 5 and 6 its length: 1, 2, 4 or 8 sixteenths
enum { CHARM_STAR, CHARM_HEART, CHARM_NONE, CHARMS };

typedef struct {
    int state, since, clock;                // ticks of 1/240 s: in this state, altogether
    int menu_at, caret;                     // line of the menu; place in the melody
    int lamp;                               // ticks until the light goes out
    bool off, locked, hold;                 // hold: the voice of the exchange has the line
    bool song;                              // the melody sounds
    bool blink, open;
    float whip;                             // how far the antenna is out, cm
    char number[24], line1[40], line2[48];
    sms_t sms;
} phone_t;
extern phone_t phone;

typedef struct { uint8_t tone, manner, own, charm, whip, notes, tune[NOTES]; char redial[13]; } phone_keep_t;
extern phone_keep_t phone_keep;

const char *phone_tone_word(int kind);
bool phone_home(const char *number);        // the one who calls and is called: 집

// ---- phone_lcd.c. The inner screen has 128 x 128 dots, the outer one 48 x 27.
enum { LCD_W = 128, LCD_H = 128, OUT_W = 48, OUT_H = 27, LCD_ROW = 256 };
bool lcd_open(void);                        // false: no memory; the telephone works with dark screens then
void lcd_close(void);
void lcd_draw(void);                        // both screens as the telephone stands now
bool lcd_roll(void);                        // titles that are too long go on a little; false: there are none
bool lcd_live(void);                        // both for the glass of the model, in the pause of the display; false: not now
void lcd_shrink(void);                      // the inner screen as small as the glass seen from afar
extern const uint16_t *lcd_pix, *lcd_out;   // LCD_ROW dots a row, NULL without memory
extern unsigned lcd_count;                  // another number for another picture

#define INK(r, g, b) ((uint16_t)(0x8000 | (r) >> 3 | (g) >> 3 << 5 | (b) >> 3 << 10))

#endif
