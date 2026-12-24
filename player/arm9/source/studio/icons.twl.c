#include <string.h>
#include <nds.h>
#include "icons.h"
#include "../gfx.h"
#include "../utext.h"

void icon_size(int icon, int *w, int *h)
{
    *w = icons[icon].w;
    *h = icons[icon].h;
}

void sprite_draw(int s, const sprite_t *p, int x, int y, uint16_t ink)
{
    const gfx_clip_t *c = &gfx_clip_rect;
    gfx_dirty(s, x, y, p->w, p->h);
    uint16_t *fb = utext_fb(s);
    const char *t = p->px;
    for (int j = 0; j < p->h; j++)
        for (int i = 0; i < p->w; i++, t++)
        {
            if (*t == '.' || x + i < c->x0 || x + i >= c->x1 || y + j < c->y0 || y + j >= c->y1) continue;
            fb[(y + j) * 256 + x + i] = ink && *t == 'K' ? ink : sprite_color(*t);
        }
}

void icon_draw(int s, int icon, int x, int y, uint16_t ink)
{
    if (icon > 0 && icon < IC_COUNT) sprite_draw(s, &icons[icon], x, y, sprite_plain(icon) ? ink : 0);
}

void stamp_draw(int s, int stamp, int x, int y)
{
    if ((unsigned)stamp < ST_COUNT) sprite_draw(s, &stamps[stamp], x, y, 0);
}

void pixels_draw(int s, const uint16_t *px, int stride, int w, int h, int x, int y)
{
    const gfx_clip_t *c = &gfx_clip_rect;
    gfx_dirty(s, x, y, w, h);
    uint16_t *fb = utext_fb(s);
    int x0 = x < c->x0 ? c->x0 - x : 0, x1 = x + w > c->x1 ? c->x1 - x : w;
    for (int j = 0; j < h; j++)
    {
        if (y + j < c->y0 || y + j >= c->y1) continue;
        const uint16_t *p = px + j * stride;
        uint16_t *d = fb + (y + j) * 256 + x;
        for (int i = x0; i < x1; i++) if (p[i] & 0x8000) d[i] = p[i];
    }
}
