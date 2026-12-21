// DS Music • Pocket stereo. Native 256 x 192 skin for the NTR player.
// No bitmap atlas, external themes, frame allocations or card reads.
// Every band can be refreshed in isolation, including during an audio refill.
#include "ui.h"
#include <stdio.h>
#include <string.h>

#if UI_API_VERSION != 1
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

// Seven-segment display. Digits remain in fixed cells as time advances.
static int digital(px *fb,int x,int y,int digit,px color)
{
    static const uint8_t masks[]={63,6,91,79,102,109,125,7,127,111};
    if (digit<0) {box(fb,x+1,y+4,2,2,color);box(fb,x+1,y+9,2,2,color);return x+5;}
    unsigned n=masks[digit%10];
    if (n&1) box(fb,x+1,y,6,2,color);
    if (n&2) box(fb,x+6,y+1,2,6,color);
    if (n&4) box(fb,x+6,y+8,2,6,color);
    if (n&8) box(fb,x+1,y+13,6,2,color);
    if (n&16) box(fb,x,y+8,2,6,color);
    if (n&32) box(fb,x,y+1,2,6,color);
    if (n&64) box(fb,x+1,y+7,6,1,color);
    return x+10;
}

static void pair(px *fb,int x,int y,int n,px c)
{
    digital(fb,x,y,n/10,c);
    digital(fb,x+10,y,n%10,c);
}

static void clock_battery(px *fb,const ui_snapshot_t *s)
{
    px color=f->ink;
    box(fb,165,2,89,16,f->body);
    box(fb,165,2,89,7,mix(f->body,f->shine,13));
    char time[12];
    snprintf(time,sizeof(time),"%02u:%02u",s->hour,s->minute);
    center(fb,171,4,48,time,color);
    box(fb,222,5,24,10,color);
    box(fb,246,8,2,4,color);
    box(fb,223,6,22,8,f->body);
    for (int i=0;i<4;i++)
        box(fb,224+5*i,7,4,6,i<s->battery ? (s->battery==1 ? P(0xe93124) : f->ink) : f->rim);
    if (s->charging) box(fb,224,13,20,1,f->key);
}

static void cabinet(px *fb)
{
    // Paint only the exposed shell. A solid screen and four filled
    // rectangles under the LCD would nearly triple the writes at boot.
    box(fb,0,0,256,26,f->body);
    box(fb,0,26,5,136,f->body);
    box(fb,251,26,5,136,f->body);
    box(fb,0,162,256,30,f->body);
    box(fb,0,0,256,1,f->shine);
    box(fb,0,2,256,7,mix(f->body,f->shine,13));
    box(fb,0,19,256,1,f->rim);
    box(fb,0,20,256,1,f->shine);
    for (int i=0;i<5;i++)
    {
        static const uint8_t level[]={4,9,12,6,9};
        box(fb,8+3*i,16-level[i],2,level[i],f->focus);
    }
    ui_text_draw(fb,28,4,74,"DS  MUSIC",f->ink);
    for (int j=0;j<2;j++)
        for (int i=0;i<14;i++)
        {
            box(fb,100+4*i+j,6+6*j,2,2,f->rim);
            box(fb,100+4*i+j,8+6*j,2,1,f->shine);
        }
    // Recess and light catch along the lower edge of the display.
    box(fb,7,164,242,1,f->shine);
    box(fb,6,163,244,1,f->shine);
    box(fb,5,162,246,1,f->shine);
    box(fb,7,23,242,1,f->rim);
    box(fb,6,24,244,1,f->rim);
    box(fb,5,25,246,2,f->rim);
    box(fb,5,27,3,133,f->rim);
    box(fb,248,27,3,133,f->rim);
    box(fb,5,160,246,2,f->rim);
    box(fb,6,162,244,1,f->rim);
    box(fb,7,163,242,1,f->rim);
    box(fb,9,25,238,1,BLACK);
    box(fb,8,26,240,1,BLACK);
    box(fb,7,27,4,133,BLACK);
    box(fb,245,27,4,133,BLACK);
    box(fb,8,160,240,1,BLACK);
    box(fb,9,161,238,1,BLACK);
    soft(fb,9,27,238,133,f->lcd);
    box(fb,12,28,232,1,mix(f->dim,f->lcd,12));
    box(fb,13,48,230,1,f->dim);
    box(fb,13,102,230,1,f->dim);
    box(fb,13,125,230,1,f->dim);
    box(fb,0,168,256,1,f->rim);
    box(fb,0,169,256,1,f->shine);
    box(fb,0,191,256,1,f->rim);
}

