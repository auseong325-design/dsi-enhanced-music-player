// The DSi's drawing functions on the DS's own picture buffers. The copy to the
// LCD is the player's (rows, at the next VBlank), so gfx_present() only notes
// which rows changed.
#include "ds.h"
#define gfx_present gfx_present_copy
#define put put_image
__attribute__((unused)) bool put_image(int s, const char *name, int x, int y);
#include "../../arm9/source/gfx.c"
#undef gfx_present
#undef put
#include "port.h"

static int rows[2][2];

bool gfx_present(int s)
{
    gfx_surface_t *d = &screens[s];
    int y0 = d->dy0, y1 = d->dy1;
    if (d->dx1 <= d->dx0) y1 = y0;
    d->dx0 = d->dx1 = 0;
    if (present_all[s]) { present_all[s] = false; y0 = 0; y1 = 192; }
    if (y1 <= y0) return false;
    if (rows[s][1] <= rows[s][0]) { rows[s][0] = y0; rows[s][1] = y1; return true; }
    if (y0 < rows[s][0]) rows[s][0] = y0;
    if (y1 > rows[s][1]) rows[s][1] = y1;
    return true;
}

bool port_rows(int s, int *y0, int *y1)
{
    *y0 = rows[s][0]; *y1 = rows[s][1];
    rows[s][0] = rows[s][1] = 0;
    return *y1 > *y0;
}

const skin_img_t *skin_get(const char *name) { return NULL; }

// The one picture of the DSi's themes that pages ask for by name: the bar
// behind the chosen row of a list, as in the DS's own lists.
bool put(int s, const char *name, int x, int y)
{
    if (strcmp(name, "row_sel20")) return false;
    port_row(s, x, y, 244, 20);
    return true;
}
