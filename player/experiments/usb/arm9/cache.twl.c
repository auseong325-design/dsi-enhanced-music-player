// TWL-only. Slot-1 must never serve DLDI reads while ARM7 owns the USB endpoints.
// Select and validate a single song, close every file, then hand off once.
#include <nds.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "audio_out.h"
#include "draw.h"
#include "pico.h"
#include "player.h"
#include "resampler.h"
#include "ui.h"

enum { LIMIT=10*1024*1024, BLOCK=32768, ROWS=8 };
static browser_t list,single;
static entry_t one;
static char selected[512];
static now_playing_t np;

static void filter_songs(void)
{
    int n=0;
    for (int i=0;i<list.count;i++)
    {
        entry_t e=list.entries[i];
        if (e.dir || decoder_supported(e.name)) list.entries[n++]=e;
    }
    list.count=n;
    if (list.cursor>=n) list.cursor=n?n-1:0;
}

static void show_list(const char *message)
{
    char s[64];
    background(0,"DSi MUSIC   /   CART > PC",AMBER);
    title(0,12,33,"한 곡 담기   /   Load one",INK);
    label(0,12,59,232,"MP3   /   FLAC       Max 10 MiB",MUTED);
    label(0,12,81,232,list.cwd,CYAN);
    fill(0,10,102,236,24,TILE);
    label(0,16,108,224,list.count?list.entries[list.cursor].name:"-",INK);
    label(0,12,138,232,message?message:"메모리에 담은 뒤 USB를 켭니다.",message?AMBER:INK);
    label(0,12,164,232,"Left, Right   페이지   /   Page",MUTED);
    snprintf(s,sizeof(s),"DSpico   /   %d of %d",list.count?list.cursor+1:0,list.count);
    background(1,s,AMBER);
    list.top=list.cursor/ROWS*ROWS;
    if (!list.count) label(1,12,39,232,"음악 없음   /   Empty",MUTED);
    for (int i=0;i<ROWS && list.top+i<list.count;i++)
    {
        const entry_t *e=&list.entries[list.top+i];
        bool sel=list.top+i==list.cursor;
        int y=27+i*17;
        if (sel) fill(1,9,y,238,17,TILE);
        label(1,12,y+2,12,sel?">":"",AMBER);
        label(1,26,y+2,215,e->name,e->dir?CYAN:sel?INK:MUTED);
    }
    label(1,12,171,232,"A   선택 / Open       B   뒤로 / Back",MUTED);
}

static const char *load_song(void)
{
    int n=snprintf(selected,sizeof(selected),"%s%s",list.cwd,list.entries[list.cursor].name);
    if (n<0 || (size_t)n>=sizeof(selected)) return "경로가 깁니다   /   Long path";
    int fd=open(selected,O_RDONLY);
    const char *failure="읽기 실패   /   Read error";
    if (fd<0) return failure;
    struct stat st;
    off_t size=!fstat(fd,&st) && st.st_size>0?st.st_size:lseek(fd,0,SEEK_END);
    if (size<=0 || size>LIMIT || lseek(fd,0,SEEK_SET)!=0)
    {
        close(fd);
        return size>LIMIT?"10 MiB 초과   /   Too large":failure;
    }
    // Every storage request is a sector multiple, including the short read at EOF.
    uint8_t *data=aligned_alloc(32,((size_t)size+BLOCK-1)&~(BLOCK-1));
    if (!data)
    {
        close(fd);
        return "메모리 부족   /   Out of memory";
    }
    fill(0,8,132,240,55,PAPER);
    label(0,12,138,232,"읽는 중   /   Loading     B   취소",INK);
    fill(0,12,164,232,6,EDGE);
    off_t pos=0;
    while (pos<size)
    {
        scanKeys();
        if (keysHeld()&KEY_B) { failure="취소   /   Cancelled"; break; }
        ssize_t got=read(fd,data+pos,BLOCK);
        if (got!=(size-pos>BLOCK?BLOCK:size-pos)) break;
        pos+=got;
        fill(0,12,164,(int)pos*232/(int)size,6,AMBER);
    }
    if (close(fd) || pos!=size)
    {
        free(data);
        return failure;
    }
    decoder_cache_only(selected,data,(long)size);
    char err[64];
    decoder_t *probe=decoder_open(selected,&np.info,err,sizeof(err));
    bool ok=probe && resampler_find(np.info.rate) && decoder_prime(probe,np.info.channels);
    decoder_close(probe);
    if (!ok)
    {
        decoder_cache_only(NULL,NULL,0);
        free(data);
        return "지원 불가   /   Cannot decode";
    }
    strcpy(single.cwd,list.cwd);
    one.name=selected+strlen(single.cwd);
    single.entries=&one;
    single.count=1;
    return NULL;
}

