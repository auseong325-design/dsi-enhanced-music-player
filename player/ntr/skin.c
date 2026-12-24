// DS Music • Pocket stereo. Native 256 x 192 skin for the NTR player.
// The active skin lives in LCD VRAM. No frame allocations or card reads.
// Every band can be refreshed in isolation, including during an audio refill.
#include "ui.h"
#include <stdio.h>
#include <string.h>

#ifdef MUSIC_NTR
#include <nds.h>
#include "arm9/pocket.h"
#endif
#if UI_API_VERSION != 3
#error Check the NTR snapshot layout before rebuilding this skin.
#endif

typedef uint16_t px;
typedef struct {
    px body, shine, rim, ink;           // brushed shell
    px paper, rule, focus, key;         // browser and enamel keys
    px lcd, dim, lit, white;            // display glass
    px mid, hot;                        // last meter segments
} finish_t;
#define P(v) UI_RGB(((v)>>19), ((v)>>11), ((v)>>3))
#define PAPER P(0xffffff)
#define BLACK P(0x070d18)
#ifndef MUSIC_NTR
static const finish_t finishes[] = {
    // Aqua
    {P(0xb1c8df),P(0xf2fbff),P(0x496786),P(0x112844),
     P(0xf5fbff),P(0xd2e2f0),P(0x085498),P(0x007aca),
     P(0x092237),P(0x24445c),P(0x60e4ff),P(0xf5fcff),P(0xfbea75),P(0xff7546)},
    // Graphite
    {P(0x353a42),P(0x646b75),P(0x141922),P(0xfbf5e6),
     P(0x252a31),P(0x3a414a),P(0x934311),P(0xc55a05),
     P(0x211d17),P(0x433729),P(0xffc84c),P(0xfff5d8),P(0xff932d),P(0xff4f37)},
    // Apricot
    {P(0xf2c1b1),P(0xfff5e6),P(0x995c6a),P(0x552438),
     P(0xfffaf0),P(0xf3ddd6),P(0x942956),P(0xc43567),
     P(0x3c1b33),P(0x64344d),P(0xffad9a),P(0xfff5d7),P(0xfbf4a5),P(0xff598d)},
    // Lime, reflective LCD
    {P(0xd3daad),P(0xfeffe6),P(0x606c43),P(0x20391e),
     P(0xfaffeb),P(0xd9e2b6),P(0x31582a),P(0x497742),
     P(0xc7d989),P(0x9cad65),P(0x214325),P(0x142c19),P(0x64501b),P(0x92351d)}
};

#endif
static const finish_t *f;
static uint8_t last_press;
#define TR(ko,en) (s->english ? (en) : (ko))
// Paint the DS's RGB555 surface two pixels per aligned store. A DS
// framebuffer begins on a 32-byte boundary. All boxes here have native,
// in-bounds coordinates; the storage and input code never supply geometry.
typedef uint32_t pixel_pair __attribute__((may_alias));
static void box(px *fb, int x, int y, int w, int h, px color)
{
    if (w<=0 || h<=0) return;
    if ((unsigned)x>=UI_W || (unsigned)y>=UI_H || w>UI_W-x || h>UI_H-y)
    {
        ui_fill(fb,x,y,w,h,color);
        return;
    }
    px *start=fb+y*UI_W+x;
    if (w==UI_W) { w*=h; h=1; }
    pixel_pair both=(pixel_pair)color*0x10001u;
    for (int j=0;j<h;j++)
    {
        px *p=start+UI_W*j;
        int n=w;
        if (n>=4)
        {
            if ((uintptr_t)p&2) { *p++=color; n--; }
            pixel_pair *d=(pixel_pair *)p;
#if defined(__arm__) && !defined(__thumb__)
            // A pair of aligned block stores per 16 pixels keeps the bus
            // sequential on ARM946E-S. Never touches VRAM or uses DMA.
            if (n>=16)
                __asm__ volatile(
                    "mov r3,%[color]\n\tmov r4,%[color]\n\t"
                    "mov r5,%[color]\n\tmov r6,%[color]\n"
                    "1: stmia %[out]!,{r3-r6}\n\t"
                    "stmia %[out]!,{r3-r6}\n\t"
                    "sub %[left],%[left],#16\n\t"
                    "cmp %[left],#16\n\tbge 1b"
                    : [out] "+&r"(d), [left] "+&r"(n) : [color] "r"(both)
                    : "r3","r4","r5","r6","cc","memory");
#endif
            while (n>=2) { *d++=both; n-=2; }
            p=(px *)d;
        }
        while (n-->0) *p++=color;
    }
}

