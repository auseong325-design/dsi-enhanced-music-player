// The screens of a console that is the speaker of a PC: the pages of
// pc_ui.inc, the PC's song in the place of the player's own, the keys that go
// to the PC, and the drawer next to it, also from the cartridge the PC has
// taken; then the same page as the remote control of a PC over Wi-Fi. The
// session and the link are scripted here (test_usb_session.c tests the first),
// the song and what the player makes of it are the real ones.
#define main ui_main
#define pc_input scripted_input
#include "test_ui.c"
#undef pc_input
#undef main
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <sys/stat.h>
#include "cardtest.h"
#include "eq.h"
#include "notes.h"
#include "pc_desk.h"
#include "pico.h"
#include "song.h"
#include "song_link.h"
#include "studio/files.h"
#include "studio/studio.h"
#include "usb/pc_app.h"

enum { PREF_X_TEST=82 };         // of ui_prefs.inc
bool desk_ringing(void);
static bool desk_rings(void) { return desk_ringing(); }

// ---- the session ----
static usb_view_t usb;
static struct { unsigned keys, down, seeks, seek, aims, tunes, pumps; int aim, volume; } got;
const usb_view_t *pico_usb_view(void) { return &usb; }
unsigned pico_usb_state(void) { return usb.state; }
bool pico_usb_present(void) { return true; }
bool pico_usb_reserved(void) { return usb.step!=USB_STEP_MENU; }
bool pico_usb_busy(void) { return usb.step!=USB_STEP_MENU; }
bool pico_usb_speaker(void) { return usb.kind==USB_KIND_SPEAKER && (usb.step==USB_STEP_LIVE || usb.step==USB_STEP_STARTING); }
bool pico_usb_resting(void) { return false; }
bool pico_usb_meter(void) { return usb.linked && usb.step==USB_STEP_LIVE; }
void pico_usb_open(void) {}
uint32_t pico_usb_touch(int x,int y) { (void)x; (void)y; return 0; }
void pico_usb_pump(void) { got.pumps++; }
void pico_usb_poll(void) { pico_usb_attend(); }
void pico_usb_stop(void) {}
const char *pico_usb_diagnostics(void) { return ""; }
bool pico_usb_key(unsigned keys) { got.keys|=keys; return true; }
void pico_usb_volume(int steps) { got.volume+=steps; }
void pico_usb_mute(void) { usb.muted=!usb.muted; }
void pico_usb_aim(int percent) { got.aims++; got.aim=percent; if (percent>=0) usb.percent=(uint8_t)percent; }
bool pico_usb_seek(uint32_t ms) { got.seeks++; got.seek=ms; return pc_song_say(SAY_SEEK,ms); }
void pico_usb_input(uint32_t down,uint32_t rep) { (void)rep; got.down|=down; if (down&KEY_A) usb.muted=!usb.muted; }
void pico_usb_tune(void)
{
    uint8_t sound;
    app_usb_sound(&sound);
    usb.sound=sound;
    usb.quick=app_usb_memory()&USB_PREF_QUICK;
    got.tunes++;
}
// What the panel of the link does with X (pc_link.twl.c).
void pc_input(uint32_t down,uint32_t rep)
{
    (void)rep;
    link_inputs++;
    got.down|=down;
    if ((down&KEY_X) && pc_desk_offered()) pc_desk_remote(true);
}
size_t __sanitizer_get_current_allocated_bytes(void);
void __sanitizer_print_stack_trace(void);
static bool linked;
bool song_link_on(void) { return linked; }

// ---- the card, which is not there while the PC has the cartridge ----
static volatile bool looking;               // the test itself wants to know
static void on_card(const char *path)
{
    if (looking || !pico_usb_shut() || strncmp(path,config_root(),4)) return;
    printf("%s was wanted while the PC has the cartridge\n",path);
    __sanitizer_print_stack_trace();
    abort();
}
FILE *__real_fopen(const char *p,const char *how);
FILE *__wrap_fopen(const char *p,const char *how) { on_card(p); return __real_fopen(p,how); }
int __real_open(const char *p,int flags,...);
int __wrap_open(const char *p,int flags,...)
{
    va_list v;
    va_start(v,flags);
    const int mode=flags&O_CREAT?va_arg(v,int):0;
    va_end(v);
    on_card(p);
    return __real_open(p,flags,mode);
}
int __real_stat(const char *p,struct stat *s);
int __wrap_stat(const char *p,struct stat *s) { on_card(p); return __real_stat(p,s); }
int __real_access(const char *p,int how);
int __wrap_access(const char *p,int how) { on_card(p); return __real_access(p,how); }
DIR *__real_opendir(const char *p);
DIR *__wrap_opendir(const char *p) { on_card(p); return __real_opendir(p); }
int __real_mkdir(const char *p,mode_t mode);
int __wrap_mkdir(const char *p,mode_t mode) { on_card(p); return __real_mkdir(p,mode); }
int __real_rename(const char *a,const char *b);
static bool refusing;                       // a card that takes no new note
int __wrap_rename(const char *a,const char *b)
{
    on_card(a); on_card(b);
    if (refusing && (strstr(b,".txt") || strstr(b,".png"))) { errno=EIO; return -1; }
    return __real_rename(a,b);
}
int __real_unlink(const char *p);
int __wrap_unlink(const char *p) { on_card(p); return __real_unlink(p); }
int __real_remove(const char *p);
int __wrap_remove(const char *p) { on_card(p); return __real_remove(p); }

// ---- the PC ----
static app_t app;
static uint32_t pc_ms;          // of 4
static bool pc_there;
static void talk(unsigned turns)
{
    while (turns--)
    {
        uint8_t r[64],l[MAIL_OUT];
        // It is heard of every five seconds.
        if (pc_there && pc_ms%5000==0) app_hello(&app);
        if (app_piece(&app,r)) pc_song_take(r+1);
        pc_song_tick(4);
        while (pc_song_letter(l)) app_told(&app,l);
        pc_ms+=4;
    }
}
static void pc_plays(bool playing,bool lyrics,bool timed)
{
    static uint8_t b[4000];
    unsigned n=0;
    pc_there=true;
    app_hello(&app);
    talk(20);
    app_song(&app,"수평선 너머로 Beyond","Blue Notes 밴드","여름 바다","Web player");
    app_state(&app,playing?PC_PLAYING:PC_PAUSED,PC_CAN_SEEK|PC_CAN_NEXT|PC_CAN_PREVIOUS|PC_CAN_PAUSE,72000,215000);
    talk(200);
    static const char *const words[]={"바람이 부는 길 위에","천천히 걸어가 볼까","A long way from the harbour","파도 소리만 남은 밤","다시 아침이 오면"};
    if (lyrics) for (unsigned i=0;i<40;i++) n+=app_line(b+n,timed?i*6000:0xffffffffu,words[i%5]);
    app_put(&app,APP_LYRICS,b,n);
    talk(200);
    app_cover(&app,3);
    talk(1600);
    assert(pc_song() && pc_song()->known);
}
static void pc_quiet(void) { pc_there=false; pc_song_close(); app=(app_t){0}; assert(pc_song_open(pico_usb_keeps())); }

