// Execute the production player UI and cover geometry against fake devices.
// This is not an emulation of the DS 3D engine, video timing or sound IRQ.
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "app.h"
#include "analyzer.h"
#include "diagnostics.h"
#include <unistd.h>
#include "audio_out.h"
#include "flow.h"
#include "media.h"
#include "ui.h"
#include "ui_text.h"
#include "skin.h"
#include "utext.h"
#include "keycaps.h"
#include "config.h"
#include "tone.h"
#define __wrap_calloc sink_calloc
#include "test_sink.h"
#undef __wrap_calloc
#ifdef MUSIC_WIFI
#include "pc_link.h"
#include "heard_now.h"
#include "link.h"
#endif

// Keep the bitmap comparisons deterministic across minute boundaries.
static int rtc_error, rtc_second;
static bool script_clock;
static struct tm script_time = {.tm_year = 126, .tm_mon = 11, .tm_mday = 23, .tm_hour = 21, .tm_min = 14};
uint32_t test_timing;
struct tm *__wrap_localtime(const time_t *now)
{
    (void)now;
    if (script_clock) return &script_time;
    static struct tm sample = {.tm_year=111, .tm_mon=6, .tm_mday=13, .tm_min=15};
    sample.tm_sec = rtc_second;
    sample.tm_hour = rtc_error == 2 ? 255 : 22;
    return rtc_error == 1 ? NULL : &sample;
}

static uint16_t bitmap[2][256*192];
static app_model_t m;
touchPosition test_touch;
uint32_t test_power=15;
volatile unsigned int prof_acc[PROF_COUNT];
unsigned int prof_max_io, prof_max_decode, prof_max_ui, prof_window_ui;
unsigned test_keys_down = KEY_A;
uint16_t *bgGetGfxPtr(int screen) { return bitmap[screen]; }
void swiWaitForVBlank(void) {}
void uit_init(void) { utext_init(0,1); }
void uit_clear(int s) { utext_clear(s); }
static bool kept_bottom;
void uit_repaint(bool keep_bottom) { kept_bottom = keep_bottom; }
void uit_draw_top(const app_model_t *model) {}
void audio_set_gain(uint16_t g) {}
int audio_get_backend(void) { return AUDIO_BACKEND_SPU; }
bool audio_backend_available(int b) { return false; }
bool audio_set_backend(int b) { return false; }
uint32_t audio_take_window_min(void) { return 19977; }
void audio_get_status(audio_status_t *s) { audio_inspect(s); }
void audio_inspect(audio_status_t *s)
{
    *s = (audio_status_t){.fifo_level=audio_fifo_level(),.out_level=2026,.fifo_min=10240,.underruns=2};
}
uint32_t audio_take_isr_time(void) { return 0; }
int audio_backlight_level(void) { return 3; }
uint32_t main_stack_free(void) { return 8192; }

static const uint8_t *test_sound;
static unsigned test_cues, test_volume;
void ui_test_effect(const uint8_t *data, unsigned words, unsigned volume)
{
    assert(words<=512 && volume<=32 && (volume ? words>1 && data : !words && !data));
    if (volume) test_cues++;
    test_sound=data;
    test_volume=volume;
}

// ---------------------------------------------------------------------------
// Composed bottom screen (gfx.h). Outside the reader, the movie view and the
// screen saver every page must reach the LCD bitmap in one copy per frame.
// Drawn in place, the clear before each redraw is on the LCD whenever the
// frame is late: the fast blink while touching a busy screen (Wi-Fi panel).
static uint16_t lcd_before[256*192];
static bool watching, direct_mode, deny_buffer;
unsigned test_scanline = 192;
static bool watch_preview;
static uint16_t saved_caption[24*256], saved_queue[72*256];
static unsigned torn, presents, primitives, frame_presents;
static unsigned frames_drawn, frames_torn;
static FILE *frame_log;

// Little memory: the refuse_at-th request of 1 KB or more is refused, or all
// from there on ("short" and "lean" in a drawer script).
static unsigned refuse_at, refusals;
static bool refuse_rest;
static bool refused(size_t size)
{
    if (!refuse_at || size < 1024) return false;
    if (refuse_at > 1) { refuse_at--; return false; }
    if (!refuse_rest) refuse_at = 0;
    refusals++;
    return true;
}

// A "direct" run gets no back buffer in ui_init() and draws in place, as
// every release before 0.54 did.
void *__real_aligned_alloc(size_t align, size_t size);
void *__wrap_aligned_alloc(size_t align, size_t size)
{
    return deny_buffer || refused(size) ? NULL : __real_aligned_alloc(align, size);
}
void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size) { return refused(size) ? NULL : __real_malloc(size); }
void *__real_memalign(size_t align, size_t size);
void *__wrap_memalign(size_t align, size_t size) { return refused(size) ? NULL : __real_memalign(align, size); }
void *__wrap_calloc(size_t n, size_t size) { return refused(n * size) ? NULL : sink_calloc(n, size); }

void ui_test_draw(int s)
{
    // The filename at y=47 and its validation line change while typing.
    // Neither the caption above nor the track list below may flicker.
    if (watch_preview && s==0)
    {
        assert(!memcmp(saved_caption,bitmap[0]+16*256,sizeof(saved_caption)));
        assert(!memcmp(saved_queue,bitmap[0]+84*256,sizeof(saved_queue)));
    }
    if (!watching) return;
    primitives++;
    torn += memcmp(lcd_before, bitmap[1], sizeof(lcd_before)) != 0;
}

void ui_test_present(int s, const uint16_t *px, int x0, int y0, int x1, int y1)
{
    // Both screens of the drawer are composed; elsewhere only the lower one.
    assert((s==1 || app_mode()==MODE_STUDIO) && !direct_mode && x0>=0 && y0>=0 && x0<x1 && y0<y1 && x1<=256 && y1<=192);
    presents+=s;
    // Nothing was drawn on the LCD bitmap before this copy, and everything
    // drawn off screen lies inside the rectangle about to be copied.
    if (watching && s==1) assert(!memcmp(lcd_before, bitmap[1], sizeof(lcd_before)));
    for (int y=0;y<192;y++)
    {
        const uint16_t *a=px+y*256, *b=bitmap[s]+y*256;
        if (y<y0 || y>=y1) assert(!memcmp(a,b,512));
        else assert(!memcmp(a,b,x0*2) && !memcmp(a+x1,b+x1,(256-x1)*2));
    }
}

static unsigned watch_shown;
static void watch_begin(bool page)
{
    watch_shown=presents;
    memcpy(lcd_before,bitmap[1],sizeof(lcd_before));
    torn=0;
    watching=page;
}

static void watch_end(void)
{
    bool drawn=watching && memcmp(lcd_before,bitmap[1],sizeof(lcd_before));
    watching=false;
    frame_presents=presents-watch_shown;
    frames_drawn+=drawn;
    frames_torn+=torn!=0;
    // One complete frame, never a state in between.
    if (!direct_mode) assert(!torn && frame_presents<=1 && (!drawn || frame_presents==1));
    if (frame_log)
    {
        uint32_t h=2166136261u;
        for (int i=0;i<256*192;i++) h=(h^bitmap[1][i])*16777619u;
        fprintf(frame_log,"%08lx\n",(unsigned long)h);
    }
}

static void frame(void)
{
    app_model(&m,true);
    watch_begin(m.screens_visible && !m.saver && m.mode!=MODE_READER && m.mode!=MODE_MOVIE);
    ui_draw(&m);
    watch_end();
    ui_rest(&m);
}

static void input(unsigned down, unsigned held, unsigned up)
{
    if (down||held||up) app_activity();
    app_model(&m,false);
    app_controls(&m,down,held,up,down);
    player_tick();
    frame();
}

static void press(unsigned key)
{
    input(key,key,0);
    input(0,0,key);
}

static void tap(int x, int y)
{
    test_touch=(touchPosition){x,y};
    press(KEY_TOUCH);
}

static touchPosition key_centre(int id)
{
    keycap_box_t b=keycap_box(id);
    return (touchPosition){b.x+b.w/2,b.y+b.h/2};
}

static void tap_key(int id)
{
    touchPosition t=key_centre(id);
    tap(t.px,t.py);
}

// Type text with the stylus: every character is one keycap on some page.
// Prefer the page on screen, then unshifted keys.
static void type_text(const char *text)
{
    while (*text)
    {
        int n=1;
        while (((unsigned char)text[n]&0xc0)==0x80) n++;
        int page=-1, shift=0, id=-1;
        for (int k=0;k<6 && id<0;k++)
        {
            int p=(m.library->keyboard+k/2)%3, sh=k%2;
            for (int i=0;i<=CAP_SPACE && id<0;i++)
            {
                const char *g=keycap_glyph(p,sh,i);
                if ((int)strlen(g)==n && !strncmp(g,text,n)) { page=p; shift=sh; id=i; }
            }
        }
        assert(id>=0);
        for (int guard=0;m.library->keyboard!=page;guard++)
        {
            assert(guard<3);
            bool symbol=page==KBD_SYMBOL || m.library->keyboard==KBD_SYMBOL;
            tap_key(symbol ? CAP_SYMBOL : CAP_LANGUAGE);
        }
        if (m.library->shifted!=shift) tap_key(CAP_SHIFT);
        tap_key(id);
        assert(!m.library->shifted);
        text+=n;
    }
}

static int find_menu(action_t act)
{
    for (int i=0;i<m.menu_count;i++)
        if (m.menu[i].act==act) return i;
    return -1;
}

static void clear_line(void)
{
    for (int i=0;i<40 && (*m.library->query || m.library->caret);i++)
    {
        press(KEY_R);
        press(KEY_Y);
    }
    assert(!*m.library->query && !m.library->caret);
}

static void open_naming(void)
{
    assert(m.mode==MODE_QUEUE);
    press(KEY_X);
    int item=find_menu(ACT_QUEUE_EXPORT);
    assert(item>=0);
    app_do(ACT_MENU_GO,item);
    frame();
    assert(m.mode==MODE_LIBRARY && m.library->page==LIB_KEYBOARD && m.library->naming && !*m.library->query);
}

