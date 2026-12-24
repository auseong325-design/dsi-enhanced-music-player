// The browse page without the button that hangs a picture behind the player:
// the DS edition keeps its skins as they are.
#include "ds.h"
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/wall.h"
static void row_btn(int id, int x, int y, int w, int h, bool on, const char *label);
#define btn row_btn
#include "../../arm9/source/studio/browse.twl.c"
#undef btn

static void row_btn(int id, int x, int y, int w, int h, bool on, const char *label)
{
    static bool bin;
    if (id == B_WALL) return;
    if (bin != (kind == -2)) { bin = !bin; redraw_all(); }      // two buttons there, three here
    if (y == 171 && kind != -2) { x = id == B_OPEN ? 6 : id == B_PLAY ? 89 : 172; w = 78; }
    btn(id, x, y, w, h, on, label);
}

void wall_load(void) {}
bool wall_is(uint32_t what) { return false; }
void wall_off(void) {}
bool wall_set(const uint16_t *px, uint32_t what) { return false; }