static void live(unsigned state)
{
    usb=(usb_view_t){.step=USB_STEP_LIVE,.kind=USB_KIND_SPEAKER,.state=state,.percent=64,.present=true,.remote=USB_REMOTE_SONG,
                     .linked=true,.ready=true,.app=true,.sounding=state==USB_STREAM,.heard=true,.revision=usb.revision+1};
    pico_usb_tune();
}
// Something to hear for the analyzer.
static void sing(void)
{
    static uint32_t phase;
    for (int i=0;i<PCM_FIFO_FRAMES;i++,phase++)
    {
        const int v=(int)(phase*347%400)*28-5600+(int)(phase*37%256)*40-5120+(phase*5%97<48?3000:-3000);
        sample_window[2*i]=(int16_t)v;
        sample_window[2*i+1]=(int16_t)(v/3);
    }
    written=played+2400;
}
static void step(unsigned down,unsigned held,unsigned up)
{
    talk(4);
    pico_usb_poll();
    script_frame(down,held,up,down);
}
static void frames(int n) { while (n--) step(0,0,0); }
static void key(unsigned k) { memset(&got,0,sizeof(got)); step(k,k,0); step(0,0,k); talk(1); }
static void stroke_to(int x0,int y0,int x1,int y1)
{
    memset(&got,0,sizeof(got));
    test_touch=(touchPosition){x0,y0};
    step(KEY_TOUCH,KEY_TOUCH,0);
    for (int i=1;i<=8;i++)
    {
        test_touch=(touchPosition){x0+(x1-x0)*i/8,y0+(y1-y0)*i/8};
        step(0,KEY_TOUCH,0);
    }
    step(0,0,KEY_TOUCH);
    talk(1);        // the letter leaves
}
static void touch(int x,int y) { stroke_to(x,y,x,y); }
static void send_note(unsigned color,const char *text)
{
    char b[402]={(char)color,0};
    strcpy(b+2,text);
    app_put(&app,APP_NOTE,b,(unsigned)strlen(text)+2);
    talk(60);
    frames(2);      // and the answer
}
static void look(const char *id,int lang,const char *what)
{
    char name[80];
    frames(4);
    snprintf(name,sizeof(name),"%s-%c-%s",id,lang?'e':'k',what);
    snapshot(name);
}

// ---- pictures of everything ----
static void pictures(const char *only)
{
    static const char *const few[]={"crystal","matte","matrix","berry","metro","tape","ion"};
    for (int t=0;t<skin_count();t++)
    {
        const char *id=skin_id(t);
        bool main=false;
        for (unsigned i=0;i<sizeof(few)/sizeof(*few);i++) main|=!strcmp(id,few[i]);
        if (only && strcmp(only,"all") && strcmp(only,id)) continue;
        if (!only && !main) continue;
        app_do(ACT_THEME,t);
        for (int lang=0;lang<2;lang++)
        {
            app_do(ACT_LANGUAGE,lang);
            app_do(ACT_TOP_VIEW,0);
            ui_repaint();
            live(USB_STREAM);
            pc_quiet();
            look(id,lang,"1clock");
            pc_plays(true,true,true);
            usb.errors=lang?3:0;
            look(id,lang,"2song");
            app_do(ACT_TOP_VIEW,1);
            pc_plays(false,true,true);
            look(id,lang,"3lyrics");
            app_do(ACT_TOP_VIEW,0);
            touch(90,170);
            app_usb_choose(4|2<<4);
            look(id,lang,"4sound");
            press(KEY_B);
            send_note(lang?2:0,lang?"Milk and bread on the way home.\nCall the shop before six about the blue lamp in the window":
                      "돌아오는 길에 우유 두 개와 식빵, 그리고 건전지 사 오기\n여섯 시 전에 전화하기");
            look(id,lang,"5memo");
            press(KEY_A);
            usb.step=USB_STEP_MENU;
            usb.kind=USB_KIND_NONE;
            usb.row=2;
            usb.linked=false;
            for (unsigned r=0;r<3;r++)
            {
                usb.remote=(uint8_t)r;
                usb.revision++;
                look(id,lang,r==0?"6off":r==1?"7keys":"8info");
            }
            app_usb_choose(0);
        }
        frames(1);
    }
    app_do(ACT_LANGUAGE,0);
}

// ---- what the keys do, and what stays closed ----
static bool there(const char *path)
{
    char full[128];
    snprintf(full,sizeof(full),"%s%s",config_root(),path);
    looking=true;
    const bool yes=!access(full,F_OK);
    looking=false;
    return yes;
}

static struct timespec saved_at(const char *path)
{
    char full[128];
    struct stat st;
    snprintf(full,sizeof(full),"%s%s",config_root(),path);
    looking=true;
    assert(!stat(full,&st));
    looking=false;
    return st.st_mtim;
}

bool go(int page,const char *arg);      // studio/shell.h
void prefs_changed(void);
void clock_now(int *y,int *m,int *d,int *h,int *min,int *s);

// The session begins and ends as session.twl.c does it.
static void connect_pc(void)
{
    usb=(usb_view_t){.step=USB_STEP_LOADING,.kind=USB_KIND_SPEAKER,.present=true,.revision=usb.revision+1};
    // The gate is open meanwhile.
    usb.step=USB_STEP_MENU;
    int n=0;
    while (pico_usb_pack()) { frames(1); assert(++n<3000); }
    live(USB_STREAM);
    frames(2);
}
static void release_pc(void)
{
    usb=(usb_view_t){.step=USB_STEP_MENU,.note=USB_NOTE_RELEASED,.present=true,.revision=usb.revision+1};
    pico_usb_unpack();
    frames(2);
}

