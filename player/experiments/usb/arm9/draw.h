#ifndef MUSIC_USB_DRAW_H
#define MUSIC_USB_DRAW_H
#include "utext.h"

#define RGB(r,g,b) (0x8000u | (r) | ((g)<<5) | ((b)<<10))
enum {
    PAPER=RGB(2,4,8), TILE=RGB(4,7,12), EDGE=RGB(6,11,17),
    INK=RGB(30,31,31), MUTED=RGB(19,23,27), CYAN=RGB(8,25,31),
    MINT=RGB(12,29,23), AMBER=RGB(31,23,8)
};
static inline void fill(int screen,int x,int y,int w,int h,unsigned color)
{
    uint16_t *p=utext_fb(screen)+y*256+x;
    for (int i=0;i<h;i++,p+=256)
        for (int j=0;j<w;j++) p[j]=(uint16_t)color;
}
static inline void label(int screen,int x,int y,int w,const char *s,unsigned color)
{
    utext_draw(screen,FONT_12,x,y,w,s,color);
}
static inline void title(int screen,int x,int y,const char *s,unsigned color)
{
    utext_draw(screen,FONT_16,x,y,246-x,s,color);
}
static inline void background(int screen,const char *heading,unsigned color)
{
    fill(screen,0,0,256,192,PAPER);
    fill(screen,0,0,256,3,color);
    label(screen,12,10,231,heading,color);
}
#endif