static const char *saved(const char *name)
{
    static char path[160];
    snprintf(path,sizeof(path),"%s_dsimusic/%s",config_root(),name);
    return path;
}

// The queue's playlist name: cancel by key or Back, refuse a reserved
// name and keep it editable, save a typed name, never touch playback.
static void naming_flow(void)
{
    int index=m.np.index, length=player_queue_len();
    play_state_t state=m.np.state;
    char search[sizeof(m.library->query)];
    snprintf(search,sizeof(search),"%s",m.library->query);
    library_page_t page=m.library->page;
    open_naming();
    press(KEY_B);
    assert(m.mode==MODE_QUEUE && !m.library->naming && m.library->page==page);
    open_naming();
    tap(150,10);  // the inert header: no tab, still the keyboard
    tap(1,100);   // the gutter beside the keys
    assert(m.mode==MODE_LIBRARY && m.library->naming && !*m.library->query);
    tap(20,10);   // Back
    assert(m.mode==MODE_QUEUE && !m.library->naming);
    open_naming();
    if (m.library->keyboard!=KBD_EN) press(KEY_X);
    memcpy(saved_caption,bitmap[0]+16*256,sizeof(saved_caption));
    memcpy(saved_queue,bitmap[0]+84*256,sizeof(saved_queue));
    watch_preview=true;
    for (int i=0;i<6;i++)
    {
        tap_key(0);
        assert(!strcmp(m.library->query,"1"));
        tap_key(CAP_DEL);
        assert(!*m.library->query);
    }
    watch_preview=false;
    if (!direct_mode && !frame_log)
    {
        // Both press and release arrive midway through scanout. The input
        // should update immediately. Both changes must reach VRAM together.
        static uint16_t previous[192*256];
        memcpy(previous,bitmap[1],sizeof(previous));
        test_scanline=58;
        tap_key(0);
        assert(!strcmp(m.library->query,"1") && ui_busy());
        assert(!frame_presents && !memcmp(previous,bitmap[1],sizeof(previous)));
        test_scanline=192;
        frame();
        assert(frame_presents==1 && memcmp(previous,bitmap[1],sizeof(previous)));
        // Repeated late passes cannot starve the screen.
        test_scanline=80;
        tap_key(CAP_DEL);
        assert(!*m.library->query && !frame_presents);
        frame();
        assert(!frame_presents);
        frame();
        assert(frame_presents==1 && !memcmp(previous,bitmap[1],sizeof(previous)));
        test_scanline=192;
        frame();
        assert(!frame_presents);
        puts("Keyboard LCD PASS: deferred press and release, no stale keys, bounded retry");
    }
    type_text("con");
    press(KEY_START);
    assert(m.mode==MODE_LIBRARY && m.library->naming && m.notice && !strcmp(m.library->query,"con"));
    assert(access(saved("con.m3u8"),F_OK));
    clear_line();
    type_text("Mix 1");
    assert(!strcmp(m.library->query,"Mix 1"));
    press(KEY_START);
    assert(m.mode==MODE_QUEUE && !m.library->naming && m.notice && strstr(m.notice,"Mix 1.m3u8"));
    assert(!access(saved("Mix 1.m3u8"),F_OK));
    // The same name again: refused, nothing replaced, the name stays.
    open_naming();
    type_text("Mix 1");
    press(KEY_START);
    assert(m.mode==MODE_LIBRARY && m.library->naming && !strcmp(m.library->query,"Mix 1"));
    press(KEY_B);
    assert(!unlink(saved("Mix 1.m3u8")));
    // An empty line keeps the numbered name.
    open_naming();
    press(KEY_START);
    assert(m.mode==MODE_QUEUE && !access(saved("DSi-0001.m3u8"),F_OK));
    assert(m.np.index==index && player_queue_len()==length && m.np.state==state && running);
    assert(!strcmp(m.library->query,search) && m.library->page==page);
}

// Search keyboard by stylus and keys. Touches are modal: the header right
// of Back, a slide off a key and the gutters do nothing; L and R move the
// caret instead of changing track.
static void keyboard_touch(void)
{
    int index=m.np.index;
    assert(m.mode==MODE_LIBRARY && m.library->page==LIB_KEYBOARD && !m.library->naming);
    clear_line();
    if (m.library->keyboard!=KBD_KO) press(KEY_X);
    assert(m.library->keyboard==KBD_KO);
    tap(150,10);
    tap(128,191);  // below the last row
    tap(254,120);
    assert(m.mode==MODE_LIBRARY && m.library->page==LIB_KEYBOARD && !*m.library->query);
    test_touch=key_centre(13);
    input(KEY_TOUCH,KEY_TOUCH,0);
    assert(m.library->key==13 && ui_busy());
    test_touch=(touchPosition){128,10};
    input(0,KEY_TOUCH,0);
    input(0,0,KEY_TOUCH);
    assert(!*m.library->query && m.mode==MODE_LIBRARY);
    test_touch=key_centre(12);
    input(KEY_TOUCH,KEY_TOUCH,0);
    test_touch=key_centre(11);
    input(0,KEY_TOUCH,0);
    assert(m.library->key==11);
    input(0,0,KEY_TOUCH);
    assert(!strcmp(m.library->query,"ㅈ") && m.library->composing);
    tap_key(20);
    assert(!strcmp(m.library->query,"ㅈㅁ") && m.library->caret==6);
    press(KEY_L);
    assert(m.library->caret==3 && !m.library->composing && m.np.index==index);
    press(KEY_R);
    assert(m.library->caret==6 && m.np.index==index);
    tap(31,37);
    assert(m.library->caret==0);
    tap(240,37);
    assert(m.library->caret==6);
    press(KEY_Y);
    assert(!strcmp(m.library->query,"ㅈ"));
    // The dpad walks the keys, A presses the focused one.
    app_do(ACT_LIBRARY_FOCUS,10);
    press(KEY_DOWN);
    press(KEY_DOWN);
    assert(m.library->key==30);
    press(KEY_UP);
    press(KEY_LEFT);
    assert(m.library->key==29);
    press(KEY_RIGHT);
    press(KEY_A);
    assert(!strcmp(m.library->query,"ㅈㅁ") && m.library->key==20);
    press(KEY_X);
    assert(m.library->keyboard==KBD_EN);
    press(KEY_X);
    assert(m.library->keyboard==KBD_KO && m.mode==MODE_LIBRARY && m.np.index==index);
}

void ui_test_meter(const spectrum_t *data, bool full, bool reset);
void ui_test_channels(const uint8_t *level, unsigned count, bool full, bool reset);

static void meter_pixels(void)
{
    static uint16_t actual[256 * 192];
    spectrum_t d = {0};
    for (int n = 0; n < 160; n++)
    {
        // Walk every fill level, hold, then let the peak markers decay.
        if (n < 70)
        {
            for (int i = 0; i < ANALYSIS_BANDS; i++) d.bars[i] = (n + 3*i) % 61;
            for (int c = 0; c < 2; c++)
            {
                d.peak[c] = (n * (c ? 3 : 1)) % 61;
                for (int j = 0; j < ANALYSIS_WAVE; j++)
                {
                    d.low[c][j] = -((n*33+j+c)%129);
                    d.high[c][j] = (n+j*7+c)%128;
                }
            }
        }
        if (n == 76) memset(&d, 0, sizeof(d));
        ui_test_meter(&d, false, n==0);
        memcpy(actual, bitmap[0], sizeof(actual));
        ui_test_meter(&d, true, n==0);
        assert(!memcmp(actual, bitmap[0], sizeof(actual)));
    }
    static const int counts[] = {1, 4, 16, 17, 32, DECODER_LEVELS};
    for (int k = 0; k < 6; k++)
        for (int n = 0; n < 60; n++)
        {
            uint8_t level[DECODER_LEVELS];
            for (int i = 0; i < counts[k]; i++) level[i] = n < 40 ? (n*(i+3)*5) % 128 : n < 50 ? 127 : 0;
            ui_test_channels(level, counts[k], false, n==0);
            memcpy(actual, bitmap[0], sizeof(actual));
            ui_test_channels(level, counts[k], true, n==0);
            assert(!memcmp(actual, bitmap[0], sizeof(actual)));
        }
    ui_repaint();
}

static void snapshot(const char *name)
{
    frame();
    char path[128];
    snprintf(path,sizeof(path),"%s.raw",name);
    FILE *f=fopen(path,"wb");
    static uint16_t composed[2][256*192];
    memcpy(composed,bitmap,sizeof(composed));
    mock_compose(composed[1]);
    assert(f && fwrite(composed,1,sizeof(composed),f)==sizeof(composed) && !fclose(f));
}

static void seconds(int n)
{
    while (n-->0)
    {
        fill();
        app_stats(BUS_CLOCK,0);
    }
    frame();
}

static void unlock(void)
{
    input(KEY_SELECT,KEY_SELECT,0);
    for(int i=0;i<62;i++) input(0,KEY_SELECT,0);
    input(0,0,KEY_SELECT);
}

void ui_test_time(uint32_t ticks);
bool ui_test_pref_labels(void);