static void the_page(bool sd)
{
    connect_pc();
    pc_quiet();
    frames(4);
    assert(m.pc && !m.np.valid && m.mode==MODE_PLAYER && !studio_song_notes());
    // Nobody tells a song: the media keys, and no place to go to.
    touch(44,106); assert(got.keys==USB_KEY_PREV);
    touch(128,106); assert(got.keys==USB_KEY_PLAY);
    touch(212,106); assert(got.keys==USB_KEY_NEXT);
    stroke_to(60,46,200,46); assert(!got.seeks && !got.keys);
    pc_plays(true,true,true);
    frames(4);
    assert(m.np.valid && !strcmp(m.np.info.tags.title,"수평선 너머로 Beyond") && m.np.len_ms==215000 && m.np.state==PS_PLAYING);
    assert(media_np_ok && media_lyr_ok && media_lyr.count==40);
    stroke_to(60,46,128,46);
    assert(got.seeks==1 && got.seek>=215000u*116/232-400 && got.seek<=215000u*116/232+400);
    assert(m.np.pos_ms>=got.seek && m.np.pos_ms<got.seek+2000);        // at once, not after an answer
    // The volume follows the stylus to both ends.
    stroke_to(100,144,192,144); assert(got.aim==100 && got.aims>=8 && usb.percent==100);
    stroke_to(140,144,20,144); assert(got.aim==0);
    stroke_to(140,144,98,144); assert(got.aim==50 && !got.keys && !got.seeks);
    usb.muted=true;
    touch(120,144); assert(!usb.muted);
    // What the page does not use goes to the session, B asks for the end.
    key(KEY_L); assert(got.down&KEY_L);
    key(KEY_START); assert(got.down&KEY_START);
    touch(40,170); assert(got.down&KEY_A && usb.muted);
    key(KEY_A); assert(!usb.muted);
    touch(225,170); assert(got.down&KEY_B);
    // Upper views: cover, lyrics, analyzer; nothing is decoded here to look into.
    for (int i=0;i<6;i++) { key(KEY_Y); assert(m.top_view!=2 && !(got.down&KEY_Y)); }
    app_do(ACT_TOP_VIEW,0);
    // The sheet with the sound.
    app_usb_choose(0);
    touch(90,170);
    touch(PREF_X_TEST+150,58); assert(USB_EQ(usb.sound)==1 && got.tunes==1);
    key(KEY_LEFT); key(KEY_LEFT); assert(USB_EQ(usb.sound)==(unsigned)eq_preset_count);
    key(KEY_DOWN);
    key(KEY_RIGHT); assert(USB_TONE(usb.sound)==1);
    touch(PREF_X_TEST+10,58); assert(!USB_EQ(usb.sound) && USB_TONE(usb.sound)==1);
    touch(PREF_X_TEST+120,114); assert(usb.quick);
    key(KEY_R); assert(got.down==KEY_R);
    touch(PREF_X_TEST+20,114); assert(!usb.quick);
    touch(PREF_X_TEST+10,86); assert(!usb.sound);
    key(KEY_B); assert(!(got.down&KEY_B));      // only back
    // The tabs.
    touch(96,10); assert(app_mode()==MODE_STUDIO);
    key(KEY_B);
    frames(3);
    assert(app_mode()!=MODE_STUDIO && m.pc && m.mode==MODE_PLAYER);
    touch(160,10); assert(app_mode()==MODE_STUDIO);
    app_do(ACT_STUDIO_CLOSE,0);
    touch(224,10); assert(app_mode()==MODE_STUDIO);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(120);
    key(KEY_X); assert(app_mode()==MODE_STUDIO);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(3);
    // Paused, stopped, gone: the player's own song is not touched.
    now_playing_t own;
    player_now(&own);
    pc_plays(false,false,false);
    frames(3);
    assert(m.np.state==PS_PAUSED && m.np.valid);
    app_do(ACT_NEXT,0); app_do(ACT_PLAY_PAUSE,0); app_do(ACT_SEEK_TO,5000); app_do(ACT_VOLUME_SET,-3);
    now_playing_t after;
    player_now(&after);
    assert(after.state==own.state && after.index==own.index && after.pos_ms==own.pos_ms);
    pc_there=false;
    app_put(&app,APP_BYE,NULL,0);
    talk(20);
    frames(3);
    assert(!m.np.valid && m.pc);
    usb.step=USB_STEP_FAULT;
    usb.revision++;
    frames(3);
    assert(!m.pc);
    release_pc();
    puts("speaker page: buttons, seeking, volume, sound, tabs");
}

// The same page in a theme with a wheel.
static int turn_y(int a) { static const int8_t s[]={0,20,38,50,54,50,38,20}; return a&8?-s[a&7]:s[a&7]; }
static void turn(int from,int to)       // sixteenths of a round, to the right if to > from
{
    memset(&got,0,sizeof(got));
    test_touch=(touchPosition){128+turn_y(from+4),108+turn_y(from)};
    step(KEY_TOUCH,KEY_TOUCH,0);
    for (int i=from;i!=to;)
    {
        i+=to>from?1:-1;
        test_touch=(touchPosition){128+turn_y((i+4)&15),108+turn_y(i&15)};
        step(0,KEY_TOUCH,0);
    }
    step(0,0,KEY_TOUCH);
}
static void the_wheel(void)
{
    connect_pc();
    pc_quiet();
    pc_plays(true,true,true);
    frames(4);
    assert(m.pc && m.np.valid && m.mode==MODE_PLAYER);
    touch(72,108); assert(got.keys==USB_KEY_PREV);
    touch(184,108); assert(got.keys==USB_KEY_NEXT);
    touch(128,164); assert(got.keys==USB_KEY_PLAY);
    turn(0,8); assert(got.volume>=9 && got.volume<=11 && !got.keys);
    turn(8,-4); assert(got.volume<=-14 && got.volume>=-17);
    // The middle makes it a wheel of the place in the song.
    touch(128,108); assert(!got.keys && !got.volume);
    const uint32_t from=m.np.pos_ms;
    turn(0,8); assert(got.seeks==1 && !got.volume && got.seek>from+45000 && got.seek<from+57000);
    touch(128,108);
    turn(0,4); assert(got.volume>3 && !got.seeks);
    // The corners, and the top for the drawer.
    touch(20,40); assert(got.down&KEY_A);
    touch(230,40); key(KEY_B); assert(!(got.down&KEY_B));      // the sheet with the sound was up
    touch(230,166); assert(got.down&KEY_B);
    touch(20,166); assert(app_mode()==MODE_STUDIO);
    app_do(ACT_STUDIO_CLOSE,0);
    touch(128,54); assert(app_mode()==MODE_STUDIO);
    app_do(ACT_STUDIO_CLOSE,0);
    for (int i=0;i<3;i++) { touch(40+80*i,10); if (i) { assert(app_mode()==MODE_STUDIO); app_do(ACT_STUDIO_CLOSE,0); } }
    release_pc();
    puts("speaker page with a wheel");
}