static px mix(px a, px b, unsigned n)
{
    // n / 32, with red and blue blended in parallel.
    uint32_t rb=((a&0x7c1f)*(32-n)+(b&0x7c1f)*n)>>5;
    uint32_t g =((a&0x03e0)*(32-n)+(b&0x03e0)*n)>>5;
    return (px)(0x8000|(rb&0x7c1f)|(g&0x03e0));
}

static void mark(ui_rows_t *dirty, int y0, int y1)
{
    if (dirty->y0==dirty->y1 || y0<dirty->y0) dirty->y0=y0;
    if (y1>dirty->y1) dirty->y1=y1;
}

static void soft(px *fb, int x,int y,int w,int h,px color)
{
    box(fb,x+2,y,w-4,1,color);
    box(fb,x+1,y+1,w-2,1,color);
    box(fb,x,y+2,w,h-4,color);
    box(fb,x+1,y+h-2,w-2,1,color);
    box(fb,x+2,y+h-1,w-4,1,color);
}

static const char *str_or(const char *s, const char *fallback)
{
    return s && *s ? s : fallback;
}

static void label(px *fb,int x,int y,int w,const char *name,px color)
{
    if (!name || !*name || w<=0) return;
    ui_text_draw(fb,x,y,w,name,color);
}

static void center(px *fb,int x,int y,int w,const char *name,px color)
{
    int size=ui_text_width(name);
    if (size>w) label(fb,x,y,w,name,color);
    else ui_text_draw(fb,x+(w-size)/2,y,w,name,color);
}

// Original 15 x 13 pixel marks, aligned to the LCD pixel grid.
enum { FOLDER, UP, STAR, MIX, LOOP, GEAR, NOTE, SPEAKER, TAG, ICON_COUNT };
static const uint16_t icons[ICON_COUNT][13]={
    [FOLDER]={0,0x3e00,0x4100,0x40fe,0x4001,0x7fff,0x4001,0x4001,0x4001,0x4001,0x4001,0x7fff,0},
    [UP]={0,0x0200,0x0600,0x0e00,0x1ffc,0x3ffe,0x7fff,0x3e07,0x1e07,0x0e07,0x0607,0x0207,0},
    [STAR]={0x0080,0x0080,0x01c0,0x01c0,0x3ffe,0x1ffc,0x0ff8,0x07f0,0x07f0,0x0770,0x0e38,0x0c18,0},
    [MIX]={0,0x0008,0x000c,0x783e,0x0c7f,0x06cc,0x0388,0x06c8,0x0c6c,0x783f,0x001e,0x000c,0x0008},
    [LOOP]={0x0010,0x0018,0x1ffc,0x3ffe,0x6018,0x6013,0x6003,0x6403,0x0c03,0x3ffe,0x1ffc,0x0c00,0x0400},
    [GEAR]={0x01c0,0x11c4,0x1ff8,0x0ff8,0x0e38,0x3c1e,0x3c1e,0x3c1e,0x0e38,0x0ff8,0x1ff8,0x11c4,0x01c0},
    [NOTE]={0x0006,0x003e,0x03fe,0x03f2,0x0202,0x0202,0x0202,0x023e,0x027e,0x1e7c,0x3e00,0x3e00,0x1c00},
    [SPEAKER]={0x0004,0x0102,0x0302,0x0711,0x3f09,0x3f09,0x3f09,0x3f09,0x3f09,0x0711,0x0302,0x0102,0x0004},
    [TAG]={0x01fc,0x0306,0x060a,0x0c12,0x1812,0x3006,0x600c,0x3018,0x1830,0x0c60,0x06c0,0x0380,0},
};