// Jewel case. The reflective wedges come from 20 scanline lengths, not
// from scaled artwork. Constant memory even for files with very large covers.
static void album_disc(px *fb,int x,int y)
{
    static const uint8_t half[]={20,20,20,20,20,19,19,19,18,18,17,17,16,15,14,13,12,10,8,5};
    px rim=mix(f->lcd,f->lit,16), foil=mix(f->lit,f->white,21);
    soft(fb,x,y,49,46,rim);
    soft(fb,x+1,y+1,47,44,f->dim);
    box(fb,x+1,y+2,3,42,f->lcd);
    for (int j=0;j<40;j+=4) box(fb,x+2,y+3+j,1,2,rim);
    int cx=x+26,cy=y+23;
    for (int i=0;i<20;i++)
    {
        int w=half[i],a=i/3,b=i+1;
        if (b>w) b=w;
        if (a>w) a=w;
        for (int side=0;side<2;side++)
        {
            int line=cy+(side ? i : -i-1);
            box(fb,cx-w,line,2*w,1,foil);
            if (b>a) box(fb,cx+(side ? -b : a),line,b-a,1,f->white);
            if (w>b) box(fb,cx+(side ? b : -w),line,w-b,1,f->lit);
            if (i<10) box(fb,cx+(side ? w-4 : -w),line,4,1,rim);
        }
    }
    soft(fb,cx-7,cy-7,14,14,rim);
    soft(fb,cx-5,cy-5,10,10,f->lcd);
    soft(fb,cx-3,cy-3,6,6,f->dim);
    box(fb,x+2,y+1,44,1,mix(f->dim,f->white,20));
    box(fb,x+46,y+2,1,40,mix(f->dim,f->lcd,16));
}

static void track_info(px *fb,const ui_snapshot_t *s)
{
    char text[48];
    box(fb,64,30,179,17,f->lcd);
    if (!s->rate)
        label(fb,68,32,123,s->no_card ? "DLDI" : TR("음악 재생","Music player"),f->lit);
    else
    {
        unsigned hz=(unsigned)s->rate;
        snprintf(text,sizeof(text),"%s  %u.%u kHz",str_or(s->codec,""),hz/1000,(hz%1000)/100);
        label(fb,68,32,80,text,f->lit);
        // FLAC's file average includes pictures and padding. Show the
        // source depth instead, even when the cover dwarfs the audio.
        if (s->bits && s->codec && !strcmp(s->codec,"FLAC"))
        {
            snprintf(text,sizeof(text),"%ubit",(unsigned)s->bits);
            center(fb,149,32,34,text,f->lit);
        }
        else if (s->kbps)
        {
            snprintf(text,sizeof(text),"%uk",(unsigned)s->kbps);
            center(fb,149,32,34,text,f->lit);
        }
    }
    if (s->track_number || s->track_count)
    {
        snprintf(text,sizeof(text),"%u/%u",s->track_number,s->track_count);
        center(fb,184,32,59,text,f->white);
    }
    album_disc(fb,14,52);
    box(fb,65,50,178,50,f->lcd);
    if (s->no_card)
    {
        label(fb,71,53,170,TR("카드를 읽을 수 없어요","Storage unavailable"),f->white);
        label(fb,71,70,170,TR("런처의 DLDI 지원을","Check the DLDI driver"),f->lit);
        label(fb,71,86,170,TR("확인한 후 다시 켜세요","and restart DS Music."),f->lit);
        return;
    }
    bool empty=!s->title || !*s->title;
    label(fb,71,53,170,str_or(s->title,TR("음악을 선택하세요","Choose a track")),f->white);
    label(fb,71,70,170,empty ? TR("아래 목록에서 A로 선택","Press A in the list") :
          str_or(s->artist,TR("가수 정보 없음","Unknown artist")),f->lit);
    label(fb,71,86,170,empty ? TR("SELECT + Y   색상 변경","SELECT + Y   Color") :
          str_or(s->album,str_or(s->file,"")),mix(f->lit,f->white,15));
}