static void the_drawer(bool sd)
{
    static const struct { int page; bool sd, fat; } pages[]={
        {STUDIO_HOME,true,true},{STUDIO_MEMO,true,false},{STUDIO_STICKY,true,true},{STUDIO_PAINT,true,false},{STUDIO_DIARY,true,false},{STUDIO_FLIP,true,false},
        {STUDIO_TAPE,false,false},{STUDIO_SYNC,false,false},{STUDIO_VOICE,false,false},{STUDIO_BROWSE,true,false},{STUDIO_DESK,true,true},{STUDIO_STAMP,true,false},
        {STUDIO_TOYS,true,true},{STUDIO_MONTH,true,false},{STUDIO_SCAN,true,false}};
    connect_pc();
    pc_plays(true,true,true);
    const bool folder=there("Drawer");
    for (unsigned i=0;i<sizeof(pages)/sizeof(*pages);i++)
    {
        const bool opens=sd?pages[i].sd:pages[i].fat;
        assert(!pico_usb_closed(pages[i].page)==opens);
        app_do(ACT_STUDIO,pages[i].page);
        if ((app_mode()==MODE_STUDIO)!=opens) { printf("page %d\n",pages[i].page); abort(); }
        if (!opens) { frames(2); assert(m.notice && *m.notice); continue; }
        frames(8);
        // The shoulder key of the pen's side and an arrow: the PC's music.
        memset(&got,0,sizeof(got));
        app_do(ACT_NEXT,0); assert(got.keys==USB_KEY_NEXT);
        app_do(ACT_STUDIO_CLOSE,0);
        frames(2);
        assert(app_mode()!=MODE_STUDIO);
    }
    // Every tool of the desk, with its keys; from the cartridge without a file.
    app_do(ACT_STUDIO,STUDIO_DESK);
    for (int i=0;i<5;i++)
    {
        touch(28+50*i,168); frames(4);
        for (int k=0;k<4;k++) { key(KEY_A); key(KEY_DOWN); }
        touch(60,110); frames(4);
    }
    touch(78,168);      // the timer
    app_do(ACT_STUDIO_CLOSE,0);
    frames(2);
    if (!sd) assert(there("Drawer")==folder);
    // The same pages are closed from inside, and the settings of the drawer
    // are written only where there is a card to write to.
    static const char kept[]="_dsimusic/drawer/drawer.dat";
    app_do(ACT_STUDIO,STUDIO_DESK);
    for (unsigned i=0;i<sizeof(pages)/sizeof(*pages);i++)
        if (sd?!pages[i].sd:!pages[i].fat) assert(!go(pages[i].page,NULL));
    const bool had=there(kept);
    struct timespec old={0},now;
    if (had) old=saved_at(kept);
    prefs_changed();
    app_do(ACT_STUDIO_CLOSE,0);
    frames(2);
    assert(there(kept)==(sd||had));
    if (there(kept)) { now=saved_at(kept); assert((now.tv_sec!=old.tv_sec || now.tv_nsec!=old.tv_nsec)==sd); }
    // The timer pauses the PC, once, and goes on with it.
    app.pauses=app.plays=0;
    app_do(ACT_STUDIO,STUDIO_DESK);
    touch(78,168);
    touch(210,113);     // from the beginning
    touch(30,40);       // the shortest
    touch(85,113);
    for (int i=0;i<400 && !desk_rings();i++) { test_timing+=BUS_CLOCK; step(0,0,0); }
    assert(desk_rings());
    frames(8);
    assert(app.pauses==1 && !app.plays);
    touch(128,54);      // once more
    frames(8);
    assert(!desk_rings() && app.pauses==1 && app.plays==1);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(2);
    // What the drawer remembers is written when the cartridge is back.
    release_pc();
    assert(there(kept));
    if (!sd) { now=saved_at(kept); assert(now.tv_sec!=old.tv_sec || now.tv_nsec!=old.tv_nsec); }
    puts("drawer: pages, tools, timer");
}

static int files_in_drawer(void)
{
    char path[320];
    int n=0;
    looking=true;
    snprintf(path,sizeof(path),"%sDrawer",config_root());
    DIR *d=opendir(path),*in;
    for (struct dirent *e,*f;d && (e=readdir(d));)
    {
        if (*e->d_name=='.' || strlen(e->d_name)!=7) continue;     // 2026-12
        snprintf(path,sizeof(path),"%sDrawer/%s",config_root(),e->d_name);
        if (!(in=opendir(path))) continue;
        while ((f=readdir(in))) n+=strstr(f->d_name,".txt") || strstr(f->d_name,".png");
        closedir(in);
    }
    if (d) closedir(d);
    looking=false;
    return n;
}
static void next_song(const char *title,uint32_t length)
{
    app_song(&app,title,"Blue Notes 밴드","다른 앨범","Other player");
    app_state(&app,PC_PLAYING,PC_CAN_PAUSE,1000,length);
    talk(200);
    frames(4);
    assert(m.np.valid && !strcmp(m.np.info.tags.title,title));
}
// A line across the paper and some words, stuck to the song.
static void write_note(bool draw)
{
    app_do(ACT_STUDIO,STUDIO_STICKY);
    assert(app_mode()==MODE_STUDIO);
    frames(3);
    if (draw) stroke_to(30,60,150,120);
    else { touch(214,156); frames(2); key(KEY_A); key(KEY_START); }
    frames(3);
}
static const note_rec_t *note_of(int i)
{
    static int found[NOTES_PER_TARGET];
    app_model(&m,false);
    const char *path=strchr(m.np.path,':')+2;
    const int n=notes_pinned(notes_hash(path),pico_usb_tag(&m),found,NOTES_PER_TARGET);
    return i<n?notes_at(found[i]):NULL;
}
static bool paper_reads(const note_rec_t *r)
{
    static uint16_t px[STICKY_W*STICKY_H];
    char path[NOTE_PATH+16];
    notes_path(r,path,sizeof(path));
    int ink=0;
    if (!sticky_read(path,r->color,px)) return false;
    for (int i=0;i<STICKY_W*STICKY_H;i++) ink+=(px[i]&0x8000) && (px[i]&31)<12;
    return ink>20;
}

