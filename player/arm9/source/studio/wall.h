// A picture of one's own behind the play page: a photo or a drawing instead
// of the theme's background. The theme's panels stay, like frosted glass.
#ifndef STUDIO_WALL_H
#define STUDIO_WALL_H
#include <stdbool.h>
#include <stdint.h>

void wall_load(void);                       // once, when the card is ready
bool wall_on(void);
// 256 x 192 pixels; false: not kept on the card. what: any number that names
// the picture, for a button that takes it down again.
bool wall_set(const uint16_t *px, uint32_t what);
bool wall_is(uint32_t what);
void wall_off(void);
// The theme's upper picture with this one behind it. words: a page of text
// without panels. Valid until the next call.
const uint16_t *wall_over(const uint16_t *theme, bool words);
#endif