static void state_light(px *fb,const ui_snapshot_t *s)
{
    const char *state=TR("정지","STOP");
    if (s->state==UI_STATE_PLAYING) state=TR("재생","PLAY");
    if (s->state==UI_STATE_PAUSED) state=TR("일시정지","PAUSE");
    if (s->state==UI_STATE_BUFFERING) state=TR("읽는 중","READ");
    box(fb,12,30,52,17,f->lcd);
    soft(fb,13,31,51,15,f->lit);
    center(fb,13,33,51,state,f->lcd);
}

static bool counter(px *fb,const ui_snapshot_t *s,bool full)
{
    // Use fixed digit cells. A tenth-second tick usually moves only the
    // progress indicator, and long tracks can go many ticks between pixels.
    static unsigned previous_sec,previous_ms,previous_fill;
    static int end;
    unsigned sec=s->elapsed_ms/1000, len=s->duration_ms/1000;
    bool layout=full || s->duration_ms!=previous_ms || (sec>=3600)!=(previous_sec>=3600);
    bool redraw=layout || sec!=previous_sec;
    int start=sec>=3600 ? 90 : 65;
    if (layout)
    {
        char time[20];
        box(fb,13,104,230,20,f->lcd);
        if (!s->duration_ms) strcpy(time,"--:--");
        else if (len>=3600) snprintf(time,sizeof(time),"%u:%02u:%02u",len/3600,(len/60)%60,len%60);
        else snprintf(time,sizeof(time),"%u:%02u",len/60,len%60);
        end=240-ui_text_width(time);
        label(fb,end,108,243-end,time,f->white);
    }
    if (redraw)
    {
        int pos=14;
        if (!layout) box(fb,pos,106,start-pos-5,15,f->lcd);
        if (sec>=3600)
        {
            pair(fb,pos,106,(sec/3600)%100,f->white);
            pos=digital(fb,pos+20,106,-1,f->white);
        }
        pair(fb,pos,106,(sec/60)%60,f->white);
        digital(fb,pos+20,106,-1,f->white);
        pair(fb,pos+25,106,sec%60,f->white);
    }
    previous_sec=sec;
    previous_ms=s->duration_ms;
    int width=end-7-start;
    unsigned used=0;
    if (s->duration_ms)
    {
        uint32_t n=s->elapsed_ms, d=s->duration_ms;
        while (d>0x00ffffff) { d>>=1; n>>=1; }
        used=n>=d ? (unsigned)width-6 : n*(unsigned)(width-6)/d;
    }
    if (!layout && used==previous_fill) return redraw;
    previous_fill=used;
    box(fb,start,109,width,10,f->lcd);
    soft(fb,start,110,width,8,f->dim);
    if (s->duration_ms)
    {
        box(fb,start+2,112,used,4,f->lit);
        box(fb,start+2,112,used,1,f->white);
        box(fb,start+2+used,109,2,10,f->white);
    }
    return true;
}