bool pico_cache_pick(void)
{
    ui_repaint();
    if (!browser_open(&list,"fat:/music/") && !browser_open(&list,"fat:/"))
    {
        show_list("카드 없음   /   No cart SD");
        for (int i=0;i<120;i++) swiWaitForVBlank();
        ui_repaint();
        return false;
    }
    filter_songs();
    keysSetRepeat(18,4);
    scanKeys();
    show_list(NULL);
    for (;;)
    {
        swiWaitForVBlank();
        scanKeys();
        if (keysHeld()&KEY_LID) continue;
        unsigned down=keysDown(),rep=keysDownRepeat()|down;
        const char *message=NULL;
        int cursor=list.cursor;
        if (rep&KEY_UP) cursor--;
        if (rep&KEY_DOWN) cursor++;
        if (rep&KEY_LEFT) cursor-=ROWS;
        if (rep&KEY_RIGHT) cursor+=ROWS;
        if (down&KEY_TOUCH)
        {
            touchPosition p;
            touchRead(&p);
            if (p.py>=27 && p.py<27+ROWS*17)
            {
                int row=list.top+(p.py-27)/17;
                if (row<list.count)
                {
                    if (row==cursor) down|=KEY_A;
                    cursor=row;
                }
            }
        }
        if (down&KEY_B)
        {
            if (!strcmp(list.cwd,"fat:/")) break;
            browser_up(&list);
            filter_songs();
        }
        else if ((down&KEY_A) && list.count)
        {
            if (list.entries[list.cursor].dir)
            {
                if (browser_enter(&list)) filter_songs();
                else message="열기 실패   /   Cannot open";
            }
            else if (!(message=load_song()))
            {
                browser_close(&list);
                ui_repaint();
                return true;
            }
        }
        else
        {
            if (cursor>=list.count) cursor=list.count-1;
            if (cursor<0) cursor=0;
            if (cursor==list.cursor) continue;
            list.cursor=cursor;
        }
        show_list(message);
    }
    browser_close(&list);
    ui_repaint();
    return false;
}

static void display(unsigned volume)
{
    player_now(&np);
    char s[80];
    unsigned t=np.pos_ms/1000,len=np.len_ms/1000;
    fill(0,10,77,236,24,TILE);
    label(0,16,83,224,pico_usb_diagnostics(),pico_usb_state()==USB_LOST?AMBER:CYAN);
    fill(0,10,109,236,77,PAPER);
    snprintf(s,sizeof(s),"%s     %u:%02u   /   %u:%02u",
             np.state==PS_PLAYING?"재생 / Play":np.state==PS_PAUSED?"대기 / Paused":"끝 / End",
             t/60,t%60,len/60,len%60);
    label(0,12,112,232,np.error?np.error:s,np.error?AMBER:INK);
    fill(0,12,134,232,4,EDGE);
    if (len) fill(0,12,134,t<len?232*t/len:232,4,AMBER);
    snprintf(s,sizeof(s),"VOL   %u%%        %s",volume*5,
             player_get_repeat()==REPEAT_ONE?"반복 / Repeat":"한 번 / Once");
    label(0,12,155,232,s,MUTED);
}

void pico_cache_run(void)
{
    if (!player_open_folder(&single,0,0,true)) ui_fatal("Cannot start song.");
    player_set_repeat(REPEAT_OFF);
    pico_usb_connect();
    background(0,"DSi MUSIC   /   CART > PC",AMBER);
    title(0,12,33,one.name,INK);
    label(0,12,57,232,"USB   /   48 kHz   /   16 bit   /   Stereo",MUTED);
    background(1,"한 곡 재생   /   BUFFERED TRACK",AMBER);
    label(1,12,33,232,"PC에서 모니터를 시작하세요.",CYAN);
    label(1,12,49,232,"Start the monitor on your PC.",MUTED);
    label(1,12,77,232,"A               재생   /   Play, Pause",INK);
    label(1,12,96,232,"Up, Down     음량   /   Volume",INK);
    label(1,12,115,232,"Left, Right   이동   /   Seek 10 s",INK);
    label(1,12,134,232,"X               반복   /   Repeat",INK);
    label(1,12,164,232,"B 길게         종료   /   Hold to exit",MUTED);
    unsigned hold=0,step=0,volume=20;
    scanKeys();
    for (;;)
    {
        uint32_t begin=cpuGetTiming();
        while (cpuGetTiming()-begin<33513982u/75 && player_pump()) {}
        swiWaitForVBlank();
        pico_usb_poll();
        player_tick();
        scanKeys();
        if (keysHeld()&KEY_LID) { hold=0; continue; }
        unsigned down=keysDown(),rep=keysDownRepeat()|down;
        hold=(keysHeld()&KEY_B)?hold+1:0;
        if (hold>=36) break;
        if (down&KEY_A) player_toggle_pause();
        if (down&KEY_X) player_set_repeat(player_get_repeat()==REPEAT_ONE?REPEAT_OFF:REPEAT_ONE);
        if (down&KEY_LEFT) player_seek_relative(-10);
        if (down&KEY_RIGHT) player_seek_relative(10);
        if ((rep&KEY_UP) && volume<20) volume++;
        if ((rep&KEY_DOWN) && volume) volume--;
        if (rep&(KEY_UP|KEY_DOWN)) audio_set_gain((volume*32768u+10)/20);
        if (step++%10==0 || rep) display(volume);
    }
    audio_flush();
}
