#ifndef STUDIO_ICONS_H
#define STUDIO_ICONS_H
#include <stdint.h>
#include "../../../studio.twl/sprites.h"
void icon_size(int icon, int *w, int *h);
// ink: for the outline of icons that have no colours of their own.
void icon_draw(int s, int icon, int x, int y, uint16_t ink);
void stamp_draw(int s, int stamp, int x, int y);
void sprite_draw(int s, const sprite_t *p, int x, int y, uint16_t ink);     // ink 0 = as it is
// BGR555 pixels at any size, bit 15 = paint; clipped like all drawing.
void pixels_draw(int s, const uint16_t *px, int stride, int w, int h, int x, int y);
#endif