static void stereo(px *fb,const ui_snapshot_t *s,bool full)
{
    static int old[2];
    if (full)
    {
        box(fb,13,130,167,25,f->lcd);
        label(fb,15,130,9,"L",f->lit);
        label(fb,15,142,9,"R",f->lit);
        box(fb,165,131,1,22,f->dim);
    }
    for (int channel=0;channel<2;channel++)
    {
        int v=channel ? s->meter_r : s->meter_l;
        if (v>UI_METER_MAX) v=UI_METER_MAX;
        int a=full ? 0 : v<old[channel] ? v : old[channel];
        int b=full ? UI_METER_MAX : v>old[channel] ? v : old[channel];
        for (int i=a;i<b;i++)
        {
            px color=i>=v ? f->dim : i>=29 ? f->hot : i>=24 ? f->mid : f->lit;
            px *p=fb+(133+channel*12)*UI_W+26+4*i;
            for (int j=0;j<6;j++,p+=UI_W) { p[0]=color; p[1]=color; p[2]=color; }
        }
        old[channel]=v;
    }
}

static void volume(px *fb,const ui_snapshot_t *s)
{
    unsigned vol=s->volume>31 ? 31 : s->volume;
    box(fb,180,128,62,28,f->lcd);
    symbol(fb,181,130,SPEAKER,f->lit);
    pair(fb,206,129,vol,f->white);
    for (int i=0;i<14;i++)
        box(fb,181+i*4,148,3,4,vol*14u>(unsigned)i*31u ? f->lit : f->dim);
}

static void strip(px *fb,const ui_snapshot_t *s)
{
    box(fb,0,170,256,21,f->body);
    if (s->scan_seen)
    {
        // A folder has no known total until the final read. Show an activity
        // light and a count, keeping the current song and transport in view.
        char value[12];
        snprintf(value,sizeof(value),"%lu",(unsigned long)s->scan_seen);
        soft(fb,3,171,250,18,f->lcd);
        for (int i=0;i<5;i++)
        {
            unsigned distance=(s->scan_seen/16+5-i)%5;
            px ink=distance==0 ? f->white : distance<=2 ? f->lit : f->dim;
            box(fb,11+i*5,176,3,8,ink);
        }
        label(fb,45,174,136,TR("목록 읽는 중","Reading folder"),f->white);
        int x=243-ui_text_width(value);
        label(fb,x,174,244-x,value,f->lit);
        return;
    }
    if (s->message && *s->message)
    {
        soft(fb,3,171,250,18,f->focus);
        center(fb,6,174,244,s->message,PAPER);
        return;
    }
    // These hints correspond to actual shortcuts, including while stopped.
    if (s->state==UI_STATE_STOPPED)
        center(fb,4,175,248,TR("A  열기     B  상위 폴더     START  재생","A  Open      B  Up      START  Play"),f->ink);
    else
    {
        symbol(fb,8,174,STAR,s->favorite ? f->key : mix(f->body,f->ink,15));
        label(fb,28,175,63,TR("즐겨찾기","Favorite"),f->ink);
        symbol(fb,93,174,MIX,s->shuffle ? f->key : mix(f->body,f->ink,15));
        label(fb,114,175,55,TR("섞기","Shuffle"),f->ink);
        symbol(fb,173,174,LOOP,s->repeat ? f->key : mix(f->body,f->ink,15));
        label(fb,193,175,60,s->repeat==UI_REPEAT_ONE ? TR("한 곡","One") :
              s->repeat ? TR("전체","All") : TR("반복 끔","Off"),f->ink);
    }
}