static void symbol(px *fb, int x,int y,int id,px color)
{
    for (int j=0;j<13;j++)
    {
        px *line=fb+(y+j)*UI_W+x;
        unsigned bits=icons[id][j];
        for (int i=14;bits;i--,bits>>=1)
            if (bits&1u) line[i]=color;
    }
}

#include "deck.h"
#include "displays.h"

static void top_key(px *fb,int x,int icon,bool on,bool down)
{
    px base=down || on ? f->focus : f->body;
    soft(fb,x+1,1,30,21,f->rim);
    soft(fb,x+2,2,28,19,base);
    box(fb,x+4,3,24,6,down ? f->focus : mix(base,PAPER,on ? 6 : 9));
    box(fb,x+4,19,24,1,mix(base,BLACK,5));
    symbol(fb,x+8,5+(int)down,icon,on || down ? on_accent() : f->ink);
}

static void folder_bar(px *fb,const ui_snapshot_t *s)
{
    box(fb,0,0,256,24,f->body);
    box(fb,0,0,256,1,f->shine);
    box(fb,32,2,128,8,mix(f->body,f->shine,12));
    box(fb,0,23,256,1,f->rim);
    top_key(fb,0,UP,false,s->pressed==UI_CTL_BACK);
    top_key(fb,160,STAR,s->favorite,s->pressed==UI_CTL_FAVORITE);
    top_key(fb,192,MIX,s->shuffle,s->pressed==UI_CTL_SHUFFLE);
    top_key(fb,224,LOOP,s->repeat!=UI_REPEAT_OFF,s->pressed==UI_CTL_REPEAT);
    if (s->repeat==UI_REPEAT_ONE)
    {
        box(fb,243,9,9,11,f->focus);
        box(fb,247,11,1,7,PAPER);
        box(fb,246,12,1,1,PAPER);
        box(fb,245,17,5,1,PAPER);
    }
    const char *path=str_or(s->folder,TR("내 음악","Music"));
    // Prefer the last folder component over a repeated card prefix.
    if (s->list_kind==UI_LIST_FOLDER)
    {
        const char *leaf=path;
        for (const char *p=path;*p;++p) if (*p=='/' && p[1]) leaf=p+1;
        if (leaf!=path) path=leaf;
        else if (!strcmp(path,"fat:/")) path=TR("메모리 카드","Memory card");
    }
    // Do not print the path separator after a short folder name.
    int width=s->list_truncated ? 79 : 119;
    if (s->list_truncated)
    {
        soft(fb,119,4,39,16,P(0xf6c94e));
        center(fb,120,6,37,TR("일부","Partial"),BLACK);
    }
    int fit=ui_text_fit(path,width);
    if (fit>1 && path[fit-1]=='/' && !path[fit] && fit<96)
    {
        char leaf[96];
        memcpy(leaf,path,(size_t)fit-1);
        leaf[fit-1]=0;
        label(fb,37,6,width,leaf,f->ink);
    }
    else label(fb,37,6,width,path,f->ink);
}