// The drawer lies on the cartridge that the PC takes: notes wait in memory.
static void the_lent_card(void)
{
    unsigned color,saved,put; uint32_t revision;
    connect_pc();
    pc_quiet();
    pc_plays(true,false,false);
    next_song("Lent",100000);
    int files=files_in_drawer();
    int listed=notes_count();
    // One from the PC, one that is drawn here.
    send_note(3,"첫 메모\nsecond line");
    assert(pico_usb_memo(&color,&saved,&revision) && saved==MEMO_LATER && app.notes[PC_NOTE_SHOWN]==1 && !app.notes[PC_NOTE_SAVED]);
    key(KEY_A);
    assert(pico_usb_waiting(NULL)==1 && notes_count()==listed+1 && studio_song_notes()==1);
    write_note(true);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(3);
    assert(m.notice && strstr(m.notice,"서랍"));
    assert(pico_usb_waiting(NULL)==2 && notes_count()==listed+2 && studio_song_notes()==2);
    assert(paper_reads(note_of(0)) && paper_reads(note_of(1)) && files_in_drawer()==files);
    app_do(ACT_STUDIO,STUDIO_HOME);
    frames(4);
    key(KEY_A); key(KEY_X); key(KEY_Y);
    app_do(ACT_STUDIO_CLOSE,0);
    // An empty one is none.
    app_do(ACT_STUDIO,STUDIO_STICKY); frames(2); app_do(ACT_STUDIO_CLOSE,0);
    assert(pico_usb_waiting(NULL)==2);
    // It ends: both are files now, and in the list under their real names.
    release_pc();
    assert(!pico_usb_waiting(&put) && put==2 && files_in_drawer()==files+2 && notes_count()==listed+2);
    for (int i=0;i<notes_count();i++) assert(notes_name(notes_at(i))[0]!='@');
    note_t n,page;
    int drawn=0;
    for (int i=0;i<notes_count();i++)
        if (notes_info(notes_name(notes_at(i)),&n) && !strcmp(n.title,"Lent"))
        {
            page=n;
            assert(n.pin==PIN_SONG && n.kind==NOTE_STICKY && n.len==100 && !strcmp(n.artist,"Blue Notes 밴드"));
            drawn+=strstr(n.file,".png")!=NULL;
        }
    assert(drawn==1);
    // A full page of paint for the same song, a file larger than its picture.
    static uint16_t paint[256*192],as_file[STICKY_W*STICKY_H],as_lent[STICKY_W*STICKY_H];
    uint32_t seed=7;
    for (int i=0;i<256*192;i++) paint[i]=0x8000|(uint16_t)((seed=seed*1103515245+12345)>>16);
    char where[NOTE_PATH+16];
    assert(notes_name_new(page.date,"png",page.file));
    snprintf(where,sizeof(where),"%sDrawer/%s",config_root(),page.file);
    assert(drawing_write(where,&(png_page_t){.w=256,.h=192,.px=paint}) && notes_put(&page));
    struct stat st;
    assert(!stat(where,&st) && st.st_size>(long)sizeof(as_file) && sticky_read(where,page.color,as_file));
    files++; listed++;
    // The next time they come along: at their song, from another player as
    // well, without a look at the card.
    connect_pc();
    pc_quiet();
    pc_plays(true,false,false);
    frames(4);
    assert(studio_song_notes()==1);     // the one of the_notes()
    next_song("Lent",101000);
    assert(studio_song_notes()==3);
    int large=0;
    for (int i=0;i<3;i++)
        if (strcmp(notes_name(note_of(i)),page.file)) assert(paper_reads(note_of(i)));
        else { large++; assert(sticky_read(where,page.color,as_lent) && !memcmp(as_file,as_lent,sizeof(as_file))); }
    assert(large==1);
    // Sixteen, and no more.
    for (int i=0;i<16;i++)
    {
        assert(!pico_usb_closed(STUDIO_STICKY));
        send_note(i%5,"one of many");
        assert(pico_usb_memo(&color,&saved,&revision) && saved==MEMO_LATER);
        key(KEY_A);
    }
    send_note(1,"too many");
    assert(pico_usb_memo(&color,&saved,&revision) && saved==MEMO_LOST);
    key(KEY_A);
    app_do(ACT_STUDIO,STUDIO_STICKY);
    frames(2);
    assert(app_mode()!=MODE_STUDIO && m.notice && strstr(m.notice,"16"));
    // The card was pulled: they wait for the next chance, and say so.
    char root[8],away[16];
    snprintf(root,sizeof(root),"%.4s",config_root());
    snprintf(away,sizeof(away),"away");
    files+=2;
    looking=true; assert(!rename(root,away)); looking=false;
    release_pc();
    assert(pico_usb_waiting(&put)==16 && !put && notes_count()==listed+2);
    frames(200);
    assert(!rename(away,root) && pico_usb_waiting(NULL)==16);
    for (int i=0;i<1800 && pico_usb_waiting(NULL);i++) pico_usb_poll();
    files+=16; listed+=16;
    assert(!pico_usb_waiting(NULL) && files_in_drawer()==files && notes_count()==listed+2);
    app_model(&m,true);
    assert(m.notice && strstr(m.notice,"16"));
    // A card that is there and refuses the file: the note is not lost.
    connect_pc();
    pc_quiet();
    pc_plays(true,false,false);
    next_song("Lent",100000);
    send_note(2,"refused");
    key(KEY_A);
    refusing=true;
    release_pc();
    assert(pico_usb_waiting(&put)==1 && !put && notes_count()==listed+2 && files_in_drawer()==files);
    refusing=false;
    for (int i=0;i<1800 && pico_usb_waiting(NULL);i++) pico_usb_poll();
    assert(!pico_usb_waiting(NULL) && files_in_drawer()==++files && notes_count()==listed+3);
    // Ten connections in a row leave the memory as it was.
    size_t had=0;
    for (int i=0;i<12;i++)
    {
        connect_pc();
        pc_quiet();
        pc_plays(true,false,false);
        next_song("Lent",100000);
        app_do(ACT_STUDIO,STUDIO_TOYS); frames(3); app_do(ACT_STUDIO_CLOSE,0);
        app_do(ACT_STUDIO,STUDIO_DESK); frames(3); app_do(ACT_STUDIO_CLOSE,0);
        send_note(1,"once more");
        key(KEY_A);
        release_pc();
        assert(!pico_usb_waiting(NULL) && files_in_drawer()==files+1+i);
        pc_quiet();
        const size_t has=__sanitizer_get_current_allocated_bytes();
        if (i>1 && has>had+4096) { printf("connection %d: %zu bytes, before %zu\n",i,has,had); abort(); }
        if (i==1) had=has;
    }
    puts("the drawer of a cartridge the PC has");
}
// The camera of the note's page: its originals would go to that card.
static void the_lent_photo(void)
{
    // They are wanted from now on.
    app_do(ACT_STUDIO,STUDIO_STICKY); frames(3);
    touch(238,156); frames(90); touch(70,181); frames(3); key(KEY_B);
    app_do(ACT_STUDIO_CLOSE,0); frames(3);
    assert(app_mode()!=MODE_STUDIO);
    connect_pc();
    pc_quiet();
    pc_plays(true,false,false);
    next_song("Lent",100000);
    const int files=files_in_drawer();
    app_do(ACT_STUDIO,STUDIO_STICKY); frames(3);
    touch(238,156); frames(90);
    key(KEY_A); frames(90); key(KEY_A); frames(3); key(KEY_A); frames(3);
    app_do(ACT_STUDIO_CLOSE,0); frames(3);
    assert(app_mode()!=MODE_STUDIO && pico_usb_waiting(NULL)==1 && files_in_drawer()==files);
    release_pc();
    assert(!pico_usb_waiting(NULL) && files_in_drawer()==files+1);
    puts("a photo on a note while the PC has the cartridge");
}

