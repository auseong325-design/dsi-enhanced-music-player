// The screens of the pocket telephone as small dots: 110 x 146 upright and
// 195 x 146 lying. It only reads a pocket_t and calls five functions of the
// shell; a larger skin draws its own pictures from the same state.
#ifndef POCKET_SMALL_H
#define POCKET_SMALL_H

#include "../core/pocket.h"

enum { SMALL_UP = 110, SMALL_LYING = 195, SMALL_TALL = 146 };
enum { INK_LEFT, INK_MID, INK_RIGHT };

typedef struct {
    // Colours are 0xRRGGBB. Everything may reach over the edges: the shell cuts it.
    void (*fill)(int x, int y, int w, int h, uint32_t colour);
    void (*art)(int id, int x, int y, int top, int bottom);         // a picture of gen/art.h, only its rows between top and bottom
    void (*text)(int x, int y, const char *t, uint32_t colour, int align, int room);    // 12 dots high; cut at room dots
    int (*wide)(const char *t);
} ink_t;

// screen: how it is drawn (lying or not) is the shell's business while the glass turns. beat: 0..255, how much of a beat
// the song has just now. all: nothing of the last picture is left. Returns true while a line goes round and wants to be drawn again.
bool small_draw(const pocket_t *p, const ink_t *ink, int language, bool lying, int beat, bool all);

#endif