static void row_icon(px *fb,int y,int kind,bool lit)
{
    const int x=7;
    px c=lit ? on_accent() : mix(f->key,f->ink,8);
    switch (kind)
    {
        case UI_ROW_FOLDER:
            box(fb,x+1,y+5,13,6,lit ? P(0xf9dc86) : P(0xffdf6d));
            box(fb,x+2,y+3,5,2,P(0xffce58));
            symbol(fb,x,y,FOLDER,lit ? on_accent() : P(0x986120));
            break;
        case UI_ROW_FAVORITES: symbol(fb,x,y,STAR,lit ? on_accent() : P(0xd79713));break;
        case UI_ROW_SETTING:
        case UI_ROW_SETTINGS: symbol(fb,x,y,GEAR,lit ? on_accent() : mix(f->ink,f->rim,12));break;
        case UI_ROW_DRAWER:
            box(fb,x,y+1,14,12,c);
            box(fb,x+1,y+2,12,4,lit ? f->focus : f->paper);
            box(fb,x+1,y+7,12,5,lit ? f->focus : f->paper);
            box(fb,x+5,y+3,4,1,c);
            box(fb,x+5,y+9,4,1,c);
            break;
        case UI_ROW_RETRO:
            box(fb,x+2,y+1,10,11,c);
            box(fb,x+4,y+3,6,6,lit ? f->focus : f->paper);
            for (int k=0;k<4;k++) box(fb,x,y+2+3*k,14,1,c);
            break;
        case UI_ROW_FILM:
            box(fb,x,y,14,13,c);
            for (int k=0;k<4;k++) box(fb,x+1,y+1+3*k,12,2,lit ? f->focus : f->paper);
            box(fb,x+3,y,8,13,c);
            break;
        case UI_ROW_PHOTO:
            box(fb,x,y+1,14,11,c);
            box(fb,x+1,y+2,12,9,lit ? f->focus : f->paper);
            box(fb,x+9,y+3,2,2,c);
            for (int i=0;i<8;i++) box(fb,x+2+i,y+6+(i>3 ? i-3 : 3-i),1,2,c);
            break;
        case UI_ROW_TEXT:
        case UI_ROW_LIST:
            for (int i=0;i<4;i++)
            {
                if (kind==UI_ROW_LIST) box(fb,x,y+2+i*3,2,2,c);
                box(fb,x+3,y+2+i*3,i==3 ? 7 : 10,1,c);
            }
            break;
        case UI_ROW_WAV:
            for (int i=0;i<7;i++) { int h=1+(i*3)%6; box(fb,x+i*2,y+6-h,1,h*2,c); }
            break;
        case UI_ROW_INFO: symbol(fb,x,y,TAG,c);break;
        case UI_ROW_FLAC: symbol(fb,x,y,NOTE,lit ? on_accent() : P(0x04917d));break;
        default: symbol(fb,x,y,NOTE,c);break;
    }
}

// Titles can live in reused buffers. Cache the rendered row's text and
// flags by value. Moving across two songs should update just 42 lines.
static uint32_t row_key(const char *p, unsigned value)
{
    uint32_t hash=(2166136261u^value)*16777619u;
    if (p) while (*p) hash=(hash^(uint8_t)*p++)*16777619u;
    return hash;
}

