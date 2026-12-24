// The drawer's pixel art. One letter a pixel, "." is clear.
#ifndef STUDIO_SPRITES_H
#define STUDIO_SPRITES_H
#include <stdbool.h>
#include <stdint.h>

enum {
    IC_NONE, IC_MEMO, IC_STICKY, IC_PAINT, IC_DIARY, IC_FLIP, IC_TAPE, IC_SYNC, IC_VOICE, IC_PHOTO, IC_TRASH,
    IC_T_PENCIL, IC_T_PEN, IC_T_BRUSH, IC_T_MARKER, IC_T_LIGHT, IC_T_CRAYON, IC_T_CHALK, IC_T_SPRAY, IC_T_GEL,
    IC_T_RAINBOW, IC_T_ERASER, IC_T_FILL, IC_T_SHAPE, IC_T_SELECT, IC_T_TEXT, IC_T_STAMP, IC_T_PICK, IC_T_HAND,
    IC_T_UNDO, IC_T_REDO, IC_T_LAYERS, IC_T_ZOOM, IC_NOTE, IC_PENCIL, IC_PIN, IC_CAL, IC_SUN, IC_CLOUD, IC_RAIN,
    IC_SNOW, IC_WIND, IC_S_LINE, IC_S_RECT, IC_S_OVAL, IC_S_RECTF, IC_S_OVALF, IC_MENU, IC_COUNT
};
enum {
    ST_STAR, ST_HEART, ST_NOTE2, ST_FLOWER, ST_CLOVER, ST_SUN2, ST_MOON, ST_CLOUD2, ST_BOLT, ST_RIBBON, ST_CROWN,
    ST_SMILE, ST_CAT, ST_RABBIT, ST_CHICK, ST_BERRY, ST_CHERRY, ST_CASS, ST_PHONES, ST_SAY, ST_BANG, ST_SHINE,
    ST_PAW, ST_BUS, ST_GOOD, ST_WELL, ST_COUNT
};
typedef struct { uint8_t w, h; const char *px; } sprite_t;
extern const sprite_t icons[IC_COUNT], stamps[ST_COUNT];
// BGR555 with bit 15, or 0 for a clear pixel.
uint16_t sprite_color(char c);
// Made only of the outline colour: drawn in the colour of the text beside it.
bool sprite_plain(int icon);
#endif
