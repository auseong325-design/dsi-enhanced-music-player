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
#include "test_sink.h"

// Keep the bitmap comparisons deterministic across minute boundaries.
static int rtc_error;
struct tm *__wrap_localtime(const time_t *now)
{
    (void)now;
    static struct tm sample = {.tm_year=111, .tm_mon=6, .tm_mday=13, .tm_min=15};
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
void uit_repaint(void) {}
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

static void frame(void)
{
    app_model(&m,true);
    ui_draw(&m);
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

void ui_test_meter(const spectrum_t *data, bool full, bool reset);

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
    assert(m.menu_count && m.menu_count<=8 && !m.menu_cursor);
    snprintf(name,sizeof(name),"xmenu-%s",id);
    snapshot(name);
    for (int i=0;i<m.menu_count;i++)
    {
        press(KEY_RIGHT);
        assert(m.menu_cursor==(i+1)%m.menu_count);
        memcpy(old,bitmap[1],sizeof(old));
        ui_repaint();
        frame();
        assert(!memcmp(old,bitmap[1],sizeof(old)));
    }
    press(KEY_B);
}

static void remap_matrix(void)
{
    // Use the centers of the visible key/action cells, independently of
    // the hit-test code. None is last, so we finish with every key disabled.
    uint8_t expected[BIND_COUNT] = {0};
    press(KEY_START);
    press(KEY_X);
    press(KEY_X);
    press(KEY_DOWN);
    press(KEY_A);
    assert(m.settings_page==PAGE_INPUT && m.bind_slot==0 && m.bind_choice==-1);
    for (int key=0; key<BIND_COUNT; key++)
        for (int fn=1; fn<FN_COUNT; fn++)
        {
            tap(33+63*(key%4), 46+46*(key/4));
            assert(m.bind_slot==key && m.bind_choice==binding_action(&m.prefs,key)-1);
            tap(33+63*((fn-1)%4), 41+35*((fn-1)/4));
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
    puts("Remap PASS: 12 inputs x 16 actions, all off, recovery, per-key reset by touch and X");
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
    tap(95,147); // Shuffle
    assert(m.bind_choice==-1 && binding_action(&m.prefs,BIND_X)==FN_SHUFFLE);
    press(KEY_X);
    assert(!m.prefs.binding[BIND_X] && binding_action(&m.prefs,BIND_X)==FN_MENU);
    press(KEY_A);
    press(KEY_UP);
    press(KEY_LEFT);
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
    tap(191,119); // Soft
    assert(m.prefs.effects==FX_SOFT && test_volume>0 && test_volume<=7 && test_sound);
    int old_db = m.vol_db;
    app_do(ACT_VOLUME_SET,-41);
    press(KEY_DOWN);
    assert(!test_sound && !test_volume);
    app_do(ACT_VOLUME_SET,old_db);
    press(KEY_UP);
    assert(test_volume>0);
    snapshot("sound-en");
    tap(111,175);
    assert(m.eq_page);
    snapshot("eq-en");
    press(KEY_B);
    tap(99,33); // Display
    tap(98,147);
    assert(m.prefs.still);
    tap(143,176);
    assert(m.prefs.saver==SAVER_CLOCK);
    snapshot("display-en");
    tap(229,176);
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
    tap(195,175);
    tap(230,175);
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
    assert(m.mode==MODE_LIBRARY && m.library->keyboard==1);
    snapshot("keys-en");
    press(KEY_X);
    assert(!m.library->keyboard && !strcmp(library_key(0),"ㄱ"));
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
    puts("Settings PASS: both languages, touch/key edits, restore defaults, hold, lid lock, saver power/wake/timeout, missing RTC");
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
    app_do(ACT_QUEUE_EXPORT,0);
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

int main(int argc, char **argv)
{
    ui_init();
    player_init();
    assert(app_init(true));
    app_restore();
    app_model(&m,false);
    ui_startup(&m);
    ui_repaint();
    frame();
    if (argc > 1 && !strcmp(argv[1], "matrix")) { viewer_matrix(false); return 0; }
    if (argc > 1 && !strcmp(argv[1], "extras")) { viewer_matrix(true); return 0; }
    if (argc > 1 && !strcmp(argv[1], "view")) { viewer_test(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "many"))
    {
        int tape = skin_find("tape");
        assert(skin_count() == 16 && tape == 14 && m.theme == tape && skin_current() == tape);
        press(KEY_START);
        press(KEY_X);
        press(KEY_A);
        assert(m.theme_cursor == tape);
        for (int i = 0; i < 10; i++) frame();
        snapshot("themes-many");
        press(KEY_DOWN);
        assert(m.theme_cursor == 2);
        press(KEY_UP);
        assert(m.theme_cursor == 14);
        tap(200, 175);
        assert(m.theme_cursor == 5);
        tap(229, 175);
        assert(m.theme_cursor == 14);
        tap(131, 139); // empty slot
        assert(m.theme_cursor == 14);
        press(KEY_RIGHT);
        assert(m.theme_cursor == 15);
        press(KEY_A);
        assert(m.theme_cursor == 15 && skin_current() == tape && m.theme == tape && m.notice);
        press(KEY_RIGHT);
        press(KEY_A);
        assert(skin_current() == 0 && m.theme_cursor == -1);
        puts("Chooser PASS: restore by ID, two pages, empty cell, corrupt pack and recovery");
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
        assert(m.prefs.top_cycle==9);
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
    press(KEY_UP);
    // Home row zero is clamped, touch the last row to start a two-volume scan.
    tap(100,176);
    assert(catalog_busy());
    for (int i=0;i<100 && catalog_busy();i++) app_background();
    assert(catalog_count()==3 && !catalog_busy());
    seconds(3);
    snapshot("library");
    press(KEY_Y);
    assert(m.library->page==LIB_KEYBOARD);
    tap(15,88);  // ㅈ
    tap(142,60); // ㅁ
    app_background();
    assert(m.library->matches==1);
    snapshot("search");
    press(KEY_START);
    assert(m.library->page==LIB_RESULTS && m.library->count==1);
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
    tap(116,178);
    assert(m.eq_page);
    press(KEY_X);
    press(KEY_RIGHT);
    press(KEY_UP);
    assert(m.eq_on && m.eq_sel==1);
    snapshot("eq");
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
        assert(ui_test_pref_labels());
        motion_pixels();
        meter_pixels();
        menu_pixels(skin_id(i));
        app_do(ACT_SHOW_SETTINGS,1);
        for (int p=0; p<PAGE_COUNT; ++p)
        {
            tap(p*64+32,34);
            assert(m.mode==MODE_SETTINGS && m.settings_page==p);
            if (p == PAGE_DISPLAY)
            {
                char name[64];
                snprintf(name,sizeof(name),"prefs-%s",skin_id(i));
                snapshot(name);
                press(KEY_Y); press(KEY_X);
                tap(152,90); tap(157,119);
                assert(m.prefs.top_cycle==9);
                snprintf(name,sizeof(name),"cycle-%s",skin_id(i));
                snapshot(name);
                press(KEY_B);
            }
        }
        app_do(ACT_SHOW_SETTINGS,0);
    }
    app_do(ACT_LANGUAGE,1);
    menu_pixels("english");
    press(KEY_START); press(KEY_X); press(KEY_Y);
    snapshot("cycle-english");
    press(KEY_START);
    app_save(true);
    library_free();
    puts("Motion PASS: 28 frames per skin, dirty bounds, fresh draw, stop and economy");
    printf("Meter PASS: %d themes x 160 updates, pixel-identical to a complete redraw\n",skin_count());
    puts("UI integration PASS: real controls, touch, bitmaps, scan, search, favorite, EQ, A-B, lock, lid, idle");
    return 0;
}