static void motion_pixels(void)
{
    static uint16_t base[256*192], previous[256*192];
    assert(m.np.state==PS_PLAYING);
    fill();
    assert(!player_audio_low());
    m.prefs.still=1;
    ui_draw(&m);
    memcpy(base,bitmap[0],sizeof(base));
    m.prefs.still=0;
    unsigned changed=0;
    for (unsigned t=1;t<=28;t++)
    {
        ui_test_time((BUS_CLOCK/10)*t);
        m.st.peak_l=t*1101;
        m.st.peak_r=(30-t)*1073;
        ui_draw(&m);
        changed += memcmp(base,bitmap[0],sizeof(base)) != 0;
        for (int y=16;y<192;y++)
            for (int x=0;x<256;x++)
                if (y<98 || y>=118 || x<116 || x>=248)
                    assert(base[y*256+x]==bitmap[0][y*256+x]);
        // Regenerating the entire screen must match each incremental frame.
        memcpy(previous,bitmap[0],sizeof(previous));
        ui_repaint();
        ui_draw(&m);
        assert(!memcmp(previous+16*256,bitmap[0]+16*256,sizeof(previous)-16*256*2));
    }
    assert(changed>=12);
    m.economy=true;
    ui_draw(&m);
    assert(!memcmp(base+16*256,bitmap[0]+16*256,sizeof(base)-16*256*2));
    m.economy=false;
    m.np.state=PS_PAUSED;
    ui_draw(&m);
    assert(!memcmp(base+16*256,bitmap[0]+16*256,sizeof(base)-16*256*2));
    m.np.state=PS_PLAYING;
    ui_test_time(0);
    frame();
}

static void view_cycle_test(void)
{
    assert(running && m.mode==MODE_PLAYER && view_mask(&m.prefs)==ALL_VIEWS);
    app_do(ACT_TOP_VIEW,0);
    press(KEY_START); press(KEY_X); press(KEY_DOWN); press(KEY_DOWN); press(KEY_A);
    assert(m.cycle_row==0 && m.settings_page==PAGE_DISPLAY);
    press(KEY_DOWN); press(KEY_A);
    press(KEY_DOWN); press(KEY_LEFT);
    assert(m.prefs.top_cycle==9 && m.top_view==0);
    snapshot("cycle-pair");
    press(KEY_B); press(KEY_START);
    press(KEY_Y); assert(m.top_view==3);
    press(KEY_Y); assert(m.top_view==0);
    press(KEY_START); tap(99,33); tap(38,118);
    assert(m.cycle_row==0 && m.settings_row==2);
    tap(157,60); // switch off the current view
    assert(m.prefs.top_cycle==8 && m.top_view==3);
    tap(158,145); // last remaining view must stay on
    assert(m.prefs.top_cycle==8 && m.notice);
    tap(220,90);
    assert(!m.notice && m.prefs.top_cycle==10);
    tap(40,90);
    assert(m.prefs.top_cycle==8);
    tap(39,176);
    assert(m.cycle_row==-1);
    tap(177,118); // diagnostics remains individually accessible
    assert(m.top_view==2 && m.prefs.top_cycle==8);
    press(KEY_START); press(KEY_Y);
    assert(m.top_view==3);
    press(KEY_Y); assert(m.top_view==3);
    press(KEY_START); press(KEY_X); press(KEY_Y);
    assert(m.cycle_row==3);
    press(KEY_X);
    assert(m.prefs.top_cycle==ALL_VIEWS);
    press(KEY_Y); assert(m.cycle_row<0);
    press(KEY_LEFT); assert(m.top_view==2);
    press(KEY_RIGHT); assert(m.top_view==3);
    press(KEY_Y); tap(186,175);
    press(KEY_START);
    assert(running && m.mode==MODE_PLAYER && m.prefs.top_cycle==ALL_VIEWS);
    press(KEY_Y); assert(m.top_view==0);
    // Exercise every nonempty subset, including a launcher button remap.
    press(KEY_START); tap(155,34); tap(120,92);
    app_do(ACT_BIND_CHOOSE,BIND_X);
    app_do(ACT_BIND_APPLY,FN_VIEW-1);
    press(KEY_B); press(KEY_START);
    for (int mask=1;mask<=ALL_VIEWS;mask++)
    {
        press(KEY_START); press(KEY_X); press(KEY_Y); press(KEY_X);
        for (int i=0;i<TOP_VIEWS;i++) if (!(mask & (1<<i))) tap(157,62+28*i);
        press(KEY_START);
        assert(m.prefs.top_cycle==mask && running && m.mode==MODE_PLAYER);
        for (int i=0;i<TOP_VIEWS;i++)
        {
            int next=i;
            do { next=(next+1)%TOP_VIEWS; } while (!(mask & (1<<next)));
            app_do(ACT_TOP_VIEW,i);
            press(KEY_Y); assert(m.top_view==next);
            app_do(ACT_TOP_VIEW,i);
            press(KEY_X); assert(m.top_view==next && !m.menu_count);
        }
    }
    press(KEY_START); tap(156,34); tap(120,92); tap(158,49); press(KEY_X); press(KEY_START);
    assert(binding_action(&m.prefs,BIND_X)==FN_MENU && m.prefs.top_cycle==ALL_VIEWS);
    press(KEY_X);
    assert(m.menu_count && m.menu_cursor==0);
    press(KEY_RIGHT); assert(m.menu_cursor==1);
    tap(218,11);
    assert(!m.menu_count && m.mode==MODE_PLAYER && running);
    puts("View cycle PASS: 15 subsets, direct selection, single view, remap, touch, guard, reset");
}

static void menu_pixels(const char *id)
{
    char name[64];
    static uint16_t old[256*192];
    app_do(ACT_MENU,1);
    frame();
    assert(m.menu_count>8 && m.menu_count<=16 && !m.menu_cursor);
    snprintf(name,sizeof(name),"xmenu-%s",id);
    snapshot(name);
    // The two pages: every entry is reached, never an empty place, and what
    // changed on the way is all there is to redraw.
    static const uint32_t way[]={KEY_RIGHT,KEY_DOWN,KEY_LEFT,KEY_DOWN,KEY_RIGHT,KEY_RIGHT,KEY_UP};
    unsigned seen=1, all=0;
    for (int i=0;i<m.menu_count;i++) if (m.menu[i].name) all|=1u<<i;
    for (int i=0;i<400 && seen!=all;i++)
    {
        press(way[(i+i/7)%7]);
        assert(m.menu_cursor>=0 && m.menu_cursor<m.menu_count && m.menu[m.menu_cursor].name);
        seen|=1u<<m.menu_cursor;
        memcpy(old,bitmap[1],sizeof(old));
        ui_repaint();
        frame();
        assert(!memcmp(old,bitmap[1],sizeof(old)));
    }
    assert(seen==all);
    while (m.menu_cursor<8) press(KEY_RIGHT);
    snprintf(name,sizeof(name),"xmenu2-%s",id);
    snapshot(name);
    press(KEY_B);
}

static void remap_matrix(void)
{
    // Use the centers of the visible key/action cells, independently of
    // the hit-test code. "None" is chosen last: we finish with every key disabled.
    uint8_t expected[BIND_COUNT] = {0};
    press(KEY_START);
    press(KEY_X);
    press(KEY_X);
    press(KEY_DOWN);
    press(KEY_A);
    assert(m.settings_page==PAGE_INPUT && m.bind_slot==0 && m.bind_choice==-1);
    for (int key=0; key<BIND_COUNT; key++)
        for (int k=1; k<=FN_COUNT; k++)
        {
            const int fn=k<FN_COUNT ? k : FN_OFF;
            tap(33+63*(key%4), 46+46*(key/4));
            assert(m.bind_slot==key && m.bind_choice==binding_action(&m.prefs,key)-1);
            tap(33+63*((fn-1)%4), 38+28*((fn-1)/4));
            expected[key]=fn;
            assert(m.bind_slot==key && m.bind_choice==-1);
            assert(!memcmp(m.prefs.binding,expected,sizeof(expected)));
            assert(binding_action(&m.prefs,key)==fn);
        }
    press(KEY_START);
    assert(m.mode==MODE_PLAYER);
    int db=m.vol_db, view=m.top_view;
    const unsigned buttons[]={KEY_A,KEY_B,KEY_X,KEY_Y,KEY_LEFT,KEY_RIGHT,
                              KEY_UP,KEY_DOWN,KEY_L,KEY_R};
    for (unsigned i=0; i<sizeof(buttons)/sizeof(*buttons); i++)
    {
        press(buttons[i]);
        assert(running && m.mode==MODE_PLAYER && !m.menu_count && m.vol_db==db && m.top_view==view);
    }
    // START, menu navigation and the reset button remain reachable.
    press(KEY_START);
    tap(160,33);
    tap(120,92);
    for (int key=BIND_COUNT-1; key>=0; key--)
    {
        tap(33+63*(key%4), 46+46*(key/4));
        assert(m.bind_slot==key && m.bind_choice==FN_OFF-1);
        if (key%2) press(KEY_X);
        else tap(210,177);
        expected[key]=FN_DEFAULT;
        assert(m.bind_choice==-1 && !memcmp(m.prefs.binding,expected,sizeof(expected)));
    }
    press(KEY_START);
    assert(m.mode==MODE_PLAYER && running);
    puts("Remap PASS: 12 inputs x 18 actions, all off, recovery, per-key reset by touch and X");
}