// The songs of the PC count here, unless the PC writes them down itself.
static void the_songs(void)
{
    static heard_month_t month;
    int y,mo,d,h,mi,s,songs=0;
    clock_now(&y,&mo,&d,&h,&mi,&s);
    assert(heard_set(true));
    connect_pc();
    pc_quiet();
    pc_plays(true,false,false);
    next_song("Counted here",100000);
    for (int i=0;i<40;i++) { talk(250); test_timing+=BUS_CLOCK; app_stats(BUS_CLOCK,0); }
    // Its hello of every five seconds would say something else.
    pc_there=false;
    app_put(&app,APP_HELLO,"\1\7Test",6);
    talk(4);
    next_song("Counted there",100000);
    assert(pc_song()->counted);
    for (int i=0;i<40;i++) { talk(200); app_state(&app,PC_PLAYING,PC_CAN_PAUSE,i*1000,100000); talk(50); test_timing+=BUS_CLOCK; app_stats(BUS_CLOCK,0); }
    pc_there=true;
    release_pc();
    heard_flush();
    assert(heard_load(config_root(),&month,y,mo,NULL)==HEARD_OK);
    for (int i=0;i<month.count;i++) songs+=!strncmp(heard_str(&month,month.row[i].title),"Counted",7);
    assert(songs==1 && heard_set(false));
    puts("songs of the PC in the month");
}

// Over Wi-Fi: the sound is at the PC, and every key is a letter.
static void the_remote(bool wheel)
{
    now_playing_t own,after;
    usb=(usb_view_t){.step=USB_STEP_MENU,.present=true,.revision=usb.revision+1};
    link_view=(pc_view){.phase=PC_LIVE,.result=-1,.ip=0xC0A80017,.peer=0xC0A80002,.revision=link_view.revision+1};
    strcpy(link_view.ssid,"Home 2.4G");
    linked=true;
    pc_quiet();
    pc_plays(true,true,true);
    player_now(&own);
    frames(4);
    assert(!m.pc && pc_desk_offered() && !pc_desk_on());       // until it is wanted
    key(KEY_X);
    frames(3);
    assert(m.pc && pc_desk_air() && !pico_usb_desk() && m.mode==MODE_PLAYER && m.np.valid && m.np.state==PS_PLAYING && media_np_ok);
    link_inputs=0;
    memset(&got,0,sizeof(got));
    app.pauses=app.plays=app.nexts=app.previous=app.seeks=app.mutes=0;
    app.steps=0;
    if (wheel)
    {
        touch(128,164); assert(app.pauses==1);
        turn(0,8); frames(2); assert(app.steps>=9 && app.steps<=11);
        touch(20,40); assert(app.mutes==1);
        touch(72,108); touch(184,108); assert(app.previous==1 && app.nexts==1);
        touch(230,166); frames(2); assert(!pc_desk_on());
        pc_desk_remote(true);
        frames(2);
        link_inputs=0;
    }
    else
    {
        touch(44,106); touch(212,106); assert(app.previous==1 && app.nexts==1);
        touch(128,106); assert(app.pauses==1 && !app.plays);
        app_state(&app,PC_PAUSED,15,80000,215000);
        talk(20);
        frames(2);
        assert(m.np.state==PS_PAUSED);
        key(KEY_START); assert(app.plays==1);
        key(KEY_L); key(KEY_R); assert(app.previous==2 && app.nexts==2);
        touch(70,145); assert(app.steps==-1);
        touch(190,145); touch(190,145); assert(app.steps==1);
        for (int i=0;i<3;i++) key(KEY_DOWN);
        assert(app.steps==-2);
        key(KEY_UP); assert(app.steps==-1);
        touch(40,170); key(KEY_A); assert(app.mutes==2);
        stroke_to(60,46,128,46); assert(app.seeks==1 && app.seek>=215000u*116/232-400 && app.seek<=215000u*116/232+400);
        key(KEY_RIGHT); assert(app.seeks==2 && app.seek>215000u*116/232+9000);
        for (int i=0;i<6;i++) { key(KEY_Y); assert(m.top_view<2); }
        touch(90,170);
        app_do(ACT_TOP_VIEW,0);
        // A player that cannot go back or be moved.
        app_state(&app,PC_PLAYING,PC_CAN_NEXT,1000,0);
        talk(20);
        frames(2);
        key(KEY_L); key(KEY_START); key(KEY_LEFT); assert(app.previous==2 && app.plays==1 && app.pauses==1 && app.seeks==2);
        key(KEY_R); assert(app.nexts==3);
    }
    // Nothing of it was for the session or for this player.
    assert(!got.keys && !got.volume && !got.aims && !got.seeks && !link_inputs);
    player_now(&after);
    assert(after.state==own.state && after.index==own.index);
    // The drawer: the card is there, only what needs the own song is closed.
    static const uint8_t shut[]={STUDIO_VOICE,STUDIO_SYNC,STUDIO_TAPE},open[]={STUDIO_HOME,STUDIO_MEMO,STUDIO_PAINT,STUDIO_BROWSE,STUDIO_TOYS,STUDIO_MONTH,STUDIO_DESK};
    for (int i=0;i<3;i++) assert(pico_usb_closed(shut[i]));
    for (int i=0;i<7;i++) { assert(!pico_usb_closed(open[i])); app_do(ACT_STUDIO,open[i]); frames(3); assert(app_mode()==MODE_STUDIO); app_do(ACT_STUDIO_CLOSE,0); frames(2); }
    next_song(wheel?"In the air 2":"In the air",200000);
    int files=files_in_drawer(),listed=notes_count();
    write_note(true);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(3);
    assert(files_in_drawer()==files+1 && notes_count()==listed+1 && studio_song_notes()==1 && !pico_usb_waiting(NULL));
    // The shoulder key of the pen's side and an arrow, in the drawer.
    app_do(ACT_STUDIO,STUDIO_DESK);
    frames(3);
    app.nexts=0; app.steps=0;
    app_state(&app,PC_PLAYING,15,1000,200000);
    talk(20);
    test_touch=(touchPosition){0,0};
    step(KEY_R,KEY_R,0); step(KEY_RIGHT,KEY_R|KEY_RIGHT,0); step(KEY_UP,KEY_R|KEY_UP,KEY_RIGHT); step(0,0,KEY_R|KEY_UP);
    frames(2);
    assert(app.nexts==1 && app.steps==1);
    // A file passes: its page, and after it this one again.
    app_do(ACT_STUDIO_CLOSE,0);
    link_view.transfer=true; link_view.size=1000; link_view.revision++;
    frames(3);
    assert(!pc_desk_on() && !m.pc);
    link_view.transfer=false; link_view.revision++;
    frames(3);
    assert(m.pc);
    // Back to the page of the link, and a note of the PC opens this one.
    key(KEY_B);
    frames(2);
    assert(!m.pc && !pc_desk_on());
    memset(app.notes,0,sizeof(app.notes));
    send_note(2,"over the air");
    unsigned color,saved; uint32_t revision;
    assert(pc_desk_air() && pico_usb_memo(&color,&saved,&revision) && saved==MEMO_SAVED && app.notes[PC_NOTE_SAVED]==1);
    assert(files_in_drawer()==files+2);
    key(KEY_A);
    frames(2);
    assert(studio_song_notes()==2);
    // The link ends while the drawer is open.
    app_do(ACT_STUDIO,STUDIO_DESK);
    frames(3);
    linked=false;
    pc_song_close();
    link_view.phase=PC_CLOSED; link_view.revision++;
    frames(3);
    assert(app_mode()==MODE_STUDIO && !m.pc);
    app_do(ACT_STUDIO_CLOSE,0);
    frames(3);
    assert(!m.pc && !pc_desk_on() && !pc_desk_offered());
    linked=true;                    // and it does not come back by itself
    assert(!pc_desk_on());
    linked=false;
    link_view=(pc_view){.phase=PC_USB,.result=-1,.revision=link_view.revision+1};
    assert(pc_song_open(pico_usb_keeps()));
    app=(app_t){0};
    puts(wheel?"remote control over Wi-Fi with a wheel":"remote control over Wi-Fi");
}