static void file_list(px *fb,const ui_snapshot_t *s,ui_rows_t *dirty,bool full)
{
    static uint32_t keys[UI_ROWS];
    static int last_h,last_y;
    bool scroll=s->list_count>UI_ROWS;
    bool blank=!s->row_count;
    bool favorites=s->list_kind==UI_LIST_FAVORITES;
    bool redraw_hint=false;
    const int width=scroll ? UI_SCROLLBAR_X : UI_W;
    for (int i=0;i<UI_ROWS;i++)
    {
        const int y=UI_LIST_Y+i*UI_ROW_H;
        const ui_row_t *r=&s->rows[i];
        bool valid=i<s->row_count;
        uint32_t key=row_key(valid ? r->name : NULL,
            (valid ? 1u | ((unsigned)r->flags<<1) | ((unsigned)r->kind<<9) : 0) |
            ((unsigned)scroll<<17) | ((unsigned)blank<<18) | ((unsigned)favorites<<19));
        if (!full && key==keys[i]) continue;
        keys[i]=key;
        redraw_hint=blank;
        mark(dirty,y,y+UI_ROW_H);
        bool lit=valid && (r->flags&UI_ROWF_CURSOR);
        bool down=valid && (r->flags&UI_ROWF_PRESSED);
        px ink=(lit || down) ? on_accent() : f->ink;
        if (lit || down)
        {
            box(fb,0,y,width,UI_ROW_H,f->focus);
            box(fb,0,y+1,width,1,mix(f->key,PAPER,10));
            box(fb,0,y+2,width,8,down ? f->focus : f->key);
            box(fb,0,y+UI_ROW_H-1,width,1,mix(f->focus,BLACK,7));
        }
        else
        {
            box(fb,0,y,width,UI_ROW_H-1,i&1 ? mix(f->paper,f->rule,7) : f->paper);
            box(fb,0,y+UI_ROW_H-1,width,1,f->rule);
        }
        if (!valid) continue;
        row_icon(fb,y+4,r->kind,lit || down);
        int end=width-5;
        if (r->flags&UI_ROWF_PLAYING)
        {
            end-=19;
            symbol(fb,end+2,y+4,SPEAKER,lit || down ? on_accent() : f->focus);
        }
        if (r->flags&UI_ROWF_FAVORITE)
        {
            end-=19;
            symbol(fb,end+2,y+4,STAR,lit || down ? P(0xffde62) : P(0xca8709));
        }
        const char *sep=r->kind==UI_ROW_SETTING ? strstr(r->name,": ") : NULL;
        if (sep && sep-r->name<64)
        {
            char key_text[64];
            memcpy(key_text,r->name,sep-r->name);
            key_text[sep-r->name]=0;
            int value_x=end-ui_text_width(sep+2);
            if (value_x<122) value_x=122;
            label(fb,30,y+5+(int)down,value_x-34,key_text,ink);
            label(fb,value_x,y+5+(int)down,end-value_x,sep+2,lit || down ? ink : f->focus);
        }
        else label(fb,30,y+5+(int)down,end-30,r->name,ink);
    }
    if (redraw_hint)
    {
        soft(fb,17,62,222,49,f->rule);
        soft(fb,18,63,220,47,f->paper);
        symbol(fb,31,80,favorites ? STAR : FOLDER,f->key);
        label(fb,57,71,174,favorites ? TR("아직 즐겨찾기가 없어요","No favorites yet") :
                                     TR("재생할 음악이 없어요","No playable music"),f->ink);
        label(fb,57,90,174,favorites ? TR("재생 중 별을 누르세요","Tap the star during play.") :
                                     TR("B로 상위 폴더로 이동","Press B to go up."),mix(f->ink,f->rim,7));
    }
    if (scroll)
    {
        int h=(UI_LIST_H-4)*UI_ROWS/s->list_count;
        if (h<13) h=13;
        int y=UI_LIST_Y+2+(UI_LIST_H-4-h)*s->list_top/(s->list_count-UI_ROWS);
        if (!full && last_h==h && last_y==y) return;
        last_h=h; last_y=y;
        mark(dirty,UI_LIST_Y,UI_TRANSPORT_Y);
        box(fb,240,UI_LIST_Y,16,UI_LIST_H,f->rule);
        box(fb,240,UI_LIST_Y,1,UI_LIST_H,f->rim);
        box(fb,247,UI_LIST_Y+2,2,UI_LIST_H-4,f->rim);
        soft(fb,242,y,12,h,f->focus);
        soft(fb,243,y+1,10,h-2,f->key);
        for (int i=-2;i<=2;i+=2) box(fb,245,y+h/2+i,6,1,PAPER);
    }
    else last_h=0;
}

static void triangle(px *fb,int x,int y,int sign,int n,px color)
{
    for (int i=0;i<n;i++) box(fb,x+i*sign,y-i,1,1+2*i,color);
}