static void preferences(void)
{
    unsigned silent = test_cues;
    press(KEY_START);
    tap(160,33); // Input
    assert(m.settings_page==PAGE_INPUT && !language_en);
    tap(199,62);
    assert(language_en && m.prefs.english);
    snapshot("input-en");
    tap(120,92);
    assert(m.bind_slot==0 && m.bind_choice==-1);
    tap(158,49); // X
    assert(m.bind_slot==BIND_X && m.bind_choice==FN_MENU-1);
    snapshot("functions-en");
    tap(95,122); // Shuffle
    assert(m.bind_choice==-1 && binding_action(&m.prefs,BIND_X)==FN_SHUFFLE);
    press(KEY_X);
    assert(!m.prefs.binding[BIND_X] && binding_action(&m.prefs,BIND_X)==FN_MENU);
    press(KEY_A);
    press(KEY_UP);
    press(KEY_LEFT); press(KEY_UP);
    assert(m.bind_choice==FN_SHUFFLE-1);
    press(KEY_A);
    tap(160,131); // Hold L
    tap(220,74);  // Vol -
    assert(binding_action(&m.prefs,BIND_HOLD_L)==FN_QUIETER);
    snapshot("bindings-en");
    press(KEY_B);
    tap(213,118); // Lid lock
    assert(m.prefs.lid_lock && m.bind_slot==-1);
    tap(16,32);   // Sound
    assert(test_cues==silent && m.prefs.effects==FX_IDLE);
    fill();
    tap(191,106); // Soft
    assert(m.prefs.effects==FX_SOFT && test_volume>0 && test_volume<=7 && test_sound);
    int old_db = m.vol_db;
    app_do(ACT_VOLUME_SET,-41);
    press(KEY_DOWN);
    assert(!test_sound && !test_volume);
    app_do(ACT_VOLUME_SET,old_db);
    press(KEY_UP);
    assert(test_volume>0);
    snapshot("sound-en");
    assert(m.prefs.start_sound);        // the sixth row, on this page only
    tap(120,174);
    assert(!m.prefs.start_sound && m.settings_row==5);
    press(KEY_RIGHT);
    assert(m.prefs.start_sound);
    press(KEY_DOWN);
    assert(m.settings_row==0);
    press(KEY_UP);
    press(KEY_LEFT);
    assert(!m.prefs.start_sound && m.settings_row==5);
    tap(111,152);
    assert(m.eq_page);
    snapshot("eq-en");
    press(KEY_B);
    tap(99,33); // Display
    tap(98,147);
    assert(m.prefs.still);
    tap(230,176);
    assert(m.prefs.saver==SAVER_CLOCK);
    snapshot("display-en");
    tap(180,176);
    assert(m.saver==SAVER_CLOCK && test_power==(PM_BACKLIGHT_TOP|POWER_2D_B));
    snapshot("clock-en");
    uint16_t digit[62*256];
    memcpy(digit, bitmap[0]+47*256, sizeof(digit));
    rtc_error = 1;
    frame();
    assert(memcmp(digit, bitmap[0]+47*256, sizeof(digit)));
    memcpy(digit, bitmap[0]+47*256, sizeof(digit));
    rtc_error = 2;
    frame();
    assert(!memcmp(digit, bitmap[0]+47*256, sizeof(digit)));
    tap(120,61);
    rtc_error = 0;
    frame();
    assert(!m.saver && test_power==15 && m.theme_cursor==-1);
    tap(230,175);
    tap(180,175);
    assert(m.saver==SAVER_TRACK && running);
    snapshot("track-en");
    // Identical titles do not imply the same queue position.
    uint16_t header[256*13];
    memcpy(header, bitmap[0] + 27*256, sizeof(header));
    rtc_error = 1;
    frame();
    assert(memcmp(header, bitmap[0] + 27*256, sizeof(header)));
    rtc_error = 0;
    frame();
    assert(!memcmp(header, bitmap[0] + 27*256, sizeof(header)));
    m.np.index++;
    ui_draw(&m);
    assert(memcmp(header, bitmap[0] + 27*256, sizeof(header)));
    frame();
    assert(!memcmp(header, bitmap[0] + 27*256, sizeof(header)));
    press(KEY_SELECT);
    assert(m.mode==MODE_SETTINGS && !m.saver && test_power==15);
    const char *names[]={"analog","vinyl","night","cassette"};
    for (int i=SAVER_ANALOG;i<SAVER_COUNT;i++)
    {
        tap(230,175);
        assert(m.prefs.saver==i);
        tap(180,175);
        assert(m.saver==i && running && test_power==6);
        snapshot(names[i-SAVER_ANALOG]);
        static uint16_t still_frame[192*256], updated[192*256];
        memcpy(still_frame,bitmap[0],sizeof(still_frame));
        rtc_second=36;
        m.np.pos_ms+=1500;
        ui_draw(&m);
        assert(!memcmp(still_frame,bitmap[0],sizeof(still_frame)));
        m.prefs.still=false;
        m.economy=false;
        ui_repaint();
        ui_draw(&m);
        memcpy(still_frame,bitmap[0],sizeof(still_frame));
        rtc_second=37;
        m.np.pos_ms+=500;
        ui_draw(&m);
        memcpy(updated,bitmap[0],sizeof(updated));
        assert(memcmp(still_frame,updated,sizeof(updated)));
        ui_repaint();
        ui_draw(&m);
        assert(!memcmp(updated,bitmap[0],sizeof(updated)));
        if (i==SAVER_TAPE)
        {
            // One revolution later both the label and spokes match, the tape has moved.
            m.np.len_ms=8000;
            m.np.pos_ms=0;
            ui_draw(&m);
            memcpy(still_frame,bitmap[0],sizeof(still_frame));
            m.np.pos_ms=8000;
            ui_draw(&m);
            assert(memcmp(still_frame+54*256,bitmap[0]+54*256,48*256*sizeof(uint16_t)));
            memcpy(updated,bitmap[0],sizeof(updated));
            ui_repaint();
            ui_draw(&m);
            assert(!memcmp(updated,bitmap[0],sizeof(updated)));
        }
        rtc_second=0;
        rtc_error=1;
        frame();
        rtc_error=0;
        frame();
        tap(130,99);
        assert(!m.saver && test_power==15 && running);
    }
    tap(230,175);
    assert(!m.prefs.saver);
    tap(130,175);
    assert(m.prefs.saver==SAVER_TAPE);
    app_do(ACT_SAVER,SAVER_TRACK);
    tap(220,33);
    snapshot("device-en");
    press(KEY_START);
    assert(m.mode==MODE_PLAYER && running);
    snapshot("player-en");
    bool before=m.shuffle;
    press(KEY_X);
    assert(m.shuffle!=before && !m.menu_count);
    press(KEY_X);
    int volume=m.vol_db;
    input(KEY_L, KEY_L, 0);
    for (int i=0;i<35;i++) input(0, KEY_L, 0);
    input(0,0,KEY_L);
    assert(m.vol_db==volume-1);
    app_do(ACT_VOLUME_SET,volume);
    int index=m.np.index;
    app_lid(true);
    unsigned chord = KEY_SELECT|KEY_START|KEY_L|KEY_R;
    input(chord|KEY_LID,chord|KEY_LID,0);
    input(0,KEY_LID,chord);
    input(KEY_R,KEY_R|KEY_LID,0);
    input(0,KEY_LID,KEY_R);
    input(KEY_SELECT,KEY_SELECT|KEY_LID,0);
    for (int i=0;i<63;i++) input(0,KEY_SELECT|KEY_LID,0);
    app_lid(false);
    input(0,0,KEY_SELECT|KEY_LID);
    assert(!m.locked && !app_exit_requested() && m.np.index==index && test_power==15 && running);
    app_do(ACT_SEARCH,0);
    frame();
    assert(m.mode==MODE_LIBRARY && m.library->keyboard==KBD_EN);
    snapshot("keys-en");
    press(KEY_X);
    assert(m.library->keyboard==KBD_KO && !strcmp(library_key(10),"ㅂ"));
    press(KEY_B);
    app_do(ACT_SHOW_PLAYER,0);
    app_do(ACT_MOTION,1);
    app_activity();
    seconds(6);
    assert(!m.saver && test_power==15);
    seconds(1);
    assert(m.saver==SAVER_TRACK && test_power==6);
    static uint16_t saved_bottom[256*192];
    memcpy(saved_bottom,bitmap[1],sizeof(saved_bottom));
    // Blank behind the dark backlight, as before the screen was composed.
    for (int i=0;i<256*192;i++) assert(!saved_bottom[i]);
    seconds(3);
    assert(!memcmp(saved_bottom,bitmap[1],sizeof(saved_bottom)));
    press(KEY_A);
    assert(!m.saver && test_power==15 && running);
    seconds(7);
    assert(m.saver==SAVER_TRACK);
    seconds(8);
    assert(!m.saver && !test_power && !m.screens_visible);
    press(KEY_A);
    assert(test_power==15 && running);
    app_do(ACT_SAVER_PREVIEW,0);
    frame();
    app_lid(true);
    frame();
    assert(!test_power && !m.saver);
    app_lid(false);
    frame();
    assert(test_power==15 && !m.saver);
    // Off means off, with and without a screen timeout, by touch, by D-pad
    // and from the saver itself.
    app_do(ACT_IDLE,0);
    seconds(29);
    assert(!m.saver);
    seconds(1);
    assert(m.saver==SAVER_TRACK);
    snapshot("saver-hint");
    app_do(ACT_LANGUAGE,0);
    snapshot("saver-hint-ko");
    app_do(ACT_LANGUAGE,1);
    press(KEY_X);
    assert(!m.saver && !m.prefs.saver && test_power==15 && m.mode==MODE_PLAYER && !m.menu_count && m.notice);
    snapshot("saver-off");
    seconds(200);
    assert(!m.saver && test_power==15 && running);
    app_do(ACT_IDLE,1);
    seconds(14);
    assert(!m.saver && test_power==15);
    seconds(1);
    assert(!m.saver && !test_power);
    press(KEY_A);
    assert(test_power==15 && running);
    app_do(ACT_IDLE,0);
    app_do(ACT_SHOW_SETTINGS,1);
    frame();
    tap(99,33);
    tap(230,176);
    assert(m.mode==MODE_SETTINGS && m.prefs.saver==SAVER_CLOCK);
    snapshot("saver-row-on");
    app_do(ACT_LANGUAGE,0);
    snapshot("saver-row-on-ko");
    tap(98,176);
    assert(!m.prefs.saver && m.settings_row==4 && !m.saver);
    snapshot("saver-row-off-ko");
    app_do(ACT_LANGUAGE,1);
    snapshot("saver-row-off");
    seconds(60);
    assert(!m.saver && test_power==15);
    press(KEY_RIGHT);
    assert(m.prefs.saver==SAVER_CLOCK);
    press(KEY_LEFT);
    assert(!m.prefs.saver);
    seconds(60);
    assert(!m.saver && test_power==15);
    // A preview with the saver off has nothing to turn off: X returns.
    press(KEY_A);
    assert(m.saver==SAVER_CLOCK && !m.prefs.saver);
    press(KEY_X);
    assert(!m.saver && !m.prefs.saver && m.mode==MODE_SETTINGS && m.settings_page==PAGE_DISPLAY);
    app_do(ACT_SAVER,SAVER_TRACK);
    app_do(ACT_IDLE,1);
    press(KEY_START);
    assert(m.mode==MODE_PLAYER && running);
    puts("Settings PASS: both languages, touch/key edits, restore defaults, hold, lid lock, saver power/wake/timeout/off, missing RTC");
}