static void the_notes(bool sd)
{
    connect_pc();
    pc_plays(true,false,false);
    frames(3);
    const int before=notes_count();
    memset(app.notes,0,sizeof(app.notes));
    send_note(3,"첫 메모\nsecond line");
    unsigned color,saved; uint32_t revision;
    assert(pico_usb_memo(&color,&saved,&revision) && saved==(sd?MEMO_SAVED:MEMO_LATER));
    assert(app.notes[sd?0:1]==1 && !app.notes[sd?1:0] && !app.notes[2]);
    frames(3);
    assert(notes_count()==before+1);
    assert(studio_song_notes()==1);         // at the PC's song
    key(KEY_B);
    assert(!pico_usb_memo(&color,&saved,&revision) && !(got.down&KEY_B));
    // The same song from another program, a second longer: its note is there.
    if (sd)
    {
        app_song(&app,"수평선 너머로 Beyond","Blue Notes 밴드","다른 앨범","Other player");
        app_state(&app,PC_PLAYING,PC_CAN_PAUSE,1000,216000);
        talk(200);
        frames(4);
        assert(m.np.len_ms==216000 && studio_song_notes()==1);
        app_song(&app,"다른 노래","Blue Notes 밴드","다른 앨범","Other player");
        app_state(&app,PC_PLAYING,PC_CAN_PAUSE,1000,216000);
        talk(200);
        frames(4);
        assert(!studio_song_notes());
        // While a page is open the list waits, the file does not.
        app_do(ACT_STUDIO,STUDIO_BROWSE);
        frames(4);
        send_note(1,"while the drawer is open");
        assert(app.notes[0]==2 && notes_count()==before+1);
        app_do(ACT_STUDIO_CLOSE,0);
        frames(3);
        assert(notes_count()==before+2);
        key(KEY_A);
    }
    release_pc();
    assert(!pico_usb_waiting(NULL) && notes_count()==before+(sd?2:1));
    puts("notes of the PC");
}

