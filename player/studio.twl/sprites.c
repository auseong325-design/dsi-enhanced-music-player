#include "sprites.h"

#define C(r, g, b) (0x8000 | (b) >> 3 << 10 | (g) >> 3 << 5 | (r) >> 3)

const sprite_t icons[IC_COUNT] = {
#include "icons.inc"
};
const sprite_t stamps[ST_COUNT] = {
#include "stamps.inc"
};

uint16_t sprite_color(char c)
{
    static const uint16_t ink[26] = {
        ['A' - 'A'] = C(196, 200, 208), ['B' - 'A'] = C(50, 110, 210), ['D' - 'A'] = C(110, 116, 130),
        ['G' - 'A'] = C(76, 170, 90), ['K' - 'A'] = C(30, 30, 40), ['L' - 'A'] = C(120, 200, 150),
        ['N' - 'A'] = C(132, 84, 48), ['O' - 'A'] = C(248, 140, 48), ['P' - 'A'] = C(255, 184, 206),
        ['R' - 'A'] = C(220, 52, 60), ['S' - 'A'] = C(150, 214, 246), ['T' - 'A'] = C(236, 204, 150),
        ['V' - 'A'] = C(130, 86, 180), ['W' - 'A'] = C(255, 255, 255), ['Y' - 'A'] = C(252, 214, 70),
    };
    return c >= 'A' && c <= 'Z' ? ink[c - 'A'] : 0;
}

bool sprite_plain(int i)
{
    return i == IC_T_SELECT || i == IC_T_TEXT || i == IC_T_UNDO || i == IC_T_REDO || i == IC_T_ZOOM || i == IC_NOTE ||
           (i >= IC_S_LINE && i <= IC_MENU);
}