static void settle(int frames)
{
    for (int i=0;i<frames;i++) frame();
    assert(!flow_moving());
    assert(flow_pos()==m.br->cursor*256);
}

static void covers(void)
{
    assert(m.mode==MODE_BROWSER && m.list_flow && m.br->count==35);
    int mid=16;
    // Jump over both banks, then idle to fill all 21 nearby slots.
    app_do(ACT_LIST_SELECT,mid);
    settle(84);
    snapshot("covers");
    assert(media_pv_loaded && media_pv_ok && media_pv_index==mid);
    assert(mock_uploads>=23 && mock_draws>100 && mock_flushes>10);
    assert(VRAM_D[10*64+20] && VRAM_B[10*64+20]);
    for (int x=93;x<=163;x++) assert(flow_hit(m.br,x,78)==mid);
    assert(flow_hit(m.br,128,14)==-1);
    assert(flow_hit(m.br,128,142)==-1);
    int side=flow_hit(m.br,185,78);
    assert(side==mid+1);
    tap(185,78);
    settle(45);
    assert(m.br->cursor==side);
    unsigned stable=mock_uploads;
    settle(15);
    assert(mock_uploads==stable);
    test_touch=(touchPosition){197,77};
    input(KEY_TOUCH,KEY_TOUCH,0);
    for (int x=185;x>=30;x-=11)
    {
        test_touch.px=x;
        input(0,KEY_TOUCH,0);
    }
    input(0,0,KEY_TOUCH);
    assert(m.br->cursor>side);
    settle(80);
    assert(mock_uploads>stable);
    unsigned rev=m.br->revision;
    app_do(ACT_LIST_ROOT,0);
    frame();
    assert(m.br->revision!=rev && !flow_pos());
    app_do(ACT_LIST_SELECT,mid);
    frame();
    assert(flow_moving());
    press(KEY_Y);
    assert(!m.list_flow && !flow_moving() && !(REG_DISPCNT&DISPLAY_BG0_ACTIVE));
    for (int i=0;i<5;i++) frame();
    assert(media_pv_ok);
    press(KEY_Y);
    settle(66);
    tap(128,78);
    frame();
    assert(m.mode==MODE_PLAYER && running && m.np.valid && media_np_ok);
    assert(!memcmp(media_np_art,media_pv_art,96*96*2));
    snapshot("art");
    app_do(ACT_SHOW_QUEUE,0);
    frame();
    naming_flow();
    app_do(ACT_LIBRARY_HOME,0);
    frame();
    tap(80,158);
    assert(m.mode==MODE_LIBRARY && m.library->page==LIB_LISTS && m.library->count==1);
    int ignored;
    assert(!strcmp(library_row(0,&ignored),"DSi-0001.m3u8"));
    seconds(4);
    snapshot("saved");
    press(KEY_A);
    assert(m.mode==MODE_PLAYER && player_queue_len()==35 && player_queue_pos()==0);
    // SELECT cancels an unfinished shoulder tap. A subsequent R still
    // works with dark screens, even after the two buttons overlapped.
    input(KEY_R,KEY_R,0);
    input(KEY_SELECT,KEY_SELECT|KEY_R,0);
    input(0,KEY_R,KEY_SELECT);
    input(0,0,KEY_R);
    assert(!m.screens_visible && player_queue_pos()==0);
    press(KEY_R);
    assert(!m.screens_visible && player_queue_pos()==1);
    press(KEY_Y);
    assert(m.screens_visible && m.top_view==0);
    unsigned chord=KEY_START|KEY_SELECT;
    unlock();
    assert(m.locked);
    input(chord,chord,0);
    for (int i=0;i<65;i++) input(0,chord,0);
    assert(!m.locked && !app_exit_requested());
    input(0,0,chord);
    input(chord,chord,0);
    assert(app_exit_requested());
    puts("Input PASS: wake, shoulder cancel, dark skip, locked exit chord");
    library_free();
    puts("Flow PASS: live geometry, VRAM B/D, idle uploads, bank rotation, touch, hide, reopen, play");
}

#include "test_view.inc"

// Hold the stylus or a key for n more frames. Input arrives on each of
// them; a held key repeats as with keysSetRepeat(20,5). The motion clock
// runs, so the short tab and button animations end as on the console.
void ui_test_time(uint32_t ticks);
static uint32_t tour_ticks;
static void hold(unsigned key, int n)
{
    for (int i=0;i<n;i++)
    {
        ui_test_time(tour_ticks+=BUS_CLOCK/60);
        app_activity();
        app_model(&m,false);
        app_controls(&m,0,key,0,i>=20 && i%5==0 ? key : 0);
        player_tick();
        frame();
    }
}

// The stylus at rest changes nothing, so nothing may be redrawn.
static unsigned rested;
static void rest(int x, int y)
{
    test_touch=(touchPosition){x,y};
    input(KEY_TOUCH,KEY_TOUCH,0);
    hold(KEY_TOUCH,30);
    unsigned shown=presents, drawn=frames_drawn;
    hold(KEY_TOUCH,40);
    assert(presents==shown && frames_drawn==drawn);
    rested+=40;
    input(0,0,KEY_TOUCH);
}

static void drag(int x0, int y0, int x1, int y1, int steps)
{
    test_touch=(touchPosition){x0,y0};
    input(KEY_TOUCH,KEY_TOUCH,0);
    for (int i=1;i<=steps;i++)
    {
        test_touch=(touchPosition){x0+(x1-x0)*i/steps,y0+(y1-y0)*i/steps};
        hold(KEY_TOUCH,1);
    }
    input(0,0,KEY_TOUCH);
}

static void tour_end(const char *name)
{
    assert(frame_log && !fclose(frame_log));
    frame_log=NULL;
    assert(frames_drawn>=60 && primitives>1000);
    if (direct_mode)
    {
        // The defect: with one bitmap per LCD nearly every redraw passes
        // through cleared and half-drawn states that the LCD can scan out.
        assert(!presents && frames_torn*10>=frames_drawn*8);
        printf("%s reproduced in place: %u frames drawn through visible half-drawn states, %u changed the screen\n",
               name,frames_torn,frames_drawn);
    }
    else
    {
        assert(!frames_torn && presents>=frames_drawn);
        printf("%s PASS: %u redrawn frames, each shown in one copy; %u resting frames without a redraw\n",
               name,frames_drawn,rested);
    }
}

// Every kind of bottom page while the stylus and keys are in use. Run once
// composed and once in place: test_ui.sh compares the two frame logs.
static void compose_tour(void)
{
    assert((frame_log=fopen("frames.txt","w")));
    assert(m.mode==MODE_BROWSER && m.list_flow && m.br->count==2);
    press(KEY_RIGHT);
    press(KEY_LEFT);
    press(KEY_Y);
    assert(!m.list_flow);
    rest(120,150);
    input(KEY_DOWN,KEY_DOWN,0);
    hold(KEY_DOWN,46);
    input(0,0,KEY_DOWN);
    drag(100,40,100,150,24);
    // Read test: each progress call replaces the whole page.
    for (int pass=0;pass<4;pass++)
        for (int i=1;i<=12;i++)
        {
            watch_begin(true);
            ui_read_progress("01.mp3",pass,i*100,1200);
            watch_end();
            assert(direct_mode || frame_presents==1);
        }
    read_report_t report={.ok=true,.reference=0xa72f57be};
    for (int i=0;i<4;i++) report.rows[i]=(read_result_t){.state=READ_OK,.kib_s=823,.p95_ms=3,.max_us=3900,.crc=report.reference};
    watch_begin(true);
    ui_read_result("01.mp3",&report);
    watch_end();
    static uint16_t page[256*192];
    memcpy(page,bitmap[1],sizeof(page));
    ui_repaint();
    // The redraw replaces the page in one copy; no blank frame before it.
    assert(kept_bottom==!direct_mode && !memcmp(page,bitmap[1],sizeof(page)));
    frame();
    assert(memcmp(page,bitmap[1],sizeof(page)));
    // Player: progress while playing, then a seek drag on a paused track.
    app_do(ACT_LIST_SELECT,0);
    frame();
    press(KEY_A);
    assert(m.mode==MODE_PLAYER && m.np.valid);
    seconds(3);
    for (int i=0;i<30;i++) { fill(); app_stats(BUS_CLOCK/10,0); hold(0,1); }
    if (m.np.state==PS_PLAYING) app_do(ACT_PLAY_PAUSE,0);
    frame(); frame();
    assert(m.np.state==PS_PAUSED);
    drag(30,46,220,46,30);
    press(KEY_X);
    assert(m.menu_count);
    for (int i=0;i<m.menu_count;i++) press(KEY_RIGHT);
    press(KEY_B);
    app_do(ACT_SHOW_QUEUE,0);
    frame();
    assert(m.mode==MODE_QUEUE);
    input(KEY_DOWN,KEY_DOWN,0);
    hold(KEY_DOWN,30);
    input(0,0,KEY_DOWN);
    // The keyboard: keys, slides, a moving caret and the page switches.
    app_do(ACT_SEARCH,0);
    frame();
    assert(m.library->page==LIB_KEYBOARD);
    type_text("ㅎㅏㄴㄱㅡㄹ ab");
    input(KEY_RIGHT,KEY_RIGHT,0);
    hold(KEY_RIGHT,40);
    input(0,0,KEY_RIGHT);
    drag(20,120,230,120,20);
    press(KEY_L);
    press(KEY_L);
    press(KEY_Y);
    tap_key(CAP_SYMBOL);
    tap_key(CAP_SHIFT);
    tap_key(CAP_SYMBOL);
    press(KEY_X);
    press(KEY_B);
    app_do(ACT_SHOW_QUEUE,0);
    frame();
    press(KEY_B);
    press(KEY_START);
    assert(m.mode==MODE_SETTINGS);
    for (int p=0;p<PAGE_COUNT;p++)
    {
        tap(p*64+32,34);
        assert(m.settings_page==p);
        rest(p*64+32,34);
    }
    tap(32,34);
    tap(116,152);
    assert(m.eq_page);
    drag(60,150,60,60,20);
    drag(180,60,180,150,20);
    press(KEY_B);
    press(KEY_X);
    tap(94,35);
    press(KEY_A);
    assert(m.theme_cursor>=0 && skin_count()>9);
    for (int i=0;i<skin_count()+3;i++)
    {
        for (int j=0;j<11;j++) frame();
        press(KEY_RIGHT);
    }
    // Another pack: new fonts and chrome, the whole screen in one copy.
    press(KEY_A);
    for (int j=0;j<3;j++) frame();
    assert(m.theme_cursor<0);
    app_do(ACT_LANGUAGE,!language_en);
    assert(kept_bottom==!direct_mode);
    frame();
    press(KEY_B);
    press(KEY_B);
    tour_end("Bottom screen");
}

