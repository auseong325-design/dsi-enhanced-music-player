#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "library.h"
#include "pages.h"
#include "settings.h"
#include "pocket.h"
#include "../../arm9/source/query.h"
#include "../../arm9/source/typing.h"

#define FILE_NAME SETTINGS_DIR "/pocket.bin"
typedef struct { uint32_t key,key2,last,mark; } place_t;
typedef struct {
    uint32_t magic,serial;
    uint8_t style,scope,next,quiet;     // quiet: no sound at the start
    place_t places[24];
    uint32_t sum;
} options_t;
_Static_assert(sizeof(options_t)<512,"one independent sector per copy");
static options_t opts;
static bool dirty;
static int slot=-1,reading=-1;
bool slides;
uint8_t saver,visual,start_quiet;
uint8_t levels[16];
static uint32_t slide_due;

static uint32_t checksum(const void *data,unsigned n)
{
    const uint8_t *p=data;
    uint32_t h=2166136261u;
    while (n--) h=(h^*p++)*16777619;
    return h;
}

void pocket_load(void)
{
    FILE *fp=fopen(FILE_NAME,"rb");
    if (fp)
    {
        options_t item;
        for (int i=0;i<2;i++)
            if (!fseek(fp,i*512,SEEK_SET) && fread(&item,1,sizeof(item),fp)==sizeof(item) &&
                item.magic==0x31534d44 && item.style<=3 && item.scope<2 && item.next<24 &&
                checksum(&item,offsetof(options_t,sum))==item.sum &&
                (slot<0 || (int32_t)(item.serial-opts.serial)>0))
            {
                opts=item;
                slot=i;
            }
        fclose(fp);
    }
    saver=opts.style;
    visual=opts.scope;
    start_quiet=opts.quiet==1;
}

static void save_place(void)
{
    if (reading<0 || page.mode!=VIEW_BOOK) return;
    place_t *p=opts.places+reading;
    if (p->last!=page.page+1) { p->last=page.page+1; dirty=true; }
}

bool pocket_save(void)
{
    save_place();
    if (!dirty) return true;
    if (!settings_dir()) return false;
    opts.magic=0x31534d44;
    opts.style=saver;
    opts.scope=visual;
    opts.quiet=start_quiet;
    opts.serial++;
    opts.sum=checksum(&opts,offsetof(options_t,sum));
    static uint8_t sector[512] __attribute__((aligned(32)));
    memcpy(sector,&opts,sizeof(opts));
    FILE *fp=fopen(FILE_NAME,"r+b");
    if (!fp) fp=fopen(FILE_NAME,"wb");
    if (!fp) return false;
    int next=slot==0 ? 1 : 0;
    bool ok=!fseek(fp,next*512,SEEK_SET) && fwrite(sector,1,512,fp)==512;
    if (fclose(fp)) ok=false;
    if (ok) { slot=next; dirty=false; }
    return ok;
}

void pocket_book(const char *path)
{
    uint32_t key=checksum(path,strlen(path)), key2=5381;
    for (const uint8_t *p=(const uint8_t *)path;*p;p++) key2=key2*33+*p;
    for (int i=0;i<24;i++)
        if (opts.places[i].key==key && opts.places[i].key2==key2) { reading=i; break; }
    if (reading<0)
    {
        reading=opts.next;
        opts.next=(opts.next+1)%24;
        opts.places[reading]=(place_t){key,key2,0,0};
        dirty=true;
    }
    place_t p=opts.places[reading];
    if (p.last && p.last<=page.pages) pages_turn(p.last-1);
    page.bookmark=p.mark<=page.pages ? p.mark : 0;
}

void pocket_mark(bool recall)
{
    if (reading<0) return;
    if (recall)
    {
        if (page.bookmark) pages_turn(page.bookmark-1-page.page);
        return;
    }
    page.bookmark=page.bookmark==page.page+1 ? 0 : page.page+1;
    opts.places[reading].mark=page.bookmark;
    dirty=true;
}

void pocket_visual(void) { visual^=1; dirty=true; }
void pocket_start(void) { start_quiet^=1; dirty=true; }
void pocket_saver(void) { saver=(saver+1)%4; dirty=true; }
void pocket_slides(void) { slides=!slides; slide_due=0; }

static uint16_t *results;
static char term[97];
static int found,cursor,layout;
static type_edit_t editor;

void pocket_leave(void)
{
    save_place();
    reading=-1;
    slides=false;
    free(results);
    results=NULL;
}

static const char *const keys[2][40]={
    {"1","2","3","4","5","6","7","8","9","0",
     "ㅂ","ㅈ","ㄷ","ㄱ","ㅅ","ㅛ","ㅕ","ㅑ","ㅐ","ㅔ",
     "ㅁ","ㄴ","ㅇ","ㄹ","ㅎ","ㅗ","ㅓ","ㅏ","ㅣ"," ",
     "ㅋ","ㅌ","ㅊ","ㅍ","ㅠ","ㅜ","ㅡ","ㄲ","ㅆ","↑"},
    {"1","2","3","4","5","6","7","8","9","0",
     "Q","W","E","R","T","Y","U","I","O","P",
     "A","S","D","F","G","H","J","K","L"," ",
     "Z","X","C","V","B","N","M","-","_","."}
};