static void top_key(px *fb,int x,int icon,bool on,bool down)
{
    px base=down ? f->focus : on ? f->key : f->body;
    soft(fb,x+1,1,30,21,f->rim);
    soft(fb,x+2,2,28,19,base);
    box(fb,x+4,3,24,6,down ? f->focus : mix(base,PAPER,on ? 6 : 9));
    box(fb,x+4,19,24,1,mix(base,BLACK,5));
    symbol(fb,x+8,5+(int)down,icon,on || down ? PAPER : f->ink);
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
    px c=lit ? PAPER : mix(f->key,f->ink,8);
    switch (kind)
    {
        case UI_ROW_FOLDER:
            box(fb,x+1,y+5,13,6,lit ? P(0xf9dc86) : P(0xffdf6d));
            box(fb,x+2,y+3,5,2,P(0xffce58));
            symbol(fb,x,y,FOLDER,lit ? PAPER : P(0x986120));
            break;
        case UI_ROW_FAVORITES: symbol(fb,x,y,STAR,lit ? PAPER : P(0xd79713));break;
        case UI_ROW_SETTING:
        case UI_ROW_SETTINGS: symbol(fb,x,y,GEAR,lit ? PAPER : mix(f->ink,f->rim,12));break;
        case UI_ROW_INFO: symbol(fb,x,y,TAG,c);break;
        case UI_ROW_FLAC: symbol(fb,x,y,NOTE,lit ? PAPER : P(0x04917d));break;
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
        px ink=(lit || down) ? PAPER : f->ink;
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
            symbol(fb,end+2,y+4,SPEAKER,lit || down ? PAPER : f->focus);
        }
        if (r->flags&UI_ROWF_FAVORITE)
        {
            end-=19;
            symbol(fb,end+2,y+4,STAR,lit || down ? P(0xffde62) : P(0xca8709));
        }
        label(fb,30,y+5+(int)down,end-30,r->name,ink);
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
    static const char *const button[]={"L","START","R","Y","X"};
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
        px face=down ? f->focus : main ? f->key : f->body;
        px ink=down || main ? PAPER : f->ink;
        soft(fb,x,153,w,37,f->rim);
        soft(fb,x+1,y+1,w-2,34,face);
        box(fb,x+4,y+1,w-8,1,mix(face,PAPER,19));
        box(fb,x+2,y+2,w-4,10,mix(face,PAPER,down ? 2 : main ? 6 : 10));
        box(fb,x+2,y+12,w-4,5,mix(face,PAPER,down ? 1 : main ? 3 : 6));
        box(fb,x+3,y+33,w-6,1,mix(face,f->rim,14));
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
        center(fb,x,y+21,w,button[i],ink);
    }
}

int skin_palette_count(void)
{
    return (int)(sizeof(finishes)/sizeof(finishes[0]));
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

void skin_draw(const ui_snapshot_t *s,ui_target_t *t)
{
    const finish_t *now=&finishes[s->palette%skin_palette_count()];
    unsigned c=s->changed;
    if (f!=now || (c&UI_CHANGED_PALETTE)) c=UI_CHANGED_ALL;
    f=now;
    if (c==UI_CHANGED_ALL)
    {
        cabinet(t->top);
        mark(&t->top_dirty,0,192);
    }
    if (c&UI_CHANGED_CLOCK)
    {
        clock_battery(t->top,s);
        mark(&t->top_dirty,2,18);
    }
    if (c&UI_CHANGED_TRACK)
    {
        track_info(t->top,s);
        mark(&t->top_dirty,30,100);
    }
    if (c&UI_CHANGED_STATE)
    {
        state_light(t->top,s);
        mark(&t->top_dirty,30,47);
    }
    if (c&(UI_CHANGED_TRACK|UI_CHANGED_TIME))
    {
        if (counter(t->top,s,c==UI_CHANGED_ALL)) mark(&t->top_dirty,104,124);
    }
    if (c&UI_CHANGED_LEVEL)
    {
        stereo(t->top,s,c==UI_CHANGED_ALL);
        mark(&t->top_dirty,133,151);
    }
    if (c&UI_CHANGED_VOLUME)
    {
        volume(t->top,s);
        mark(&t->top_dirty,128,156);
    }
    if (c&(UI_CHANGED_MESSAGE|UI_CHANGED_STATE))
    {
        strip(t->top,s);
        mark(&t->top_dirty,170,191);
    }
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