#ifdef MUSIC_WIFI
// The Wi-Fi panel with a scripted link state: no radio, sockets or TLS.
// pc_link.twl.c itself is built for the console only.
static pc_view link_view = {.result=-1};
static bool link_panel;
static unsigned link_inputs;
const pc_view *pc_status(void) { return &link_view; }
bool pc_visible(void) { return link_panel; }
bool pc_waiting(void) { return false; }
bool pc_transferring(void) { return link_view.transfer; }
void pc_tick(void) {}
void pc_shutdown(void) {}
void pc_open(void)
{
    link_panel=true;
    link_view.phase=PC_READY;
    link_view.revision++;
    ui_repaint();
}
void pc_input(uint32_t down, uint32_t repeat)
{
    (void)repeat;
    link_inputs++;
    if (down&KEY_B) { link_panel=false; ui_repaint(); }
}

static void panel_tour(void)
{
    static const pc_phase phases[]={PC_READY,PC_STARTING,PC_SEARCH,PC_SELECT,PC_JOIN,PC_DHCP,PC_DISCOVER,PC_MANUAL,
                                    PC_CALL,PC_TLS,PC_SIGNIN,PC_LIVE,PC_NO_AP,PC_NO_SERVER,PC_CLOSED,PC_IDLE};
    assert((frame_log=fopen("frames.txt","w")));
    press(KEY_Y);
    app_do(ACT_WIFI,0);
    assert(pc_visible() && kept_bottom==!direct_mode);
    frame();
    strcpy(link_view.ssid,"Home 2.4G");
    link_view.choices=3;
    link_view.ip=0xC0A80017;
    link_view.peer=0xC0A80002;
    for (unsigned i=0;i<sizeof(phases)/sizeof(*phases);i++)
    {
        link_view.phase=phases[i];
        link_view.revision++;
        frame();
        assert(direct_mode || frame_presents==1);
        // Input reaches the panel on every frame of contact. Above the
        // button row it changes nothing, so nothing may be redrawn.
        unsigned calls=link_inputs;
        rest(128,100);
        assert(link_inputs>=calls+44);
        char name[32];
        snprintf(name,sizeof(name),"panel-%u",(unsigned)phases[i]);
        snapshot(name);
    }
    // Stylus and keys on the two pages that take input.
    link_view.phase=PC_SELECT;
    for (int i=0;i<12;i++)
    {
        link_view.choice=(link_view.choice+1)%link_view.choices;
        link_view.revision++;
        hold(KEY_TOUCH,3);
    }
    link_view.phase=PC_MANUAL;
    for (int i=0;i<24;i++)
    {
        link_view.octet=i&3;
        link_view.peer+=1u<<(8*(i&3));
        link_view.invalid_ip=i%7==6;
        link_view.revision++;
        hold(KEY_TOUCH,2);
    }
    // The song the PC left: in the panel as soon as it arrives, gone when it
    // turns out that the card does not have it.
    static const resume_t left={.song="Music/none.mp3",.title="바다까지 걸어서",.artist="오후네시",.at=192400,.len=251};
    link_view.phase=PC_LIVE;
    link_view.result=-1;
    resume_arrived(&left);
    snapshot("panel-offer");
    assert(resume_offer() && strstr(resume_line(),"3:12"));
    resume_take();
    snapshot("panel-no-song");
    assert(!resume_offer() && resume_line());
    // A revision on every frame while the stylus is down: what the input
    // handler counted up to 0.53, and what transfer progress still does.
    link_view.phase=PC_LIVE;
    link_view.transfer=link_view.receiving=true;
    link_view.size=6u<<20;
    strcpy(link_view.filename,"Albums/Night Drive/01 Opening.flac");
    test_touch=(touchPosition){128,100};
    input(KEY_TOUCH,KEY_TOUCH,0);
    unsigned torn0=frames_torn, drawn0=frames_drawn;
    for (int i=1;i<=90;i++)
    {
        link_view.done=(uint32_t)((uint64_t)link_view.size*i/90);
        link_view.rate=700u<<10;
        link_view.revision++;
        hold(KEY_TOUCH,1);
        assert(direct_mode || frame_presents==1);
    }
    input(0,0,KEY_TOUCH);
    assert(frames_drawn-drawn0==90 && frames_torn-torn0==(direct_mode ? 90u : 0u));
    snapshot("panel-transfer");
    link_view.transfer=false;
    link_view.result=LINK_OK;
    link_view.revision++;
    frame();
    press(KEY_B);
    assert(!pc_visible() && m.mode==MODE_BROWSER);
    tour_end("Wi-Fi panel");
}
#endif

#include "drawer_script.inc"

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[argc-1], "direct")) { direct_mode = deny_buffer = true; argc--; }
    ui_init();
    deny_buffer = false;
    player_init();
    assert(app_init(true));
    app_restore();
    app_model(&m,false);
    ui_startup(&m);
    ui_repaint();
    assert(kept_bottom == !direct_mode);
    frame();
    if (argc > 1 && !strcmp(argv[1], "drawer")) { script_run(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "compose")) { compose_tour(); return 0; }
#ifdef MUSIC_WIFI
    if (argc > 1 && !strcmp(argv[1], "panel")) { panel_tour(); return 0; }