static void match_rows(void)
{
    int top=cursor>3 ? cursor-3 : 0;
    if (top>found-7) top=found>7 ? found-7 : 0;
    page.option=layout;
    page.length[1]=editor.caret;
    page.name=term;
    page.page=cursor;
    page.pages=found;
    page.length[0]=top;
    memcpy(page.keys,keys[layout&1],sizeof(page.keys));
    if (layout==2)
    {
        static const char *const shifted[]={"ㅃ","ㅉ","ㄸ","ㄲ","ㅆ","ㅛ","ㅕ","ㅑ","ㅒ","ㅖ"};
        memcpy(page.keys+10,shifted,sizeof(shifted));
    }
    for (int i=0;i<7;i++)
    {
        const char *name=i+top<found ? lib.entries[results[i+top]].name : "";
        const char *base=strrchr(name,'/');
        page.line[i]=base ? base+1 : name;
    }
}

static void search(void)
{
    music_query_t query={0};
    bool valid=editor.composing ? music_query_live(&query,term) : music_query(&query,term);
    cursor=found=0;
    for (int i=0;i<lib.count;i++)
    {
        if (!(i&31)) pages_service();
        const char *name=lib.entries[i].name;
        if (!lib.entries[i].dir && decoder_supported(name) &&
            (!*term || (valid && music_match(&query,name)))) results[found++]=i;
    }
    match_rows();
}

int pocket_search(void)
{
    if (lib.kind==LIST_SETTINGS) return 0;
    pages_close();
    results=malloc(sizeof(*results)*(lib.count+1));
    if (!results) return 0;
    term[0]=0;
    editor=(type_edit_t){term,sizeof(term),0,false};
    layout=settings.english;
    page.mode=VIEW_FIND;
    search();
    return 1;
}

// -1 stays in search, -2 closes, otherwise return the original browser row.
int pocket_key(unsigned down,unsigned repeat,int x,int y)
{
    if (y>=156) down|=x<64 ? KEY_X : x<128 ? KEY_Y : x<192 ? KEY_B : KEY_A;
    if (down&KEY_B) return -2;
    if ((down&KEY_A) && found) return results[cursor]+lib.virt;
    if (down&KEY_X) { layout=(layout&1)^1; type_commit(&editor); search(); }
    if (down&KEY_L) type_step(&editor,-1);
    if (down&KEY_R) type_step(&editor,1);
    if ((down&KEY_Y) && type_erase(&editor)) search();
    if (x>=3 && x<253 && y>=32 && y<156)
    {
        int k=(y-32)/31*10+(x-3)/25;
        if (k==39 && layout!=1) layout^=2;
        else if (type_put(&editor,page.keys[k]))
        {
            layout&=1;
            search();
        }
    }
    if (repeat&KEY_UP) cursor--;
    if (repeat&KEY_DOWN) cursor++;
    if (repeat&KEY_LEFT) cursor-=7;
    if (repeat&KEY_RIGHT) cursor+=7;
    if (cursor>=found) cursor=found-1;
    if (cursor<0) cursor=0;
    match_rows();
    return -1;
}

bool pocket_step(uint32_t t)
{
    if (!slides || page.mode!=VIEW_PHOTO || lib.count<=0) return false;
    if (!slide_due) slide_due=t+5000;
    if ((int32_t)(t-slide_due)<0) return false;
    static char path[512];
    for (int i=1;i<=lib.count;i++)
    {
        int e=(lib.cursor-lib.virt+i+lib.count)%lib.count;
        if (lib_row_kind(e+lib.virt)!=UI_ROW_PHOTO) continue;
        snprintf(path,sizeof(path),"%s%s",lib.cwd,lib.entries[e].name);
        if (pages_open(path,UI_ROW_PHOTO))
        {
            lib_set_cursor(e+lib.virt);
            slides=true;
            slide_due=t+5000;
        }
        return true;
    }
    slides=false;
    return false;
}

// Fixed-point Goertzel bins on the audible ring, below the cost of decoding
// another audio block. Keep the display in phase with actual playback.
void pocket_spectrum(const int16_t *lr)
{
    static const int16_t coeff[16]={32758,32729,32679,32610,32522,32286,31972,31357,
                                   30274,28106,24279,18205,11039,3212,-9512,-20788};
    for (int k=0;k<16;k++)
    {
        int32_t a=0,b=0;
        if (lr)
            for (int i=0;i<256;i++)
            {
                int sample=(lr[i*2]+lr[i*2+1])>>9;
                int32_t v=sample+(int32_t)(((int64_t)coeff[k]*a)>>14)-b;
                b=a; a=v;
            }
        int64_t power=(int64_t)a*a+(int64_t)b*b-(((int64_t)coeff[k]*a*b)>>14);
        int target=power>0 ? (64-__builtin_clzll(power))*2-12 : 0;
        if (target>30) target=30;
        levels[k]=target>levels[k] ? target : levels[k]>1 ? levels[k]-2 : 0;
    }
}