static void transport(px *fb,const ui_snapshot_t *s)
{
    static const uint16_t edges[]={0,51,103,154,205,256};

    box(fb,0,150,256,42,f->body);
    box(fb,0,150,256,1,f->rim);
    box(fb,0,151,256,1,f->shine);
    box(fb,0,191,256,1,f->rim);
    for (int i=0;i<5;i++)
    {
        int x=edges[i]+1,w=edges[i+1]-edges[i]-2;
        int cx=x+w/2;
        bool down=s->pressed==UI_CTL_PREV+i,main=i==1;
        int y=153+(int)down;
        px face=down || main ? f->focus : f->body;
        px ink=down || main ? on_accent() : f->ink;
        if (i<3)
        {
            int radius=main ? 19 : 16;
            for (int dy=-radius;dy<=radius;dy++)
            {
                int z=0;
                while ((z+1)*(z+1)+dy*dy<=radius*radius) z++;
                box(fb,cx-z,171+dy,z*2+1,1,f->rim);
                if (z>1)
                {
                    px glass=mix(face,dy<-2 ? PAPER : BLACK,down ? 6 : dy<-2 ? 5+(-dy)/2 : dy/3+2);
                    box(fb,cx-z+1,171+dy,z*2-1,1,glass);
                }
            }
        }
        else
        {
            soft(fb,x,154,w,34,f->rim);
            soft(fb,x+1,155,w-2,32,face);
            box(fb,x+3,156,w-6,12,mix(face,PAPER,10));
        }
        y+=6;
        if (i==0 || i==2)
        {
            int sign=i==2 ? 1 : -1;
            box(fb,cx+sign*9-1,y+6,2,13,ink);
            triangle(fb,cx+7*sign,y+12,-sign,7,ink);
            triangle(fb,cx-sign,y+12,-sign,7,ink);
        }
        else if (i==1)
        {
            if (s->state==UI_STATE_PLAYING)
            {
                box(fb,cx-6,y+5,4,14,ink);
                box(fb,cx+2,y+5,4,14,ink);
            }
            else for (int j=0;j<8;j++) box(fb,cx+6-2*j,y+12-j,2,1+2*j,ink);
        }
        else
        {
            symbol(fb,cx-15,y+6,SPEAKER,ink);
            box(fb,cx+3,y+11,11,3,ink);
            if (i==4) box(fb,cx+7,y+7,3,11,ink);
        }

    }
}

int skin_palette_count(void)
{
#ifdef MUSIC_NTR
    return theme_count();
#else
    return (int)(sizeof(finishes)/sizeof(finishes[0]));
#endif
}

int skin_hit(const ui_snapshot_t *s,int x,int y)
{
    return ui_default_hit(s,x,y);
}

void skin_init(void)
{
    f=NULL;
    last_press=UI_CTL_NONE;
}

#ifdef MUSIC_NTR
void skin_status(px *fb,const ui_snapshot_t *s)
{
    static finish_t now;
    memcpy(&now,theme_colors(),sizeof(now));
    const finish_t *was=f;
    f=&now;
    status(fb,s,true);
    f=was;
}
#endif

static void upper_page(px *fb,const ui_snapshot_t *s)
{
    const ui_page_t *p=s->page;
    if (p->mode==VIEW_SCOPE) { equalizer(fb,s); return; }
    if (p->mode==VIEW_FILM)
    {
        int w=p->pages,h=p->page;
        if (w!=256 || h!=192) box(fb,0,0,256,192,UI_RGB(0,0,0));
        for (int y=0;y<h;y++)
            memcpy(fb+256*(y+(192-h)/2)+(256-w)/2,p->picture+y*w,w*2);
        return;
    }
    if (p->mode==VIEW_PHOTO)
    {
        memcpy(fb,p->picture,256*192*sizeof(px));
        return;
    }
    bool reading=p->mode==VIEW_BOOK;
    if (reading) box(fb,0,0,256,192,f->paper);
    else paper(fb,0,192,true);
    box(fb,0,0,256,20,f->body);
    box(fb,0,19,256,1,f->rim);
    label(fb,8,4,reading ? 168 : 236,reading ? p->name : s->title,f->ink);
    if (reading)
    {
        char buf[256];
        snprintf(buf,sizeof(buf),"%d / %d",p->page+1,p->pages);
        center(fb,177,4,77,buf,f->ink);
        if (p->bookmark==p->page+1) symbol(fb,166,3,STAR,f->focus);
        for (int i=0;i<PAGE_LINES;i++)
        {
            int n=p->length[i];
            if (n>255) n=255;
            memcpy(buf,p->line[i],n);
            buf[n]=0;
            label(fb,12,24+15*i,232,buf,f->ink);
        }
    }
    else if (p->pages)
    {
        for (int i=0;i<7;i++)
        {
            int y=26+i*21;
            if (i==3) box(fb,0,y-4,256,20,f->focus);
            center(fb,7,y,242,p->line[i],i==3 ? on_accent() : f->lit);
        }
    }
    else center(fb,6,88,244,TR("같은 이름의 .lrc 파일이 없습니다","No matching .lrc file"),f->lit);
    box(fb,0,174,256,18,f->body);
    center(fb,3,177,250,s->message && *s->message ? s->message : reading ?
           TR("◀ ▶ 이동   SELECT+X 책갈피","◀ ▶ Pages    SELECT+X Mark") :
           TR("SELECT 재생 화면    B 닫기","SELECT Player    B Close"),f->ink);
}