#endif
    if (argc > 1 && !strcmp(argv[1], "matrix")) { viewer_matrix(false); return 0; }
    if (argc > 1 && !strcmp(argv[1], "extras")) { viewer_matrix(true); return 0; }
    if (argc > 1 && !strcmp(argv[1], "view")) { viewer_test(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "many"))
    {
        // Every standard pack (tools/themes.txt), a user pack and a corrupt
        // one that sorts last. The expected cells follow from the count, so
        // a longer theme list needs no new numbers here.
        int n = skin_count(), tape = skin_find("tape"), bad = skin_find("zzbad");
        int pages = (n + 8) / 9;
        assert(n > 9 && n <= 32 && bad == n - 1 && skin_find("extra1") >= 0);
        if (argc > 2) assert(n == atoi(argv[2]));
        assert(tape >= 0 && m.theme == tape && skin_current() == tape);
        press(KEY_START);
        press(KEY_X);
        press(KEY_A);
        assert(m.theme_cursor == tape);
        for (int i = 0; i < 10; i++) frame();
        snapshot("themes-many");
        int column = tape % 3, rows = (n + 2 - column) / 3;
        press(KEY_DOWN);
        assert(m.theme_cursor == column + (tape / 3 + 1) % rows * 3);
        press(KEY_UP);
        assert(m.theme_cursor == tape);
        int back = (tape / 9 + pages - 1) % pages * 9 + tape % 9;
        if (back >= n) back = n - 1;
        tap(200, 175);
        assert(m.theme_cursor == back);
        int forth = (back / 9 + 1) % pages * 9 + back % 9;
        if (forth >= n) forth = n - 1;
        tap(229, 175);
        assert(m.theme_cursor == forth);
        // Every page, with its header count, then the corrupt pack on the last.
        for (int i = 0; i < n; i++)
        {
            press(KEY_RIGHT);
            assert(m.theme_cursor == (forth + 1 + i) % n);
        }
        while (m.theme_cursor != bad) press(KEY_RIGHT);
        for (int i = 0; i < 10; i++) frame();
        snapshot("themes-last");
        int cells = n - bad / 9 * 9;
        if (cells < 9)
        {
            tap(3 + cells % 3 * 84 + 41, 25 + cells / 3 * 46 + 21); // empty cell
            assert(m.theme_cursor == bad);
        }
        press(KEY_A);
        assert(m.theme_cursor == bad && skin_current() == tape && m.theme == tape && m.notice);
        press(KEY_RIGHT);
        press(KEY_A);
        assert(skin_current() == 0 && m.theme_cursor == -1);
        printf("Chooser PASS: %d packs on %d pages, restore by ID, empty cell, corrupt pack and recovery\n", n, pages);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "flat"))
    {
        assert(!skin_count() && !m.theme);
        press(KEY_START);
        press(KEY_X);
        press(KEY_A);
        assert(m.theme_cursor == -1 && m.theme == 1);
        tap(153, 64);
        assert(m.theme_cursor == -1 && !m.theme);
        puts("Built-in bright and dark fallback PASS");
        return 0;
    }
    if (argc>1 && !strcmp(argv[1],"covers")) { covers(); return 0; }
    if (argc > 1 && !strcmp(argv[1],"restore"))
    {
        assert(skin_current() == skin_count() - 1);
        assert(m.mode==MODE_PLAYER && m.np.valid && m.np.state==PS_PAUSED && m.favorite);
        assert(m.np.pos_ms >= 3250 && m.np.pos_ms <= 3251 && m.idle==1 && m.block==3);
        assert(collection_count(STARS)==1 && collection_count(HISTORY)>=1);
        library_free();
        assert(language_en && m.prefs.english && m.prefs.lid_lock && !m.prefs.still);
        assert(m.prefs.saver==SAVER_TRACK && m.prefs.effects==FX_SOFT && !m.saver);
        assert(m.prefs.binding[BIND_X]==FN_SHUFFLE && m.prefs.binding[BIND_HOLD_L]==FN_QUIETER);
        assert(m.prefs.top_cycle==9 && !m.prefs.start_sound);
        assert(m.top_view==0);
        press(KEY_Y); assert(m.top_view==3);
        press(KEY_Y); assert(m.top_view==0);
        puts("UI restore PASS");
        return 0;
    }
    assert(m.mode==MODE_BROWSER && m.list_flow && m.br->count==2);
    press(KEY_Y);
    assert(!m.list_flow);
    // Waking on a key consumes the entire tap, including the release.
    press(KEY_SELECT);
    assert(!m.screens_visible);
    press(KEY_Y);
    assert(m.screens_visible && !m.list_flow);
    snapshot("folder");
    assert(!diagnostics_count());
    ui_read_progress("01.mp3",2,600,1000);
    snapshot("read-progress");
    read_report_t example={.ok=true, .reference=0xa72f57be};
    for (int i=0;i<4;i++) example.rows[i]=(read_result_t){
        .state=READ_OK,.kib_s=823+i*251,.p95_ms=3u<<i,.max_us=3900u<<i,.crc=example.reference};
    ui_read_result("01.mp3",&example);
    snapshot("read-results");
    example.rows[2].state=READ_IO_ERROR;
    example.rows[3].state=READ_CRC_ERROR;
    example.ok=false;
    ui_read_result("01.mp3",&example);
    snapshot("read-errors");
    ui_repaint();
    test_keys_down=KEY_A;
    app_do(ACT_READ_CHECK,0);
    assert(access("fat:/_dsimusic/Read-0001.txt",F_OK));
    test_keys_down=KEY_X;
    app_do(ACT_READ_CHECK,0);
    test_keys_down=KEY_TOUCH;
    test_touch=(touchPosition){48,170};
    app_do(ACT_READ_CHECK,0);
    assert(!access("fat:/_dsimusic/Read-0002.txt",F_OK));
    test_touch=(touchPosition){206,179};
    app_do(ACT_READ_CHECK,0);
    assert(access("fat:/_dsimusic/Read-0003.txt",F_OK));
    test_keys_down=KEY_A;
    assert(!access("fat:/_dsimusic/Read-0001.txt",F_OK));
    seconds(3);
    tap(92,10);
    assert(m.mode==MODE_LIBRARY && m.library->page==LIB_HOME);
    // The first visit looks for music by itself, and says so on every page.
    assert(library_filling() && !catalog_count());
    snapshot("library-first");
    press(KEY_A);
    for (int i=0;i<200 && !catalog_status()->found;i++) library_step();
    assert(m.library->page==LIB_TITLES && !m.library->count && library_scanning());
    snapshot("library-filling");
    press(KEY_Y);
    assert(m.library->page==LIB_KEYBOARD && !m.library->matches);
    snapshot("search-filling");
    press(KEY_B);
    app_do(ACT_SCAN,0);
    assert(!catalog_busy() && !library_filling() && m.mode==MODE_LIBRARY && m.library->page==LIB_HOME);
    press(KEY_A);
    seconds(3);
    snapshot("library-none");
    tap(120,110);
    assert(library_scanning() && m.library->page==LIB_HOME);
    for (int i=0;i<100 && catalog_busy();i++) app_background();
    assert(catalog_count()==3 && m.library->count==8);
    press(KEY_UP);
    // Home row zero is clamped, touch the last row to start a two-volume scan.
    tap(100,176);
    assert(catalog_busy());
    for (int i=0;i<100 && catalog_busy();i++) app_background();
    assert(catalog_count()==3 && !catalog_busy());
    seconds(3);
    snapshot("library");
    const library_page_t sections[]={LIB_TITLES,LIB_GROUPS,LIB_GROUPS,LIB_GROUPS,LIB_STARS,LIB_RECENT,LIB_LISTS};
    for (int i=0;i<7;i++)
    {
        tap(90,50+18*i);
        assert(m.library->page==sections[i]);
        if (sections[i]==LIB_GROUPS)
        {
            assert(m.library->count>0);
            press(KEY_A);
            assert(m.library->page==LIB_ALBUM && m.library->count>0);
            press(KEY_B);
        }
        press(KEY_B);
        assert(m.library->page==LIB_HOME && m.library->cursor==i);
    }
    press(KEY_DOWN);
    press(KEY_Y);
    assert(m.library->page==LIB_KEYBOARD);
    for (int k=0;k<20 && m.library->searching;k++) app_background();
    snapshot("all-songs");
    keyboard_touch();
    app_background();
    assert(m.library->matches==1);
    snapshot("search");
    press(KEY_START);
    assert(m.library->page==LIB_RESULTS && m.library->count==1);
    snapshot("match-details");
    press(KEY_A);
    assert(m.mode==MODE_PLAYER && m.np.valid && running);
    assert(!strcmp(m.np.info.tags.title,"MP3 제목"));
    tap(12,29);
    assert(m.favorite);
    app_do(ACT_SEEK_TO,3250);
    seconds(3);
    snapshot("player");
    press(KEY_Y);
    press(KEY_Y);
    assert(m.top_view == 2);
    assert(diagnostics_count()>=1 && diagnostics_count()<=3);
    for (unsigned i=0;i<LOG_WINDOWS+17;i++)
    {
        prof_max_io=BUS_CLOCK/10;
        prof_max_decode=BUS_CLOCK/8;
        prof_max_ui=BUS_CLOCK/50;
        assert(!prof_window_ui);
        prof_window_ui=(i%2) ? BUS_CLOCK/100 : BUS_CLOCK/200;
        // Fill past one complete rotation with a known, changing sample.
        app_stats(BUS_CLOCK, (uint64_t)BUS_CLOCK * (i+1) / 1000);
    }
    snapshot("diagnostics");
    press(KEY_X);
    press(KEY_DOWN);
    assert(m.menu[m.menu_cursor].act==ACT_LOG_DETAIL);
    press(KEY_A);
    assert(m.diagnostics_detail);
    press(KEY_X); press(KEY_DOWN); press(KEY_A);
    assert(!m.diagnostics_detail);
    assert(diagnostics_count()==LOG_WINDOWS && access("fat:/_dsimusic/Play-0001.csv",F_OK));
    press(KEY_X);
    press(KEY_DOWN);
    press(KEY_RIGHT);
    assert(m.menu_cursor==3 && m.menu[3].act==ACT_LOG_WRITE);
    press(KEY_A);
    assert(!m.menu_count && m.notice && !strcmp(m.notice,"Play-0001.csv") && running);
    char second[40];
    assert(diagnostics_save(second,sizeof(second)) && !strcmp(second,"Play-0002.csv"));
    assert(!diagnostics_save(second,4));
    press(KEY_Y);
    assert(m.top_view==3);
    seconds(3);
    snapshot("analysis");
    press(KEY_Y);
    assert(m.top_view==0);
    press(KEY_X);
    assert(m.menu_count);
    snapshot("menu");
    assert(m.menu[3].act==ACT_PREPARE_SEEK);
    press(KEY_DOWN); press(KEY_RIGHT); press(KEY_A);
    assert(player_index_status()==0 && m.notice && running);
    app_background();
    assert(player_index_status()>0 && player_index_status()<100);
    snapshot("preparing");
    press(KEY_B);
    assert(m.mode==MODE_PLAYER && running && player_index_status()==SEEK_SCAN_IDLE);
    press(KEY_X); press(KEY_DOWN); press(KEY_RIGHT); press(KEY_A);
    for (int i=0;i<24 && player_index_status()!=SEEK_SCAN_DONE;i++) app_background();
    assert(player_index_status()==SEEK_SCAN_DONE && running);
    press(KEY_X);
    press(KEY_A);
    assert(m.mode==MODE_QUEUE);
    snapshot("queue");
    press(KEY_B);
    press(KEY_START);
    assert(m.mode==MODE_SETTINGS);
    snapshot("settings");
    tap(116,152);
    assert(m.eq_page);
    press(KEY_X);
    press(KEY_RIGHT);
    press(KEY_UP);
    assert(m.eq_on && m.eq_sel==1 && m.tone==TONE_OFF);
    snapshot("eq");
    // Y and the button beside the preset go through the sound modes.
    press(KEY_Y);
    assert(m.tone==TONE_RADIO && m.eq_page);
    tap(210,56);
    assert(m.tone==TONE_TAPE);
    snapshot("eq-cassette");
    tap(138,56);
    tap(20,56);
    assert(m.tone==TONE_TAPE && m.eq_on);
    for (int i=TONE_TAPE;i<TONE_COUNT;i++) press(KEY_Y);
    assert(m.tone==TONE_OFF);
    press(KEY_B);
    press(KEY_X);
    assert(m.settings_page == PAGE_DISPLAY);
    tap(221,35);
    assert(m.settings_page == PAGE_DEVICE);
    tap(202,144);
    tap(124,91);
    assert(m.block==3 && m.idle==1);
    snapshot("more");
    tap(94,35);
    int original = m.theme;
    press(KEY_A);
    assert(m.theme_cursor == original);
    press(KEY_RIGHT);
    assert(m.theme_cursor == (original + 1) % skin_count() && skin_current() == original);
    press(KEY_DOWN);
    assert(m.theme_cursor == (original + 4) % skin_count());
    press(KEY_B);
    assert(m.theme_cursor == -1 && skin_current() == original);
    tap(161,64);
    fill();
    for (int i=0; i<14; i++) frame();
    assert(m.theme_cursor == original);
    snapshot("themes");
    // Every preview must follow the highlighted cell without applying the
    // new theme. Include both pages and moves back to an already loaded tile.
    for (int i = 0; i < skin_count(); ++i)
    {
        int slot = m.theme_cursor % 9;
        int start = (30 + slot/3*46)*256 + 6 + slot%3*84;
        for (int j = 0; j < 11; ++j) frame();
        assert(skin_current() == original);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                assert(bitmap[0][(28+y)*256+24+x] == bitmap[1][start+y/2*256+x/2]);
        press(KEY_RIGHT);
    }
    assert(m.theme_cursor == original);
    tap(20,45);
    assert(m.theme_cursor == -1 && skin_current() == 0);
    tap(161,64);
    press(KEY_LEFT);
    tap(118,175); // the centre footer applies the preview, just like A
    assert(m.theme_cursor == -1 && skin_current() == skin_count() - 1);
    tap(231,64);
    assert(skin_current() == 0);
    app_do(ACT_THEME, original);
    press(KEY_B);
    press(KEY_B);
    assert(m.mode==MODE_PLAYER);
    // Releasing the stylus after a menu / lid transition must not seek.
    test_touch=(touchPosition){205,46};
    input(KEY_TOUCH,KEY_TOUCH,0);
    assert(ui_busy());
    input(KEY_X,KEY_X|KEY_TOUCH,0);
    assert(m.menu_count && !ui_busy());
    input(0,0,KEY_X|KEY_TOUCH);
    press(KEY_B);
    input(KEY_TOUCH,KEY_TOUCH,0);
    assert(ui_busy());
    app_lid(true);
    assert(!ui_busy());
    input(0,KEY_LID,KEY_TOUCH);
    app_lid(false);
    frame();
    assert(m.np.pos_ms<8000);
    // Exercise the whole transport, including stylus seek and loop release.
    tap(55,46);
    assert(m.np.pos_ms>1600 && m.np.pos_ms<3000);
    tap(116,63);
    tap(116,46);
    tap(116,63);
    assert(m.np.loop_phase==2);
    seconds(3);
    snapshot("loop");
    tap(116,63);
    assert(!m.np.loop_phase);
    unlock();
    assert(m.locked);
    press(KEY_A);
    assert(running);
    unlock();
    assert(!m.locked);
    app_lid(true);
    assert(!test_power && !app_screens_visible() && running);
    app_lid(false);
    assert(test_power==15);
    seconds(16);
    assert(!app_screens_visible() && !test_power);
    press(KEY_A);
    assert(test_power==15 && running);
    view_cycle_test();
    remap_matrix();
    preferences();
    app_do(ACT_LANGUAGE,0);
    app_do(ACT_SEEK_TO,3250);
    for(int i=0; i<skin_count(); i++)
    {
        app_do(ACT_THEME,i);
        snapshot(skin_id(i));
        assert(skin_current()==i);
        if (!strcmp(skin_id(i),"ipod"))
        {
            int old_db=m.vol_db;
            app_do(ACT_VOLUME_SET,-20);
            frame();
            bool was=running;
            test_touch=(touchPosition){128,52};
            input(KEY_TOUCH,KEY_TOUCH,0);
            test_touch=(touchPosition){168,68};
            input(0,KEY_TOUCH,0);
            input(0,0,KEY_TOUCH);
            assert(m.vol_db==-18 && running==was && !m.menu_count);
            test_touch=(touchPosition){168,68};
            input(KEY_TOUCH,KEY_TOUCH,0);
            test_touch=(touchPosition){128,52};
            input(0,KEY_TOUCH,0);
            input(0,0,KEY_TOUCH);
            assert(m.vol_db==-20 && !m.menu_count);
            tap(128,108);
            test_touch=(touchPosition){184,108};
            assert(ui_touch(&m,KEY_TOUCH,KEY_TOUCH,0).act==ACT_NONE);
            test_touch=(touchPosition){168,148};
            assert(ui_touch(&m,0,KEY_TOUCH,0).act==ACT_NONE);
            app_action_t turn=ui_touch(&m,0,0,KEY_TOUCH);
            assert(turn.act==ACT_SEEK_REL && turn.arg==10);
            tap(128,108);
            tap(128,52);
            assert(m.pod_home && m.menu_cursor==0);
            test_touch=(touchPosition){128,52};
            input(KEY_TOUCH,KEY_TOUCH,0);
            test_touch=(touchPosition){168,68};
            input(0,KEY_TOUCH,0);
            input(0,0,KEY_TOUCH);
            assert(m.pod_home && m.menu_cursor==2 && m.vol_db==-20);
            tap(128,108);
            assert(!m.menu_count && m.mode==MODE_BROWSER);
            tap(160,10);
            assert(m.mode==MODE_QUEUE);
            tap(128,52);
            assert(m.pod_home && m.menu_cursor==1);
            press(KEY_UP);
            tap(128,108);
            assert(m.mode==MODE_LIBRARY && m.library->page==LIB_HOME);
            tap(128,52);
            assert(m.pod_home && m.menu_cursor==0);
            tap(128,52);
            assert(!m.menu_count && m.mode==MODE_PLAYER);
            app_do(ACT_VOLUME_SET,old_db);
            frame();
            puts("Click wheel PASS: both directions, seek on release, no false taps, Menu");
        }
        assert(ui_test_pref_labels());
        motion_pixels();
        meter_pixels();
        menu_pixels(skin_id(i));
        app_do(ACT_LIBRARY_HOME,0);
        char library_shot[64];
        snprintf(library_shot,sizeof(library_shot),"shelf-%s",skin_id(i));
        snapshot(library_shot);
        assert(m.mode==MODE_LIBRARY && m.library->page==LIB_HOME);
        app_do(ACT_SHOW_PLAYER,0);
        app_do(ACT_SHOW_SETTINGS,1);
        for (int p=0; p<PAGE_COUNT; ++p)
        {
            tap(p*64+32,34);
            assert(m.mode==MODE_SETTINGS && m.settings_page==p);
            if (p==PAGE_INPUT)
            {
                char name[64];
                tap(120,90);
                assert(m.bind_slot>=0);
                snprintf(name,sizeof(name),"pad-%s",skin_id(i));
                snapshot(name);
                press(KEY_A);
                assert(m.bind_choice>=0);
                snprintf(name,sizeof(name),"functions-%s",skin_id(i));
                snapshot(name);
                press(KEY_B); press(KEY_B);
            }
            if (p == PAGE_DISPLAY)
            {
                char name[64];
                snprintf(name,sizeof(name),"prefs-%s",skin_id(i));
                snapshot(name);
                tap(166,62);
                assert(m.theme_cursor>=0);
                for (int j=0;j<10;j++) frame();
                snprintf(name,sizeof(name),"picker-%s",skin_id(i));
                snapshot(name);
                press(KEY_B);
                press(KEY_Y); press(KEY_X);
                tap(152,90); tap(157,119);
                assert(m.prefs.top_cycle==9);
                snprintf(name,sizeof(name),"cycle-%s",skin_id(i));
                snapshot(name);
                press(KEY_B);
            }
        }
        app_do(ACT_SHOW_SETTINGS,0);
        // A playing song may also be the selected row. Its marker and
        // title must use the ink paired with the selection bitmap.
        app_do(ACT_SHOW_QUEUE,0);
        char queue_shot[64];
        snprintf(queue_shot,sizeof(queue_shot),"queue-%s",skin_id(i));
        snapshot(queue_shot);
        assert(m.queue_cursor==player_queue_pos() && player_queue_len()>0);
        int height=m.list_big ? 20 : 14, first=m.queue_top;
        if (first>player_queue_len()-152/height) first=player_queue_len()-152/height;
        if (first<0) first=0;
        int row=40+height*(m.queue_cursor-first);
        assert(row>=40 && row+height<=192);
        int title_ink=0, marker_ink=0;
        for (int y=row+1;y<row+height-1;y++)
            for (int x=5;x<230;x++)
                if (bitmap[1][y*256+x]==skin_colors()->sel_text)
                {
                    if (x>=26) title_ink++;
                    else if (x<22) marker_ink++;
                }
        assert(marker_ink>=3 && title_ink>=10);
        app_do(ACT_QUEUE_EXPORT,0);
        snprintf(queue_shot,sizeof(queue_shot),"save-%s",skin_id(i));
        snapshot(queue_shot);
        assert(m.library->naming);
        press(KEY_B);
        assert(m.mode==MODE_QUEUE);
        app_do(ACT_SHOW_PLAYER,0);
        // Each theme draws its own keyboard: a composing syllable and focus.
        app_do(ACT_SEARCH,0);
        clear_line();
        // "젬" may still become 제+목; "MP3 ㅈ" mixes Latin and an initial.
        type_text(i%2 ? "ㅈㅔㅁ" : "MP3 ㅈ");
        for (int k=0;k<20 && m.library->searching;k++) app_background();
        assert(m.library->matches==1);
        char keys[64];
        snprintf(keys,sizeof(keys),"keys-%s",skin_id(i));
        snapshot(keys);
        clear_line();
        press(KEY_B);
        app_do(ACT_SHOW_PLAYER,0);
    }
    app_do(ACT_LANGUAGE,1);
    menu_pixels("english");
    press(KEY_START); press(KEY_X); press(KEY_Y);
    snapshot("cycle-english");
    press(KEY_START);
    app_save(true);
    library_free();
    puts("Motion PASS: 28 frames per skin, dirty bounds, fresh draw, stop and economy");
    printf("Selection PASS: %d skins, playing track and marker use selected-row ink\n",skin_count());
    printf("Menu PASS: %d themes and English, every cursor pixel-identical to a complete redraw\n",skin_count());
    assert(!frames_torn && presents>=frames_drawn);
    printf("Bottom LCD PASS: %d themes, %u redrawn frames in %u copies, none drawn in place\n",
           skin_count(),frames_drawn,presents);
    printf("Meter PASS: %d themes x 160 updates, pixel-identical to a complete redraw\n",skin_count());
    puts("UI integration PASS: real controls, touch, bitmaps, scan, search, favorite, EQ, A-B, lock, lid, idle");
    return 0;
}
