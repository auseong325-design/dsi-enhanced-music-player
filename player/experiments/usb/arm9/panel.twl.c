// USB starts before the filesystem. Use the built-in Korean and Latin
// fonts and draw only the parts of the meters that change.
#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "draw.h"
#include "pico.h"
#include "panel.h"

static void tile(int y,unsigned color,const char *key,const char *name,const char *hint)
{
    fill(1,11,y,234,33,EDGE);
    fill(1,10,y+1,236,31,EDGE);
    fill(1,11,y+1,234,31,TILE);
    fill(1,12,y+1,232,1,RGB(9,14,20));
    fill(1,14,y+4,49,24,PAPER);
    fill(1,15,y+4,47,1,color);
    label(1,21,y+10,42,key,color);
    label(1,70,y+3,170,name,INK);
    label(1,70,y+17,170,hint,MUTED);
}

void usb_menu_open(void)
{
    background(0,"DSi MUSIC    /    DSpico",CYAN);
    static const unsigned char levels[]={3,4,5,3,6,7,4,5,2,4,3,2};
    for (unsigned i=0;i<sizeof(levels);i++)
        for (int j=0;j<levels[i];j++) fill(0,171+6*i,52-4*j,4,3,j>4?CYAN:MINT);
    title(0,12,35,"DSi Music",INK);
    label(0,12,62,232,"MP3   /   FLAC       +       USB   48 kHz",MUTED);
    fill(0,12,85,232,1,EDGE);
    label(0,12,97,232,"SELECT    USB 선택 시간 늘리기",INK);
    label(0,12,114,232,"Hold SELECT for the USB menu",MUTED);
#ifdef MUSIC_WIFI
    label(0,12,146,232,"일반 재생 중   X > Y > A    Wi-Fi",MINT);
    label(0,12,163,232,"Wi-Fi in player    /    X > Y > A",MUTED);
#else
    label(0,12,146,232,"PC와 USB 데이터 케이블로 연결",MINT);
    label(0,12,163,232,"Connect DSpico to your PC.",MUTED);
#endif
    background(1,"길게 눌러 선택   /   Hold buttons or tile",CYAN);
    tile(27,CYAN,"A + X","DSi > PC   음악 보내기","본체 SD   /   Internal SD");
    tile(64,MINT,"A + Y","PC > DSi   스피커","SD 불필요   /   No SD needed");
    tile(101,AMBER,"A + R","카드 한 곡 > PC","Cart > PC    /    Max 10 MiB");
    tile(138,MINT,"B","일반 재생   /   Player","바로 시작   /   Start now");
}

unsigned usb_menu_touch(unsigned keys)
{
    if (!(keys&KEY_TOUCH)) return USB_CHOICE_NONE;
    touchPosition p;
    touchRead(&p);
    if (p.px<10 || p.px>=246 || p.py<27 || p.py>=171) return USB_CHOICE_NONE;
    unsigned y=p.py-27;
    return y%37<33 ? USB_CHOICE_SEND+y/37 : USB_CHOICE_NONE;
}

void usb_menu_draw(unsigned mode,unsigned hold,unsigned seconds)
{
    static unsigned last,sec;
    if (mode!=last && last) fill(1,13,21+last*37,233,2,TILE);
    if (hold)
        fill(1,13,21+mode*37,233*hold/15,2,mode==USB_CHOICE_RAM?AMBER:mode==USB_CHOICE_SEND?CYAN:MINT);
    last=mode;
    if (sec!=seconds)
    {
        char s[72];
        snprintf(s,sizeof(s),"일반 재생까지 %u초   /   Player in %us",seconds,seconds);
        fill(1,0,174,256,16,PAPER);
        label(1,12,175,232,s,MUTED);
        sec=seconds;
    }
}

void usb_menu_close(void)
{
    utext_clear(0);
    utext_clear(1);
}

static void meter(int y,unsigned peak)
{
    // A square-root scale gives quiet passages some space.
    for (unsigned i=0;i<24;i++)
    {
        unsigned lit=peak*576>(i*i)*32768;
        fill(0,34+(int)i*9,y,7,10,lit?(i>=22?AMBER:MINT):EDGE);
    }
}

void speaker_display(unsigned volume,bool muted,unsigned left,unsigned right,unsigned errors)
{
    static bool ready;
    static char previous[48];
    static unsigned last_volume=~0u,last_errors=~0u;
    if (!ready)
    {
        background(0,"DSi MUSIC   /   USB SPEAKER",MINT);
        title(0,12,34,"PC > DSi",INK);
        label(0,12,59,232,"48 kHz   /   16 bit   /   Stereo",MUTED);
        label(0,12,110,20,"L",MINT);
        label(0,12,129,20,"R",MINT);
        background(1,"스피커   /   OUTPUT",MINT);
        label(1,12,32,232,"PC 출력 장치   /   PC sound output",MUTED);
        title(1,12,50,"DSi Music Speaker",INK);
        label(1,12,124,232,"위 / 아래     음량   /   Up, Down",INK);
        label(1,12,142,232,"A               음소거   /   Mute",INK);
        label(1,12,164,232,"B 길게         종료   /   Hold to exit",MUTED);
        ready=true;
    }
    const char *status=pico_usb_diagnostics();
    if (strcmp(previous,status))
    {
        fill(0,10,79,236,22,TILE);
        label(0,16,84,224,status,pico_usb_state()==USB_LOST?AMBER:CYAN);
        snprintf(previous,sizeof(previous),"%s",status);
    }
    meter(111,left);
    meter(130,right);
    if (last_errors!=errors)
    {
        char text[48];
        snprintf(text,sizeof(text),"복구   /   Rebuffers   %u",errors);
        fill(0,12,158,232,16,PAPER);
        label(0,12,160,232,text,errors?AMBER:MUTED);
        last_errors=errors;
    }
    if (last_volume!=(volume+100*muted))
    {
        char text[48];
        snprintf(text,sizeof(text),"%s   %u%%",muted?"음소거   /   Muted":"음량   /   Volume",volume*5);
        fill(1,10,78,236,39,TILE);
        label(1,18,84,220,text,muted?AMBER:INK);
        for (unsigned i=0;i<20;i++)
            fill(1,19+11*i,103,9,7,i<volume&&!muted?MINT:EDGE);
        last_volume=volume+100*muted;
    }
}