void skin_draw(const ui_snapshot_t *s,ui_target_t *t)
{
#ifdef MUSIC_NTR
    static finish_t current;
    memcpy(&current,theme_colors(),sizeof(current));
    const finish_t *now=&current;
#else
    const finish_t *now=&finishes[s->palette%skin_palette_count()];
#endif
    unsigned c=s->changed;
    if (f!=now || (c&UI_CHANGED_PALETTE)) c=UI_CHANGED_ALL;
    f=now;
    if (s->page && s->page->mode==VIEW_FIND)
    {
        if (c&(UI_CHANGED_PAGE|UI_CHANGED_CLOCK|UI_CHANGED_STATE|UI_CHANGED_TRACK))
        {
            find_screen(t->top,t->bottom,s);
            mark(&t->top_dirty,0,192);
            mark(&t->bottom_dirty,0,192);
        }
        return;
    }
    if (s->page && s->page->mode==VIEW_SAVER)
    {
        if (c&UI_CHANGED_PAGE)
        {
            night(t->top,s);
            mark(&t->top_dirty,0,192);
        }
        if (c==UI_CHANGED_ALL)
        {
            box(t->bottom,0,0,256,192,UI_RGB(0,0,0));
            mark(&t->bottom_dirty,0,192);
        }
        return;
    }
    if (s->page && s->page->mode!=VIEW_DECK)
    {
        if ((c&UI_CHANGED_PAGE) || (s->page->mode!=VIEW_PHOTO && (c&UI_CHANGED_MESSAGE)))
        {
            upper_page(t->top,s);
            mark(&t->top_dirty,0,192);
        }
    }
    else
        upper_deck(s,t,c);
    unsigned press=c&UI_CHANGED_PRESS ? s->pressed : 0;
    unsigned old=c&UI_CHANGED_PRESS ? last_press : 0;
    if (c&(UI_CHANGED_LIST|UI_CHANGED_STATE|UI_CHANGED_PRESS|UI_CHANGED_TRACK))
    {
        static uint32_t header;
        uint32_t key=row_key(s->folder,(unsigned)s->list_kind |
            ((unsigned)s->favorite<<3) | ((unsigned)s->shuffle<<4) |
            ((unsigned)s->repeat<<5) | ((unsigned)s->list_truncated<<7) |
            ((unsigned)(s->pressed>=UI_CTL_BACK &&
                s->pressed<=UI_CTL_REPEAT ? s->pressed : 0)<<8));
        if (c==UI_CHANGED_ALL || key!=header)
        {
            header=key;
            folder_bar(t->bottom,s);
            mark(&t->bottom_dirty,0,24);
        }
        file_list(t->bottom,s,&t->bottom_dirty,c==UI_CHANGED_ALL);
    }
    if ((c&UI_CHANGED_STATE) || (press && press<=UI_CTL_VOL_UP) || (old && old<=UI_CTL_VOL_UP))
    {
        transport(t->bottom,s);
        mark(&t->bottom_dirty,UI_TRANSPORT_Y,192);
    }
    last_press=s->pressed;
}
