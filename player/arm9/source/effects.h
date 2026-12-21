#ifndef MUSIC_EFFECTS_H
#define MUSIC_EFFECTS_H

#include "app.h"

void effects_stop(void);
void effects_action(action_t action, int arg, int level, unsigned gain, int theme);

#endif