// ---- the speed of a card ----
static unsigned asked, stop_at, sounds;
static void a_sound(card_sound_t *now)
{
    // The least is in the middle, and the second gap comes near the end.
    *now=(card_sound_t){true,900u-(sounds==40?620:sounds%7*10),3u+(sounds>70)+(sounds>90)};
    sounds++;
}
static void no_sound(card_sound_t *now) { *now=(card_sound_t){0}; }
static bool a_step(unsigned percent)
{
    static unsigned last;
    assert(percent<100 && (!asked || percent>=last));
    last=percent;
    return ++asked!=stop_at;
}
static void the_card(void)
{
    char path[128];
    uint8_t block[4096];
    card_report_t r;
    snprintf(path,sizeof(path),"%sspeed.bin",config_root());
    // Nothing there, too little, and more than a piece.
    assert(!cardtest_run(path,&r,no_sound,a_step) && r.failed && cardtest_verdict(&r)==CARD_BROKEN && !asked);
    FILE *f=fopen(path,"wb");
    for (unsigned i=0;i<sizeof(block);i++) block[i]=(uint8_t)(i*7);
    for (int i=0;i<15;i++) assert(fwrite(block,1,sizeof(block),f)==sizeof(block));
    fclose(f);
    assert(!cardtest_run(path,&r,no_sound,a_step) && r.failed && !asked);
    f=fopen(path,"ab");
    for (int i=0;i<60;i++) assert(fwrite(block,1,sizeof(block),f)==sizeof(block));
    assert(fwrite(block,1,100,f)==100);
    fclose(f);
    assert(!chmod(path,0444));
    assert(cardtest_run(path,&r,a_sound,a_step) && !r.failed && !r.cancelled && asked==64+48);
    assert(r.music && r.low_ms==280 && r.gaps==2 && r.kib_s && r.seek_max_us>=r.seek_us && cardtest_verdict(&r)==CARD_GAPS);
    asked=0;
    assert(cardtest_run(path,&r,no_sound,a_step) && !r.music && !r.gaps && cardtest_verdict(&r)==CARD_GOOD);
    for (unsigned at=1;at<=112;at+=37)
    {
        asked=0;
        stop_at=at;
        assert(!cardtest_run(path,&r,no_sound,a_step) && r.cancelled && !r.failed && asked==at);
    }
    assert(!unlink(path));
    static const struct { uint32_t speed,most; unsigned verdict; } marks[]={{1200,149999,CARD_GOOD},{1199,1000,CARD_FAIR},{4000,150000,CARD_FAIR},
        {600,399999,CARD_FAIR},{599,1000,CARD_SLOW},{4000,400000,CARD_SLOW},{0,0,CARD_SLOW}};
    for (unsigned i=0;i<sizeof(marks)/sizeof(*marks);i++)
        assert(cardtest_verdict(&(card_report_t){.kib_s=marks[i].speed,.seek_max_us=marks[i].most})==marks[i].verdict);
    puts("speed of a card");
}
// What is particular on a cartridge, and the remote control of a PC.
static void more_pictures(const char *only)
{
    static const char *const few[]={"crystal","matte","matrix","berry","metro","tape","ion","ipod"};
    for (unsigned f=0;f<(only?1:sizeof(few)/sizeof(*few));f++)
    {
        const char *id=only?only:few[f];
        if (skin_find(id)<0) { printf("no theme %s\n",id); continue; }
        app_do(ACT_THEME,skin_find(id));
        for (int lang=0;lang<2;lang++)
        {
            app_do(ACT_LANGUAGE,lang);
            app_do(ACT_TOP_VIEW,0);
            usb=(usb_view_t){.step=USB_STEP_LOADING,.kind=USB_KIND_SPEAKER,.present=true,.revision=usb.revision+1};
            look(id,lang,"a-packing");
            connect_pc();
            pc_quiet();
            pc_plays(true,false,false);
            app_do(ACT_STUDIO,STUDIO_HOME);
            look(id,lang,"b-lent");
            touch(60,60);
            look(id,lang,"c-lent-touched");
            app_do(ACT_STUDIO_CLOSE,0);
            write_note(true);
            look(id,lang,"d-sticky");
            app_do(ACT_STUDIO_CLOSE,0);
            look(id,lang,"e-kept");
            app_do(ACT_STUDIO,STUDIO_HOME);
            look(id,lang,"f-lent-note");
            app_do(ACT_STUDIO_CLOSE,0);
            release_pc();
            look(id,lang,"g-written");
            link_view=(pc_view){.phase=PC_LIVE,.result=-1,.ip=0xC0A80017,.peer=0xC0A80002,.revision=link_view.revision+1};
            strcpy(link_view.ssid,"Home 2.4G");
            linked=true;
            pc_quiet();
            pc_there=true;
            app_hello(&app);
            talk(20);
            look(id,lang,"h-link");
            key(KEY_X);
            look(id,lang,"i-remote-clock");
            pc_plays(true,true,true);
            look(id,lang,"j-remote");
            app_do(ACT_TOP_VIEW,1);
            look(id,lang,"k-remote-lyrics");
            app_do(ACT_TOP_VIEW,0);
            app_do(ACT_STUDIO,STUDIO_HOME);
            look(id,lang,"l-drawer");
            app_do(ACT_STUDIO_CLOSE,0);
            linked=false;
            pc_song_close();
            link_view=(pc_view){.phase=PC_CLOSED,.result=-1,.revision=link_view.revision+1};
            look(id,lang,"m-lost");
            link_view=(pc_view){.phase=PC_USB,.result=-1,.revision=link_view.revision+1};
            assert(pc_song_open(pico_usb_keeps()));
            app=(app_t){0};
            frames(100);
        }
    }
}

static void card_pictures(void)
{
    static const card_report_t some[]={{.kib_s=2417,.seek_us=5230,.seek_max_us=18900,.low_ms=1204,.music=true},
        {.kib_s=812,.seek_us=12100,.seek_max_us=96700,.low_ms=640,.music=true},{.kib_s=322,.seek_us=48000,.seek_max_us=210300,.low_ms=95,.music=true},
        {.kib_s=1430,.seek_us=9000,.seek_max_us=70000,.gaps=3,.music=true},{.failed=true,.low_ms=UINT32_MAX},{.kib_s=2003,.seek_us=6100,.seek_max_us=9000,.cancelled=true}};
    for (int lang=0;lang<2;lang++)
    {
        char name[40];
        app_do(ACT_LANGUAGE,lang);
        ui_card_progress(lang?"Cartridge":"카트리지",lang?84:31);
        snprintf(name,sizeof(name),"card-%c-0",lang?'e':'k');
        snapshot(name);
        for (unsigned i=0;i<sizeof(some)/sizeof(*some);i++)
        {
            ui_card_result(lang?"SD card of the console":"본체 SD 카드",&some[i]);
            snprintf(name,sizeof(name),"card-%c-%u",lang?'e':'k',i+1);
            snapshot(name);
        }
    }
}

int main(int argc,char **argv)
{
    const char *root=getenv("ROOT");
    if (root) app_launch_drive=root;
    setvbuf(stdout,NULL,_IOLBF,0);
    ui_init();
    player_init();
    assert(app_init(true));
    app_restore();
    app_model(&m,false);
    ui_startup(&m);
    ui_repaint();
    frame();
    sing();
    assert(pc_song_open(pico_usb_keeps()));
    link_panel=true;
    link_view.phase=PC_USB;
    link_view.revision++;
    ui_repaint();
    if (argc>1 && !strcmp(argv[1],"card")) { card_pictures(); return 0; }
    if (argc>1 && !strcmp(argv[1],"more")) { more_pictures(argc>2?argv[2]:NULL); return 0; }
    if (argc>1 && !strcmp(argv[1],"look")) { pictures(argc>2?argv[2]:NULL); return 0; }
    const bool sd=strncmp(config_root(),"fat",3)!=0;
    app_do(ACT_LANGUAGE,0);
    the_page(sd);
    the_drawer(sd);
    the_notes(sd);
    if (!sd) { the_lent_card(); the_lent_photo(); }
    the_songs();
    the_remote(false);
    the_card();
    if (skin_find("ipod")>=0)
    {
        app_do(ACT_THEME,skin_find("ipod"));
        the_wheel();
        the_remote(true);
    }
    printf("usb screens: %s PASS\n",config_root());
    return 0;
}
