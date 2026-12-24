// Writing with twelve telephone keys: three strokes make every Korean vowel,
// consonants share a key, Latin letters come by pressing again.
#ifndef TOY_PHONE_TEXT_H
#define TOY_PHONE_TEXT_H

#include <stdbool.h>
#include <stdint.h>
#include "../arm9/source/typing.h"

enum { SMS_CAP = 160, SMS_BYTES = 80 };                     // a message holds 80 bytes: forty syllables
enum { SMS_KOREAN, SMS_ABC, SMS_123, SMS_MODES };
typedef struct {
    char text[SMS_CAP], before[SMS_CAP];
    type_edit_t e, e0;
    char strokes[8];
    int key, turn, idle, mode;
} sms_t;
void sms_start(sms_t *c, int mode);
bool sms_key(sms_t *c, char key);                           // '0'..'9', '*', '#'; false: no room
bool sms_erase(sms_t *c);
void sms_tick(sms_t *c);                                    // once a picture: the key is finished after a while
void sms_mode(sms_t *c, int mode);
bool sms_dots(const sms_t *c);                              // only dots of a vowel yet: they stand behind the caret
int sms_bytes(const sms_t *c);                              // as the networks counted them

#endif
