#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <nds.h>

#include "app.h"
#ifdef MUSIC_WIFI
#include "pc_link.h"
#endif
#include "reader.h"
#include "movie.h"
#include "memo_ppm.h"
#include "film_text.h"
#ifdef MUSIC_USB
#include "pico.h"
#include "pc_desk.h"
#endif
#include "config.h"
#include "cover_cache.h"
#include "decoder.h"
#include "eq.h"
#include "tone.h"
#include "effects.h"
#include "readcheck.h"
#include "diagnostics.h"
#include "skin.h"
#include "session.h"
#include "heard_now.h"
#include "storage.h"
#include <sys/stat.h>
#include "ui.h"
#include "studio/studio.h"
#include "studio/desk.h"
#include "studio/wall.h"
#include "media.h"
#include "../../studio.twl/notes.h"

static browser_t br;
static bool collection_dirty;
static int history_delay;
static void pump_storage(void)
{
#ifdef MUSIC_USB
    if (pico_usb_speaker()) { pico_usb_pump(); return; }
#endif
    if (player_playing() && audio_fifo_level() < 48000)
        for (int i = 0; i < 8 && player_pump(); i++) {}
}
static uint32_t view_since, view_step, view_check;
static bool opening_view;
static void begin_view(void)
{
    view_since = view_check = cpuGetTiming();
    view_step = 0;
}

static void pump_view(void)
{
    pump_storage();
    uint32_t now = cpuGetTiming();
    if (now - view_since >= BUS_CLOCK / 4)
    {
        view_since = now;
        ui_view_wait(view_step++,opening_view);
    }
    if (view_step && opening_view && now - view_check >= BUS_CLOCK / 30)
    {
        view_check=now;
        scanKeys();
        if (keysHeld() & (KEY_B | KEY_LID)) view_set_cancelled(true);
    }
}
static app_mode_t mode = MODE_BROWSER;
static int vol_db = 0;
static unsigned ui_gain = 32768;
static const char *backend_msg;     // Result of the last output switch
static bool screens_on = true;
static bool lid_closed = false;
static uint32_t cpu_dec, cpu_src, cpu_isr, cpu_ui;
static uint32_t cpu_prof[PROF_COUNT];
static app_mode_t prev_mode = MODE_PLAYER;  // Where settings return to
static int list_big;
static int brightness;
static int top_view;
static bool diagnostics_detail;
static int battery = -1;
static bool charging;
static int theme, theme_cursor = -1;
static bool list_flow = true;
static int unmuted_db;              // Volume before mute
static bool exit_requested;
static int sleep_min;
static time_t sleep_deadline;       // 0 = off
static bool locked;
static int queue_cursor, queue_top;
static bool queue_edit;
enum { MENU_PAGE = 8 };
static menu_item_t menu_items[2 * MENU_PAGE];
static int menu_count, menu_cursor, notice_time;
static bool pod_home;
static char notice_text[96];
static void notice(const char *s)
{
    snprintf(notice_text, sizeof(notice_text), "%s", s);
    // A long playlist name may be cut: never inside a UTF-8 character.
    size_t n = strlen(notice_text), end = n;
    while (end && ((unsigned char)notice_text[end - 1] & 0xc0) == 0x80) end--;
    if (end && (unsigned char)notice_text[end - 1] >= 0xc0)
    {
        unsigned c = (unsigned char)notice_text[end - 1];
        size_t need = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
        if (n - (end - 1) < need) notice_text[end - 1] = 0;
    }
    notice_time = 3;
}
// Equalizer
static bool eq_on, eq_page, eq_avail = true;
static int eq_preset, eq_sel;
static int8_t eq_custom[EQ_BANDS];
static unsigned tone;

// Persistence (config.c): what was last written, to save only on change.
static config_t saved;
static bool settings_dirty;
static int save_timer, retry_delay;
static bool power_changed;
static bool economy, save_failed, collection_failed;
static preferences_t prefs = { .effects = FX_IDLE, .top_cycle = ALL_VIEWS, .start_sound = 1 };
static int settings_page, saver;
static int bind_slot = -1, bind_choice = -1, cycle_row = -1;
static int settings_row, idle, idle_elapsed;
static const int idle_limits[] = { 0, 15, 30, 60, 120 };

void app_activity(void) { idle_elapsed = 0; }

static const int32_t headroom_steps[] = { 32768, 29205, 23198 };  // 0, -1, -3 dB

const char *app_launch_drive;

static const char *settings_drive(int turn)
{
    // Settings and themes live on the drive the player was started from:
    // the internal SD for a homebrew menu there, the cartridge otherwise.
    const bool internal = app_launch_drive && !strncmp(app_launch_drive, "sd:", 3);
    return internal == !turn ? "sd:/" : "fat:/";
}

bool app_start_sound(void)
{
    bool found = false;
    for (int i = 0; i < 2 && !found; i++)
    {
        config_set_root(settings_drive(i));
        found = config_load(&saved);
    }
    config_set_root("fat:/");
    return saved.prefs.start_sound;
}

bool app_init(bool fat_ok)
{
    // Start from the brightness the system is set to.
    int bl = audio_backlight_level();
    if (bl >= 0)
        brightness = bl + 1 > 5 ? 5 : bl + 1;
    const char *first = settings_drive(0), *second = settings_drive(1);
    if (browser_open(&br, first))
        config_set_root(first);
    else if (browser_open(&br, second))
        config_set_root(second);
    else if (!browser_open(&br, "") && !fat_ok)
        return false;
    char data_dir[48];
    snprintf(data_dir, sizeof(data_dir), "%s_dsimusic", config_root());
    mkdir(data_dir, 0777);
    store_set_pump(pump_storage);
    browser_set_pump(pump_storage);
    library_init();
    // File themes: the one named in _dsimusic/theme.txt (a text file the
    // user edits to switch themes), else "crystal", else the first.
    if (skin_scan(config_root()) > 0)
    {
        int t = skin_find(skin_selected(config_root()));
        theme = t >= 0 ? t : skin_find("crystal") >= 0 ? skin_find("crystal") : 0;
    }
    studio_begin(config_root());
    return true;
}

app_mode_t app_mode(void)
{
    return mode;
}

bool app_screens_visible(void)
{
    return screens_on && !lid_closed;
}

// ---------------------------------------------------------------------------

static uint16_t db_to_gain(int db)
{
    if (db <= -41)
        return 0;
    if (db == 0)
        return 32768;
    return (uint16_t)lrintf(32768.0f * powf(10.0f, db / 20.0f));
}

static void set_volume(int db)
{
    if (db > 0)
        db = 0;
    if (db < -41)
        db = -41;
    vol_db = db;
    ui_gain = db_to_gain(db);
    audio_set_gain(ui_gain);
}

static const int8_t *eq_gains(void)
{
    return eq_preset < eq_preset_count ? eq_presets[eq_preset].gain : eq_custom;
}

// Hands the EQ to the player: applied only where the theme has it.
static void eq_apply(void)
{
    player_set_eq(eq_gains(), eq_on && eq_avail);
}

// Band changed by hand: from a preset, the custom curve starts as that preset.
static void eq_set_band(int band, int db)
{
    if (band < 0 || band >= EQ_BANDS)
        return;
    if (eq_preset < eq_preset_count)
    {
        memcpy(eq_custom, eq_presets[eq_preset].gain, sizeof(eq_custom));
        eq_preset = eq_preset_count;
    }
    eq_custom[band] = (int8_t)(db < EQ_MIN_DB ? EQ_MIN_DB : db > EQ_MAX_DB ? EQ_MAX_DB : db);
    eq_sel = band;
    // Moving a slider means wanting to hear it.
    eq_on = true;
    settings_dirty = true;
    eq_apply();
}

static int headroom_step(void)
{
    int32_t h = player_get_headroom();
    return h == 32768 ? 0 : h == 29205 ? 1 : 2;
}

static void set_screens(bool on)
{
    // Backlights (most of the screen power draw) and both 2D engines. The
    // LCD controller keeps running: it drives the VBlank IRQ the main loop
    // waits on. Everything is repainted after power-up.
    saver = SAVER_OFF;
    power_changed = true;
    if (on)
    {
        powerOn(POWER_2D_A | POWER_2D_B);
        powerOn(PM_BACKLIGHT_BOTTOM | PM_BACKLIGHT_TOP);
        ui_repaint();
    }
    else
    {
        ui_cancel_touch();
        effects_stop();
        powerOff(PM_BACKLIGHT_BOTTOM | PM_BACKLIGHT_TOP);
        powerOff(POWER_2D_A | POWER_2D_B);
    }
}

static void enter_saver(int style)
{
    if (saver || lid_closed || !screens_on) return;
    ui_repaint();
    // Keep the LCD controller/VBlank and the top bitmap running. The
    // lower screen never receives a draw job until the wake event.
    effects_stop();
    power_changed = true;
    powerOff(PM_BACKLIGHT_BOTTOM);
    powerOff(POWER_2D_A);    // lcdMainOnBottom(), sub engine drives the top
    saver = style;
}

#ifdef MUSIC_USB
#define USB_CODE __attribute__((section(".twl.text.usb"), noinline))
USB_CODE unsigned app_usb_memory(void) { return prefs.usb; }

USB_CODE void app_usb_remember(unsigned bits)
{
    if (prefs.usb == bits) return;
    prefs.usb = (uint8_t)bits;
    settings_dirty = true;
}

USB_CODE const int8_t *app_usb_sound(uint8_t *choice)
{
    const unsigned eq = USB_EQ(prefs.usb_sound);
    *choice = prefs.usb_sound;
    return !eq ? NULL : (int)eq < eq_preset_count ? eq_presets[eq].gain : eq_custom;
}

USB_CODE void app_usb_choose(unsigned sound)
{
    if (prefs.usb_sound == sound) return;
    prefs.usb_sound = (uint8_t)sound;
    settings_dirty = true;
    pico_usb_tune();
}

USB_CODE void app_say(const char *s) { notice(s); }

USB_CODE bool app_rest(void)
{
    if (!screens_on || lid_closed) return false;
    screens_on = false;
    set_screens(false);
    return true;
}
#endif

void app_lid(bool closed)
{
    if (closed == lid_closed)
        return;
    lid_closed = closed;
    if (closed && mode == MODE_MOVIE) movie_pause();
    if (closed) studio_rest();
    if (closed && mode == MODE_READER && player_background_ready()) reader_checkpoint(true);
    app_activity();
    set_screens(!closed && screens_on);
}

static bool file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

// Applies saved settings and reopens the last track, paused where it was.
void app_restore(void)
{
    if (!config_load(&saved))
        return;
    const config_t *c = &saved;
    prefs = c->prefs;
    language_en = prefs.english;
    set_volume(c->vol_db);
    player_set_replaygain(c->replaygain);
    if (c->headroom_step != headroom_step())
        player_set_headroom(headroom_steps[c->headroom_step]);
    list_big = c->list_big;
    top_view = c->top_view;
    list_flow = c->list_flow;
    economy = c->economy;
    idle = c->idle;
    decoder_set_block(c->block);
    if (skin_count() && c->theme_id[0])
    {
        int restored = skin_find(c->theme_id);
        if (restored >= 0) theme = restored;
    }
    if (skin_count() == 0)
        theme = c->theme;
    player_set_repeat((repeat_t)c->repeat);
    player_set_shuffle(c->shuffle);
    eq_on = c->eq_on;
    eq_preset = c->eq_preset;
    memcpy(eq_custom, c->eq_custom, sizeof(eq_custom));
    eq_apply();
    tone = c->tone;
    player_set_tone(tone);

    if (session_restore(c))
    {
        mode = MODE_PLAYER;
        return;
    }
    if (!c->path[0] || !file_exists(c->path))
        return;
    const char *slash = strrchr(c->path, '/');
    if (slash == NULL)
        return;
    if ((size_t)(slash - c->path + 1) >= sizeof(br.cwd)) return;
    char dir[256];
    snprintf(dir, sizeof(dir), "%.*s", (int)(slash - c->path + 1), c->path);
    if (!browser_open(&br, dir))
        return;
    for (int i = 0; i < br.count; i++)
    {
        if (!br.entries[i].dir && !strcmp(br.entries[i].name, slash + 1))
        {
            br.cursor = i;
            if (player_resume_folder(&br, i, c->pos_ms, &c->point))
                mode = MODE_PLAYER;
            break;
        }
    }
}

// Saves when a setting changed, the track or play state changed, or every
// 15 s while playing (the resume point). force: at exit.
void app_save(bool force)
{
    if (mode == MODE_MOVIE) return;
#ifdef MUSIC_USB
    // Slot-1 serves USB: nothing on the cartridge can be written until the
    // session is released. Not a failure, so no retry and no notice.
    if (pico_usb_reserved() && !strncmp(config_root(), "fat:", 4)) return;
#endif
    if (!force && (!player_background_ready() || (retry_delay > 0 && --retry_delay > 0))) return;
    if (mode == MODE_READER) reader_checkpoint(force);
    if (force || collection_dirty || history_delay >= 15)
    {
        if (!collection_save())
        {
            collection_failed = true;
            retry_delay = 30;
        }
        else { collection_failed = false; collection_dirty = false; history_delay = 0; }
    }
    static now_playing_t np;
    player_now(&np);
    static config_t c;
    c = saved;
    c.vol_db = vol_db;
    c.headroom_step = headroom_step();
    c.replaygain = player_get_replaygain();
    c.list_big = list_big;
    c.top_view = top_view;
    c.repeat = player_get_repeat();
    c.shuffle = player_get_shuffle();
    if (skin_count() > 0)
        snprintf(c.theme_id, sizeof(c.theme_id), "%s", skin_id(theme));
    else
        c.theme = theme;
    c.list_flow = list_flow;
    c.economy = economy;
    c.block = decoder_get_block();
    c.idle = idle;
    c.prefs = prefs;
    c.eq_on = eq_on;
    c.eq_preset = eq_preset;
    memcpy(c.eq_custom, eq_custom, sizeof(c.eq_custom));
    c.tone = tone;
    if (np.valid)
    {
        snprintf(c.path, sizeof(c.path), "%s", np.path);
        c.pos_ms = np.pos_ms;
    }
    static uint32_t last_revision;
    if (!np.valid && player_queue_revision() && !player_queue_len())
    {
        c.path[0] = 0;
        c.pos_ms = 0;
    }
    static play_state_t last_state;
    bool moved = strcmp(c.path, saved.path) != 0 || np.state != last_state ||
                 last_revision != player_queue_revision() ||
                 (player_custom_queue() && player_queue_pos() != (int)saved.queue_track);
    bool periodic = np.state == PS_PLAYING && ++save_timer >= 15;
    if (!(force || settings_dirty || moved || periodic))
        return;
    if (!force && !settings_dirty && !moved && c.pos_ms / 1000 == saved.pos_ms / 1000)
        return;
    if (np.valid || !c.path[0]) player_capture(&np, &c.point);
    save_failed = (player_queue_revision() && !session_snapshot(&c)) || !config_save(&c);
    if (save_failed) retry_delay = 30;
    else
    {
        saved = c;
        settings_dirty = false;
        save_timer = 0;
        last_state = np.state;
        last_revision = player_queue_revision();
    }
}

static uint32_t reader_time;
bool app_reader_tick(void)
{
    uint32_t now=cpuGetTiming();
    unsigned dt=(now-reader_time)/(BUS_CLOCK/1000);
    reader_time=now;
    if (!app_screens_visible() || (player_playing() && player_audio_low())) return false;
    begin_view();
    return reader_tick(dt>250 ? 16 : dt);
}

// Animated memos share an extension with pictures. Consoles name them
// A1B2C3_0A1B2C3D4E5F6_000.ppm: that saves a look into every file.
static bool photo_entry(int i)
{
    const char *name=br.entries[i].name;
    return !br.entries[i].dir && music_view_kind(name)==FILE_PICTURE &&
           !(strlen(name)==28 && name[6]=='_' && name[20]=='_' && !strcasecmp(name+24,".ppm"));
}

// Fallback files are used only if the selected original cannot be read.
static const char *view_alternative(const char *path, int kind)
{
    static char alternate[512];
    const char *dot=strrchr(path,'.');
    if (!dot) return NULL;
    if (kind==FILE_BOOK && dot-path>=4 && !strcasecmp(dot-4,".fb2.zip")) dot-=4;
    const char *format=kind==FILE_BOOK ? "md" : "dspg";
    int n=snprintf(alternate,sizeof(alternate),"%.*s.%s",(int)(dot-path),path,format);
    return n>0 && n<(int)sizeof(alternate) && file_exists(alternate) ? alternate : NULL;
}

static char reading[256];           // the open book
static void open_entry(int index, enum movie_mode force)
{
    if (br.count == 0)
        return;
    if (index >= 0)
    {
        if (index >= br.count)
            return;
        br.cursor = index;
    }
    if (br.entries[br.cursor].dir)
    {
        if (!browser_enter(&br)) notice(TX("폴더 열기 실패","Cannot open folder"));
        return;
    }
    const char *path = browser_path(&br, br.cursor);
    int kind = music_view_kind(path);
    if (kind)
    {
        static char converted[512];
        if (force && (kind==FILE_AVI || kind==FILE_MOVIE || kind==FILE_VIDEO)) kind=FILE_MOVIE;
        else force=MOVIE_NORMAL;
        // An AVI and a natively supported MP4/MKV can have the same
        // basename. In that case always open the exact movie selected.
        if (kind == FILE_PDF || kind == FILE_VIDEO || kind == FILE_DOCUMENT)
        {
            const char *dot = strrchr(path, '.');
            int n = snprintf(converted, sizeof(converted), "%.*s.%s", (int)(dot-path), path,
                             kind == FILE_PDF ? "dspg" : kind == FILE_DOCUMENT ? "md" : "avi");
            if (n>=0 && n<(int)sizeof(converted) && file_exists(converted))
            {
                path=converted;
                kind=kind==FILE_PDF ? FILE_PAGES : kind==FILE_DOCUMENT ? FILE_MD : FILE_AVI;
            }
            else if (kind==FILE_VIDEO && n>=3 && n<(int)sizeof(converted))
            {
                memcpy(converted+n-3,"mp4",4);
                if (file_exists(converted)) { path=converted; kind=FILE_MOVIE; }
            }
            if (kind==FILE_VIDEO || kind==FILE_DOCUMENT)
            {
                notice(kind == FILE_DOCUMENT ? TX("PC에서 MD로 변환하세요","Convert to MD on PC.") :
                                               TX("PC에서 영상 변환 필요","Convert video on PC."));
                return;
            }
        }
        // An animated memo has the extension of a picture
        const bool memo=kind==FILE_PICTURE && ppm_is_file(path);
        if (memo) kind=FILE_MOVIE;
        bool video=kind==FILE_AVI || kind==FILE_MOVIE;
        begin_view();
        cover_drop();           // the viewers need the memory
        opening_view=true;
        const char *err = force ? movie_force(path,pump_view,force==MOVIE_NO_SOUND) : video ? movie_open(path, pump_view) :
                                  reader_open(path, kind, pump_view);
        if (err && !view_cancelled() && (kind==FILE_PICTURE || kind==FILE_PHOTO_PC ||
                                            kind==FILE_BOOK || kind==FILE_COMIC))
        {
            const char *alternate=view_alternative(path,kind);
            if (alternate)
            {
                kind=kind==FILE_BOOK ? FILE_MD : FILE_PAGES;
                err=reader_open(alternate,kind,pump_view);
            }
        }
        if (video && !err && !view_cancelled()) film_text_open(path,pump_view);
        opening_view=false;
        if (view_cancelled())
        {
            view_set_cancelled(false);
            if (video) film_text_close();
            if (!err)
            {
                if (video) movie_close();
                else reader_close();
            }
            notice(TX("열기 취소","Opening cancelled"));
            return;
        }
        if (err) { notice(video && !force && !memo ? TX("X 강제 재생 또는 PC 변환","X Force play or convert") : err); return; }
        ui_cancel_touch();
        notice_time = 0;
        if (kind==FILE_PICTURE)
        {
            unsigned pos=0, count=0;
            for (int i=0;i<br.count;i++) {
                if (!(i&255)) pump_storage();
                if (i==br.cursor) pos=count;
                if (photo_entry(i)) count++;
            }
            reader_photo_position(pos,count,false);
        }
        reader_time=cpuGetTiming();
        mode = video ? MODE_MOVIE : MODE_READER;
        if ((size_t)snprintf(reading, sizeof(reading), "%s", path) >= sizeof(reading)) *reading = 0;
        ui_repaint();
        return;
    }
    if (music_list_format(path) >= 0 ? player_load_list(path) : player_open_folder(&br, br.cursor, 0, false))
        mode = MODE_PLAYER;
    else notice(TX("파일 열기 실패","Cannot open file"));
}

// Storage read check of the entry under the cursor (playback pauses).
static bool read_progress(int pass, uint32_t done, uint32_t total)
{
    static uint32_t last;
    uint32_t now = cpuGetTiming();
    if (!done || now - last >= BUS_CLOCK / 8)
    {
        ui_read_progress(br.entries[br.cursor].name, pass, done, total);
        last = now;
    }
    scanKeys();
    return !(keysHeld() & (KEY_B | KEY_LID));
}

static void read_check(void)
{
    if (br.count == 0 || br.entries[br.cursor].dir)
    {
        notice(TX("목록에서 파일을 선택하세요","Select a file in the browser first."));
        return;
    }
    bool resume = player_playing();
    if (resume) player_toggle_pause();

    static read_report_t result;
    const char *path = browser_path(&br, br.cursor);
    readcheck_run(path, &result, read_progress);
    ui_read_result(br.entries[br.cursor].name, &result);
    bool save = false;
    while (!(keysHeld() & KEY_LID))
    {
        swiWaitForVBlank();
        scanKeys();
        unsigned key = keysDown();
        if ((keysHeld() & KEY_LID) || (key & (KEY_A | KEY_B | KEY_Y))) break;
        if (key & KEY_X) { save = true; break; }
        if (key & KEY_TOUCH)
        {
            touchPosition touch;
            touchRead(&touch);
            if (touch.py < 158 || touch.py > 187) continue;
            if (touch.px >= 8 && touch.px < 124) { save = true; break; }
            if (touch.px >= 132 && touch.px < 248) break;
        }
    }
    if (save)
    {
        static char report[512];
        char file[32];
        readcheck_format(&result, report, sizeof(report));
        if (diagnostics_save_read(path, report, file, sizeof(file))) notice(file);
        else notice(TX("검사 결과 저장 실패","Cannot save the read test."));
    }
    if (resume) player_toggle_pause();
    ui_repaint();
}

static void toggle_output(void)
{
    int b = audio_get_backend() == AUDIO_BACKEND_SPU ? AUDIO_BACKEND_DSP : AUDIO_BACKEND_SPU;
    if (!audio_backend_available(b))
        backend_msg = "DSP output unavailable";
    else if (!player_set_backend(b))
        backend_msg = "Output switch failed";
    else
        backend_msg = NULL;
}

static int step(int value, int dir, int count)
{
    return (value + (dir < 0 ? count - 1 : 1)) % count;
}

// The stylus sends an explicit option. The D-pad and A step the same row
// or open its editor. Keeping them together avoids two sets of conversions.
static void setting_change(int dir, int option)
{
    #define PICK(current, n) (option >= 0 ? option : step((current), dir, (n)))
    int item = page_item(settings_page, settings_row);
    switch (item)
    {
    case ROW_HEADROOM: app_do(ACT_HEADROOM_SET, PICK(headroom_step(), 3)); break;
    case ROW_GAIN: app_do(ACT_REPLAYGAIN, PICK(player_get_replaygain(), 3)); break;
    case ROW_EFFECTS: app_do(ACT_EFFECTS, PICK(prefs.effects, FX_COUNT)); break;
    case ROW_START: app_do(ACT_START_SOUND, PICK(prefs.start_sound, 2)); break;
    case ROW_SLEEP:
    {
        static const int times[] = {0, 15, 30, 60};
        int i = 0;
        while (i < 3 && times[i] != sleep_min) i++;
        if (option < 4) app_do(ACT_SLEEP_SET, times[PICK(i, 4)]);
        break;
    }
    case ROW_EQ: if (!dir) app_do(ACT_EQ_PAGE, 1); break;
    case ROW_THEME:
        if (option >= 0) dir = option - 1;
        if (dir) app_do(ACT_THEME, step(theme, dir, skin_count() ? skin_count() : 2));
        else app_do(ACT_THEME_PICKER, 1);
        break;
    case ROW_LIGHT: app_do(ACT_BRIGHTNESS, 1 + PICK(brightness ? brightness - 1 : 0, 5)); break;
    case ROW_TOP:
        if ((!dir && option < 0) || option == TOP_VIEWS) app_do(ACT_CYCLE_OPEN, 1);
        else app_do(ACT_TOP_VIEW, PICK(top_view, TOP_VIEWS));
        break;
    case ROW_MOTION: app_do(ACT_MOTION, PICK(!prefs.still, 2)); break;
    case ROW_SAVER:
        if (option == SAVER_COUNT || (!dir && option < 0)) app_do(ACT_SAVER_PREVIEW, 0);
        else app_do(ACT_SAVER, PICK(prefs.saver, SAVER_COUNT));
        break;
    case ROW_LANGUAGE: app_do(ACT_LANGUAGE, PICK(prefs.english, 2)); break;
    case ROW_KEYS: if (!dir) app_do(ACT_BIND_OPEN, 0); break;
    case ROW_LOCK: app_do(ACT_LID_LOCK, PICK(prefs.lid_lock, 2)); break;
    case ROW_BROWSER: app_do(ACT_LIST_VIEW, !PICK(!list_flow, 2)); break;
    case ROW_SIZE: app_do(ACT_LIST_DENSITY, PICK(list_big, 2)); break;
    case ROW_ECONOMY: app_do(ACT_ECONOMY, PICK(economy, 2)); break;
    case ROW_TIMEOUT: app_do(ACT_IDLE, PICK(idle, 5)); break;
    case ROW_DRIVES: if (!dir) app_do(ACT_DRIVES, 0); break;
    case ROW_BLOCK: app_do(ACT_BLOCK, PICK(decoder_get_block(), 5)); break;
    case ROW_CHECK: app_do(option == 1 || dir > 0 ? ACT_CARD_TEST : ACT_READ_CHECK, 0); break;
    }
    #undef PICK
}

static void menu_add(const char *text, action_t action, int arg)
{
    if (menu_count < 2 * MENU_PAGE) menu_items[menu_count++] = (menu_item_t){text, action, arg};
}

static void menu_first(void)
{
    menu_count = menu_cursor = 0;
    notice_time = 0;
    if (mode == MODE_LIBRARY)
    {
        menu_add(TX("재생 화면","Now playing"), ACT_SHOW_PLAYER, 0);
        menu_add(TX("폴더 보기","Browse files"), ACT_SHOW_LIST, 0);
        menu_add(TX("대기열에 추가","Add to queue"), ACT_QUEUE_ADD, 0);
        menu_add(TX("다음 곡으로","Play next"), ACT_QUEUE_ADD, 1);
        menu_add(TX("즐겨찾기 전환","Favorite +/-"), ACT_FAVORITE, 0);
        menu_add(TX("초성 검색","Search tracks"), ACT_SEARCH, 0);
        menu_add(library_scanning() ? TX("찾기 중단","Stop scan") : TX("현재 폴더 찾기","Scan folder"), ACT_SCAN, 1);
        menu_add(library_scanning() ? TX("찾기 중단","Stop scan") : TX("전체 다시 찾기","Rescan all"), ACT_SCAN, 0);
        return;
    }
    if (mode == MODE_BROWSER)
    {
        menu_add(TX("재생 화면","Now playing"), ACT_SHOW_PLAYER, 0);
        menu_add(TX("대기열 보기","Open queue"), ACT_SHOW_QUEUE, 0);
        if (br.count && !br.entries[br.cursor].dir && music_view_kind(br.entries[br.cursor].name))
        {
            menu_add(TX("파일 열기","Open file"), ACT_LIST_OPEN, -1);
            unsigned k=music_view_kind(br.entries[br.cursor].name);
            if (k==FILE_AVI || k==FILE_MOVIE || k==FILE_VIDEO)
            {
                menu_add(TX("강제 재생","Force play"), ACT_MOVIE_FORCE, MOVIE_FORCE);
                menu_add(TX("영상만 재생","Video only"), ACT_MOVIE_FORCE, MOVIE_NO_SOUND);
            }
            menu_add(TX("저장 장치 선택","Choose drive"), ACT_DRIVES, 0);
            return;
        }
        menu_add(TX("대기열에 추가","Add to queue"), ACT_QUEUE_ADD, 0);
        menu_add(TX("다음 곡으로","Play next"), ACT_QUEUE_ADD, 1);
        menu_add(TX("저장 장치 선택","Choose drive"), ACT_DRIVES, 0);
        menu_add(TX("읽기 검사","Read test"), ACT_READ_CHECK, 0);
    }
    else if (mode == MODE_PLAYER)
    {
        static now_playing_t np;
        player_now(&np);
        menu_add(TX("대기열 보기","Open queue"), ACT_SHOW_QUEUE, 0);
        menu_add(TX("폴더로 가기","Go to folder"), ACT_SHOW_LIST, 0);
        if (top_view == 2)
        {
            menu_add(diagnostics_detail ? TX("간단 진단","Overview") : TX("상세 진단","Details"), ACT_LOG_DETAIL, 0);
            menu_add(TX("진단 기록 저장","Save logs"), ACT_LOG_WRITE, 0);
        }
        else
        {
            menu_add(np.loop_phase == 1 ? TX("B 지점 설정","Set point B") : np.loop_phase == 2 ? TX("구간 반복 해제","Stop A-B") : TX("A 지점 설정","Set point A"), ACT_LOOP, 0);
            int scan = player_index_status();
            if (np.loop_phase || scan == SEEK_SCAN_UNAVAILABLE)
                menu_add(TX("구간 지우기","Clear A-B"), ACT_LOOP_CLEAR, 0);
            else
                menu_add(scan < 0 ? TX("정밀 탐색 준비","Index for seek") : scan == SEEK_SCAN_DONE ?
                         (np.approximate ? TX("시각 맞추기","Align time") : TX("탐색 준비 완료","Seek index ready")) : TX("탐색 준비 중단","Cancel indexing"),
                         ACT_PREPARE_SEEK, scan);
        }
        menu_add(TX("음소거","Mute / unmute"), ACT_MUTE_TOGGLE, 0);
        menu_add(TX("처음으로","From start"), ACT_STOP, 0);
    }
    else if (mode == MODE_QUEUE)
    {
        menu_add(TX("재생 화면","Now playing"), ACT_SHOW_PLAYER, 0);
        menu_add(TX("폴더로 가기","Go to folder"), ACT_SHOW_LIST, 0);
        menu_add(TX("순서 바꾸기","Reorder"), ACT_QUEUE_EDIT, 1);
        menu_add(TX("바로 다음 곡","Move to next"), ACT_QUEUE_NEXT, 0);
        menu_add(TX("목록에서 빼기","Remove"), ACT_QUEUE_REMOVE, 0);
        menu_add(TX("M3U8 저장","Save M3U8"), ACT_QUEUE_EXPORT, 0);
    }
    menu_add(TX("음악 보관함","Library"), ACT_LIBRARY, 0);
    menu_add(TX("즐겨찾기 전환","Favorite +/-"), ACT_FAVORITE, 0);
}

// Everything about the drawer that needs the state of this file. DSi-only
// area: the main one has little room left.
#define DRAWER_CODE __attribute__((section(".twl.text.drawer"), noinline))

// The speed of the card the music comes from, with the music going on.
static const char *tested;
DRAWER_CODE static void card_sound(card_sound_t *now)
{
    audio_status_t st;
    audio_inspect(&st);
    now->on = player_playing();
    now->waiting = (st.fifo_level + st.out_level) * 1000 / 47605;
    now->gaps = (uint32_t)st.underruns + st.hw_empty;
}

DRAWER_CODE static bool card_step(unsigned percent)
{
    static uint32_t last;
    const uint32_t now = cpuGetTiming();
    pump_storage();
    if (!percent || now - last >= BUS_CLOCK / 8)
    {
        ui_card_progress(tested, percent);
        last = now;
    }
    scanKeys();
    return !(keysHeld() & (KEY_B | KEY_LID));
}

DRAWER_CODE static void card_test(void)
{
    static now_playing_t np;
    static char path[512];
    static card_report_t result;
    player_now(&np);
    if (np.valid && np.path) snprintf(path, sizeof(path), "%s", np.path);
    else if (br.count && !br.entries[br.cursor].dir) snprintf(path, sizeof(path), "%s", browser_path(&br, br.cursor));
    else { notice(TX("곡을 하나 재생하고 재세요","Play a track first")); return; }
    const bool cart = !strncmp(path, "fat:", 4);
#ifdef MUSIC_USB
    if (cart && pico_usb_reserved()) { notice(TX("PC 연결을 끝내고 재세요","End the PC connection first")); return; }
#endif
    tested = cart ? TX("카트리지","Cartridge") : TX("본체 SD 카드","SD card of the console");
    for (bool again = true; again; )
    {
        // Both screens stay as they are while the queue of the sound fills.
        for (int i = 0; i < 90 && player_playing() && audio_fifo_level() < 40000; i++) { swiWaitForVBlank(); pump_storage(); }
        cardtest_run(path, &result, card_sound, card_step);
        ui_card_result(tested, &result);
        for (again = false; ; )
        {
            swiWaitForVBlank();
            pump_storage();
            scanKeys();
            const unsigned key = keysDown();
            if ((keysHeld() & KEY_LID) || (key & KEY_B)) break;
            if (key & KEY_A) { again = true; break; }
            if (!(key & KEY_TOUCH)) continue;
            touchPosition touch;
            touchRead(&touch);
            if (touch.py < 158 || touch.py > 187 || touch.px < 8 || touch.px >= 248) continue;
            again = touch.px < 124;
            if (again || touch.px >= 132) break;
        }
    }
    ui_repaint();
}
static app_mode_t drawer_from = MODE_PLAYER;
static bool shot, leaving;

DRAWER_CODE static bool cursor_file(char *path, size_t size)
{
    return br.count && !br.entries[br.cursor].dir &&
           snprintf(path, size, "%s", browser_path(&br, br.cursor)) < (int)size;
}

DRAWER_CODE bool app_editable(const char *path)
{
    static const char *const ends[] = {".txt", ".md", ".lrc", ".srt", ".csv", ".m3u8"};
    const char *dot = strrchr(path, '.');
    for (unsigned i = 0; dot && i < sizeof(ends) / sizeof(*ends); i++) if (!strcasecmp(dot, ends[i])) return true;
    return false;
}

// The second page of the menu, the same places in every mode.
DRAWER_CODE static void menu_open(void)
{
    static char path[512];
    menu_first();
    while (menu_count < MENU_PAGE) menu_add(NULL, ACT_NONE, 0);
    menu_add(TX("서랍","Drawer"), ACT_STUDIO, STUDIO_HOME);
    if (mode == MODE_BROWSER && cursor_file(path, sizeof(path)))
    {
        menu_add(TX("스티커 메모","Sticky note"), ACT_STUDIO_FILE, STUDIO_STICKY);
        if (app_editable(path)) menu_add(TX("글 고치기","Edit text"), ACT_STUDIO_FILE, STUDIO_MEMO);
        if (photo_entry(br.cursor) && !ppm_is_file(path)) menu_add(TX("배경으로 쓰기","Use as backdrop"), ACT_WALL, -1);
        menu_add(TX("이름 바꾸기","Rename"), ACT_STUDIO_FILE, STUDIO_RENAME);
        if (!strncmp(path, config_root(), strlen(config_root()))) menu_add(TX("휴지통으로","Into the bin"), ACT_TRASH, 0);
    }
    else menu_add(TX("스티커 메모","Sticky note"), ACT_STUDIO, STUDIO_STICKY);
    menu_add(TX("메모장","Notes"), ACT_STUDIO, STUDIO_MEMO);
    if (mode == MODE_PLAYER && wall_on()) menu_add(TX("배경 떼기","Remove backdrop"), ACT_WALL_OFF, 0);
    else if (menu_count < 2 * MENU_PAGE - 2) menu_add(TX("그림판","Paint"), ACT_STUDIO, STUDIO_PAINT);
    if (menu_count < 2 * MENU_PAGE - 3) menu_add(TX("믹스테이프","Mixtape"), ACT_STUDIO, STUDIO_TAPE);
    if (mode == MODE_PLAYER) menu_add(TX("가사 맞추기","Time lyrics"), ACT_STUDIO, STUDIO_SYNC);
    menu_add(TX("탁상","Desk"), ACT_STUDIO, STUDIO_DESK);
    menu_add(TX("화면 저장","Screenshot"), ACT_SCREENSHOT, 0);
}

DRAWER_CODE static int menu_step(int by)
{
    if (menu_count <= MENU_PAGE || pod_home)
    {
        int next = menu_cursor + by;
        return pod_home ? (next < 0 ? 0 : next >= menu_count ? menu_count-1 : next)
                        : (next % menu_count + menu_count) % menu_count;
    }
    int page = menu_cursor / MENU_PAGE, row = menu_cursor % MENU_PAGE / 2, col = menu_cursor % 2;
    #define THERE(p, r, c) ((p) * MENU_PAGE + (r) * 2 + (c) < menu_count && menu_items[(p) * MENU_PAGE + (r) * 2 + (c)].name)
    if (by == 1 || by == -1)
    {
        if (by > 0 ? col == 0 && THERE(page, row, 1) : col == 1) col ^= 1;
        else { page ^= 1; col = by < 0; }           // past the edge: the other page
    }
    else if (by == MENU_PAGE || by == -MENU_PAGE) page ^= 1;
    else
        do row = (row + (by > 0 ? 1 : 3)) % 4; while (!THERE(page, row, 0));
    while (row && !THERE(page, row, 0)) row--;
    if (!THERE(page, row, col)) col = 0;
    #undef THERE
    return page * MENU_PAGE + row * 2 + col;
}

DRAWER_CODE static bool drawer_ready(void)
{
#ifdef MUSIC_USB
    if (pico_usb_reserved() && !strncmp(config_root(), "fat:", 4))
    {
        notice(TX("PC 연결을 끝내면 쓸 수 있어요","Ends with the PC connection."));
        return false;
    }
#endif
    if (*config_root()) return true;
    notice(TX("저장할 카드가 없어요","No card to write to."));
    return false;
}

DRAWER_CODE static void drawer_open(int page, const char *path)
{
    static app_model_t now __attribute__((section(".twl.bss.drawer")));
    if (mode == MODE_STUDIO || mode == MODE_MOVIE) return;
#ifdef MUSIC_USB
    const char *closed = pico_usb_closed(page);
    if (closed) { notice(closed); return; }
    if (!pico_usb_shut())       // a page that needs no card
#endif
    if (!drawer_ready()) return;
    app_model(&now, false);
    menu_count = notice_time = 0;
    queue_edit = false;
    // A button of the screen may answer when the stylus has left it.
    const uint32_t by = keysHeld();
    letters_pressed((by & KEY_TOUCH) || !(by & 0xfff) ? KEY_TOUCH : by);
    if (!studio_open(&now, page, path))
    {
        notice(TX("지금은 열 수 없어요","Cannot open it now."));
        ui_repaint();
        return;
    }
    ui_cancel_touch();
    drawer_from = mode;
    mode = MODE_STUDIO;
    leaving = false;
    ui_repaint();
}

// The file opens once the drawer is closed, from the list of its folder.
static char show_path[256];
static uint32_t show_at;
DRAWER_CODE bool app_show(const char *path, uint32_t at)
{
    if ((size_t)snprintf(show_path, sizeof(show_path), "%s%s", config_root(), path) < sizeof(show_path) &&
        file_exists(show_path)) { show_at = at; return true; }
    *show_path = 0;
    return false;
}

DRAWER_CODE static void show_file(void)
{
    static char dir[sizeof(br.cwd)];
    const char *slash = strrchr(show_path, '/');
    if (!slash || (size_t)(slash - show_path + 1) >= sizeof(dir)) return;
    if (mode == MODE_READER) reader_close();
    mode = MODE_BROWSER;
    snprintf(dir, sizeof(dir), "%.*s", (int)(slash - show_path + 1), show_path);
    if (!browser_open(&br, dir)) { notice(TX("폴더 열기 실패","Cannot open folder")); return; }
    for (int i = 0; i < br.count; i++)
        if (!br.entries[i].dir && !strcmp(br.entries[i].name, slash + 1))
        {
            br.cursor = i;
            if (app_pin(show_path) == PIN_LIST) break;      // the list itself, not its songs
            open_entry(i, MOVIE_NORMAL);
            if (mode == MODE_READER && show_at != TIME_UNKNOWN) reader_go(show_at);
            break;
        }
}

DRAWER_CODE static bool drawer_close(void)
{
    // A page that cannot be saved stays, with the reason on it. Asked
    // again, it is left anyway.
    if (!studio_close(leaving)) { leaving = true; return false; }
    mode = drawer_from;
    if (*show_path) { show_file(); *show_path = 0; }
    ui_repaint();
    return true;
}

DRAWER_CODE int app_pin(const char *path)
{
    if (music_list_format(path) >= 0) return PIN_LIST;
    switch (music_view_kind(path))
    {
    case 0: return PIN_SONG;
    case FILE_PICTURE: case FILE_PHOTO_PC: return PIN_PHOTO;
    default: return PIN_PAGE;
    }
}

DRAWER_CODE int app_here(char *path, size_t size, uint32_t *from, uint32_t *to)
{
    static char file[512];
    const char *full = reading;
    int pin;
    *from = TIME_UNKNOWN;
    *to = 0;
    if (mode == MODE_READER || (mode == MODE_STUDIO && drawer_from == MODE_READER))
    {
        pin = reader_state()->kind == FILE_PICTURE ? PIN_PHOTO : PIN_PAGE;
        if (pin == PIN_PAGE && !reader_place(from, to)) return PIN_NONE;
    }
    else if (mode == MODE_BROWSER && cursor_file(file, sizeof(file))) { full = file; pin = app_pin(file); }
    else return PIN_NONE;
    const char *s = strchr(full, ':');
    if (s && s[1] == '/') full = s + 2;
    return *full && (size_t)snprintf(path, size, "%s", full) < size ? pin : PIN_NONE;
}

DRAWER_CODE unsigned app_gain(void) { return ui_gain; }
DRAWER_CODE void app_tap(void) { effects_action(ACT_LIST_MOVE, 0, prefs.effects, ui_gain, theme); }

DRAWER_CODE void app_files_changed(void)
{
    if (!*br.cwd) return;
    static char cwd[sizeof(br.cwd)];
    int cursor = br.cursor;
    strcpy(cwd, br.cwd);
    if (browser_open(&br, cwd)) br.cursor = cursor < br.count ? cursor : br.count ? br.count - 1 : 0;
}

DRAWER_CODE static void trash_file(void)
{
    static char path[512];
    static now_playing_t np;
    if (!cursor_file(path, sizeof(path)) || !drawer_ready()) return;
    cover_drop();
    player_now(&np);
    if (np.valid && !strncmp(np.path, path, strlen(path)))
        notice(TX("재생 중인 곡은 옮길 수 없어요","That song is playing now."));
    else if (studio_trash(path))
    {
        notice(TX("서랍의 휴지통으로 옮겼어요","Moved to the drawer's bin."));
        app_files_changed();
    }
    else notice(TX("옮기지 못했어요","Could not move it."));
}

// The upper screen of the picture viewer behind the player.
static bool wall_wait;
DRAWER_CODE static bool wall_hang(uint32_t what)
{
    const reader_t *r = reader_state();
    if (mode != MODE_READER || r->kind != FILE_PICTURE || !r->gallery.pic.pixels.px) return false;
    if (wall_is(what)) { wall_off(); return true; }
    uint16_t *px = malloc(256 * 192 * 2);
    if (!px) return false;
    for (int i = 0; i < 256 * 192; i++) px[i] = 0x8000;
    gallery_blit(&r->gallery, px, false, media_pump_audio);
    const bool ok = wall_set(px, what);
    free(px);
    return ok;
}

DRAWER_CODE void app_drawn(const app_model_t *m)
{
    if (wall_wait && mode != MODE_BROWSER)
    {
        // Chosen in the list: the picture is open now.
        static uint32_t count;
        wall_wait = false;
        const bool ok = wall_hang(0x57000000 + ++count);
        app_do(ACT_VIEW_CLOSE, 0);
        notice(ok ? TX("재생 화면의 배경으로 걸었어요","It is behind the player now.") : TX("배경으로 쓸 수 없는 그림이에요","Cannot use this picture."));
    }
    if (mode != MODE_STUDIO && mode != MODE_MOVIE) studio_song(m);
    if (!shot || menu_count) return;
    shot = false;
    char name[96], line[112];
    if (drawer_ready() && studio_screenshot(m, name, sizeof(name)))
    {
        snprintf(line, sizeof(line), TX("서랍에 저장: %s","Into the drawer: %s"), name);
        notice(line);
    }
    else if (!notice_time) notice(TX("화면을 저장하지 못했어요","Could not save the screens."));
}

// The keyboard accepted a playlist name. On any error the name stays on
// the keyboard to be corrected; nothing existing is replaced.
__attribute__((noinline)) static void save_named(void)
{
    char name[112], note[160];
    export_result_t r = session_export_as(library_view()->query, name, sizeof(name));
    if (r != EXPORT_SAVED)
    {
        notice(r == EXPORT_NAME ? TX("쓸 수 없는 이름이에요","That name is not allowed.") :
               r == EXPORT_EXISTS ? TX("같은 이름이 있습니다","That name is already taken.") :
               TX("저장 실패","Cannot save."));
        return;
    }
    library_name_end();
    mode = MODE_QUEUE;
    if (library_view()->page==LIB_LISTS && !library_lists()) library_home();
    snprintf(note, sizeof(note), TX("보관함 · 저장한 목록 · %s","Library / Playlists / %s"), name);
    notice(note);
}

static bool focused_song(song_t *song)
{
    static char path[512];
    if (mode == MODE_LIBRARY) return library_song(library_view()->cursor, song);
    if (mode == MODE_QUEUE) return player_queue_song(queue_cursor, song, path);
    if (mode == MODE_PLAYER)
    {
        static now_playing_t np;
        player_now(&np);
        if (!np.valid) return false;
        *song = (song_t){np.path,np.info.tags.title,np.info.tags.artist,np.info.tags.album,
                         np.first_cd,np.end_cd,np.info.tags.track};
        return true;
    }
    if (!br.count || br.entries[br.cursor].dir || !decoder_supported(br.entries[br.cursor].name))
        return false;
    snprintf(path,sizeof(path),"%s",browser_path(&br, br.cursor));
    *song = (song_t){.path=path};
    return true;
}

static void toggle_favorite(void)
{
    song_t s;
    if (!focused_song(&s)) { notice(TX("곡을 먼저 선택하세요","Select a track first.")); return; }
    bool had = collection_contains(&s);
    if (!collection_star(&s)) { notice(TX("즐겨찾기 변경 실패","Cannot change favorites.")); return; }
    notice(had ? TX("즐겨찾기 해제","Removed from favorites") : TX("즐겨찾기 등록","Added to favorites"));
    collection_dirty = true;
    library_refresh();
}

static void queue_add(bool next)
{
    song_t s;
    if (!focused_song(&s))
    {
        notice(TX("음악 파일을 선택하세요","Select a music file."));
        return;
    }
    if (player_add_song(&s, next))
        notice(next ? TX("다음 곡으로 추가","Added as next track") : TX("대기열에 추가","Added to queue"));
    else notice(TX("곡 추가 실패","Cannot add track."));
}

static void queue_next(void)
{
    int at = player_queue_pos();
    if (at < 0 || at == queue_cursor) return;
    int to = at + (queue_cursor > at);
    if (player_move(queue_cursor, to))
    {
        queue_cursor = to;
        notice(TX("다음 곡으로 이동","Moved to next"));
    }
}

#ifdef MUSIC_WIFI
int app_wifi_volume(void) { return vol_db; }

void app_wifi_refresh(void)
{
    library_changed();
    // Received notes belong to the drawer's lists as well.
    if (mode != MODE_STUDIO) notes_open(config_root());
    if (mode == MODE_LIBRARY) library_sync();
    // browser_open replaces the listing only on success.
    if (*br.cwd)
    {
        int cursor=br.cursor;
        if (browser_open(&br,br.cwd) && cursor<br.count) br.cursor=cursor;
    }
}
#endif

void app_do(action_t act, int32_t arg)
{
#ifdef MUSIC_USB
    if (pico_usb_act(act, arg)) return;     // the PC's music, while this console is its speaker
#endif
    if (act != ACT_NONE && act != ACT_VOLUME && act != ACT_LOCK_TOGGLE &&
        act != ACT_SCREENS_TOGGLE && act != ACT_WAKE && player_loading())
        player_cancel_load();
    switch (act)
    {
    case ACT_NONE:
        break;
    case ACT_VIEW_MOVE:
        if (mode == MODE_READER)
        {
            const reader_t *r=reader_state();
            if (r->kind==FILE_PICTURE && (arg==READ_PREV || arg==READ_NEXT ||
                                         arg==READ_SHEET_BACK || arg==READ_SHEET_NEXT))
            {
                int step=(arg==READ_PREV || arg==READ_SHEET_BACK) ? -1 : 1;
                int i=br.cursor;
                while (br.count)
                {
                    i=(i+step+br.count)%br.count;
                    if (i==br.cursor) break;
                    if (!photo_entry(i) || ppm_is_file(browser_path(&br,i))) continue;
                    bool dual=r->gallery.dual;
                    reader_close();
                    mode=MODE_BROWSER;
                    open_entry(i,MOVIE_NORMAL);
                    if (mode==MODE_BROWSER) ui_repaint();
                    if (mode==MODE_READER && reader_state()->kind==FILE_PICTURE && dual)
                        reader_move(READ_DUAL);
                    break;
                }
                break;
            }
            if (r->menu==READ_TOOLS && (arg==READ_CHOOSE+TOOL_NOTE || (arg==READ_NEXT && r->cursor==TOOL_NOTE)))
            {
                reader_move(READ_CANCEL);
                drawer_open(STUDIO_STICKY, NULL);
                break;
            }
            begin_view();
            opening_view=r->kind==FILE_PICTURE;
            reader_move(arg);
            opening_view=false;
            if (view_cancelled()) {view_set_cancelled(false); ui_repaint();}
        }
        if (mode == MODE_MOVIE)
        {
            begin_view();
            movie_move(arg);
        }
        break;
    case ACT_STUDIO: drawer_open(arg, NULL); break;
    case ACT_STUDIO_CLOSE: drawer_close(); break;
    case ACT_STUDIO_FILE:
    {
        static char path[512];
        if (cursor_file(path, sizeof(path))) drawer_open(arg, path);
        break;
    }
    case ACT_TRASH: trash_file(); break;
    case ACT_SCREENSHOT: shot = true; break;
    case ACT_WALL:
        if (arg != -1) { wall_hang(arg); break; }
        app_do(ACT_LIST_OPEN, -1);
        wall_wait = mode == MODE_READER;
        break;
    case ACT_WALL_OFF:
        wall_off();
        notice(TX("테마의 배경으로 돌아왔어요","Back to the theme's own."));
        break;
    case ACT_FILM_TEXT:
        if (mode != MODE_MOVIE || !film_text_any()) break;
        if (arg) film_text_shift(arg);
        else film_text_next();
        break;
    case ACT_VIEW_CLOSE:
        if (mode == MODE_READER) reader_close();
        else if (mode == MODE_MOVIE) { movie_close(); film_text_close(); }
        else break;
        mode = MODE_BROWSER;
        ui_repaint();
        break;
    case ACT_LIBRARY:
        mode = MODE_LIBRARY;
        library_sync();
        if (arg) library_home();
        break;
    case ACT_LIBRARY_HOME:
        mode = MODE_LIBRARY;
        library_sync();
        library_home();
        break;
    case ACT_LIBRARY_BACK:
    {
        bool naming = library_view()->naming;
        if (library_back()) mode = naming ? MODE_QUEUE : MODE_BROWSER;
        break;
    }
    case ACT_LIBRARY_X:
        library_move(arg, 0);
        break;
    case ACT_LIBRARY_Y:
        library_move(0, arg);
        break;
    case ACT_LIBRARY_TOP:
        library_scroll(arg);
        break;
    case ACT_LIBRARY_SELECT:
    case ACT_LIBRARY_KEY:
    {
        library_result_t result = act == ACT_LIBRARY_KEY ? library_type(arg) : library_select(arg);
        if (result == LIB_PLAY) mode = MODE_PLAYER;
        if (result == LIB_SCAN) app_do(ACT_SCAN, 0);
        if (result == LIB_NAME) save_named();
        if (result == LIB_FULL) notice(TX("입력 길이 초과","The line is full."));
        if (result == LIB_ERROR) notice(TX("목록 또는 파일 확인 필요","Check the list and the file."));
        break;
    }
    case ACT_LIBRARY_FOCUS:
        library_focus(arg);
        break;
    case ACT_LIBRARY_CARET:
        library_caret(arg);
        break;
    case ACT_SCAN:
        if (!library_scan(arg ? br.cwd : "")) notice(TX("음악 찾기 시작 실패","Cannot start scan."));
        else if (!catalog_busy())
            notice(catalog_count() ? TX("찾기 중단 · 기존 목록 유지","Scan stopped. Library kept.") :
                                     TX("찾기 중단","Scan stopped"));
        else
        {
            mode = MODE_LIBRARY;
            library_home();
            notice(arg && *br.cwd ? TX("현재 폴더와 하위 폴더 찾기","Scanning folder and subfolders") : TX("저장 장치에서 음악 찾기","Scanning storage for music"));
        }
        break;
    case ACT_SEARCH:
        mode = MODE_LIBRARY;
        library_sync();
        library_search();
        break;
    case ACT_FAVORITE:
        toggle_favorite();
        break;
#ifdef MUSIC_WIFI
    case ACT_WIFI:
        menu_count=0;
        if (!library_pause() || (player_index_status()>=0 && player_index_status()<SEEK_SCAN_DONE))
            notice(TX("검색이나 탐색 준비를 먼저 마쳐 주세요","Finish scanning or indexing first"));
        else pc_open();
        break;
#endif
    case ACT_POD_HOME:
        mode = MODE_PLAYER;
        queue_edit = false;
        menu_count = notice_time = 0;
        pod_home = true;
        menu_add(TX("음악","Music"), ACT_LIBRARY_HOME, 0);
        menu_add(TX("재생 대기열","Up Next"), ACT_SHOW_QUEUE, 0);
        menu_add(TX("폴더","Folders"), ACT_SHOW_LIST, 0);
        menu_add(TX("검색","Search"), ACT_SEARCH, 0);
        menu_add(TX("설정","Settings"), ACT_SHOW_SETTINGS, 1);
        menu_add(TX("서랍","Drawer"), ACT_STUDIO, STUDIO_HOME);
        menu_add(TX("지금 재생 중","Now Playing"), ACT_SHOW_PLAYER, 0);
        menu_cursor = arg >= 0 && arg < menu_count ? arg : 0;
        break;
    case ACT_MENU:
        pod_home = false;
        if (arg && !menu_count) menu_open();
        else menu_count = 0;
        break;
    case ACT_MENU_MOVE:
        if (menu_count)
        {
            menu_cursor = menu_step(arg);
        }
        break;
    case ACT_MENU_GO:
    {
        int i = arg < 0 ? menu_cursor : arg;
        if (i < 0 || i >= menu_count || !menu_items[i].name) break;
        menu_count = 0;
        menu_item_t item = menu_items[i];
        app_do(item.act, item.arg);
        break;
    }
    case ACT_PREPARE_SEEK:
    {
        int scan = player_index_status();
        if (scan == SEEK_SCAN_DONE)
        {
            static now_playing_t current;
            player_now(&current);
            if (current.valid && current.approximate) player_seek_ms(current.pos_ms);
            notice(TX("정밀 탐색 준비 완료","Seek index already available."));
        }
        else if (scan >= 0)
        {
            player_index_cancel();
            notice(TX("탐색 준비 중단","Cancel indexing"));
        }
        else if (scan == SEEK_SCAN_IDLE && arg == SEEK_SCAN_IDLE && player_index_begin())
            notice_time = 0;
        else notice(TX("지금은 정밀 탐색 불가","Indexing unavailable now."));
        break;
    }
    case ACT_LOOP:
    {
        int phase = player_mark_loop();
        notice(phase < 0 ? TX("재생 중 0.25초 이상 지정해 주세요","Play at least 0.25s between A and B.") :
               phase == 1 ? TX("A 설정 · 끝에서 구간 버튼을 눌러요","A set. Tap again at the end.") :
               phase == 2 ? TX("A–B 반복 중","A-B loop active") : TX("구간 반복 해제","Stop A-B"));
        break;
    }
    case ACT_LOOP_CLEAR:
        player_clear_loop();
        notice(TX("구간 지움","Loop cleared"));
        break;
    case ACT_QUEUE_ADD:
        queue_add(arg != 0);
        break;
    case ACT_QUEUE_EDIT:
        queue_edit = arg != 0 && player_queue_len() > 1;
        if (queue_edit) notice(TX("이동할 위치 선택 · A 완료","Pick a position. A to finish."));
        break;
    case ACT_QUEUE_REMOVE:
        if (player_remove(queue_cursor))
        {
            int n = player_queue_len();
            if (queue_cursor >= n) queue_cursor = n ? n - 1 : 0;
            notice(TX("대기열에서 제거","Removed from queue"));
        }
        else notice(TX("목록 변경 실패","Cannot change queue."));
        break;
    case ACT_QUEUE_NEXT:
        queue_next();
        break;
    case ACT_QUEUE_EXPORT:
        // Name the playlist first. START with an empty line numbers it.
        if (!player_queue_len()) notice(TX("저장 실패","Cannot save."));
        else
        {
            queue_edit = false;
            library_name();
            mode = MODE_LIBRARY;
        }
        break;
    case ACT_PLAY_PAUSE:
        player_toggle_pause();
        break;
    case ACT_PREV:
        player_prev();
        break;
    case ACT_NEXT:
        player_next();
        break;
    case ACT_SEEK_REL:
        player_seek_relative(arg);
        break;
    case ACT_SEEK_TO:
        player_seek_ms((uint32_t)arg);
        break;
    case ACT_VOLUME:
        settings_dirty = true;
        set_volume(vol_db + arg);
        break;
    case ACT_SETTINGS_PAGE:
        theme_cursor = bind_slot = bind_choice = cycle_row = -1;
        settings_page = (unsigned)arg < PAGE_COUNT ? arg : PAGE_SOUND;
        settings_row = 0;
        break;
    case ACT_SETTINGS_MOVE:
        settings_row = step(settings_row, arg, page_rows(settings_page));
        break;
    case ACT_SETTINGS_STEP:
        setting_change(arg, -1);
        break;
    case ACT_SETTINGS_TAP:
        if ((int)((unsigned)arg / PREF_STRIDE) < page_rows(settings_page) && mode == MODE_SETTINGS)
        {
            settings_row = arg / PREF_STRIDE;
            if (arg % PREF_STRIDE) setting_change(0, arg % PREF_STRIDE - 1);
        }
        break;
    case ACT_CYCLE_OPEN:
        cycle_row = -1;
        if (arg && mode == MODE_SETTINGS && settings_page == PAGE_DISPLAY)
        {
            settings_row = ROW_TOP % PREF_ROWS;
            cycle_row = top_view;
        }
        break;
    case ACT_CYCLE_MOVE:
        if (cycle_row >= 0) cycle_row = step(cycle_row, arg, TOP_VIEWS);
        break;
    case ACT_CYCLE_SET:
        if (cycle_row >= 0 && (unsigned)arg < TOP_VIEWS * PREF_STRIDE)
        {
            cycle_row = arg / PREF_STRIDE;
            int choice = arg % PREF_STRIDE;
            unsigned mask = view_mask(&prefs), bit = 1u << cycle_row;
            unsigned next = choice == 1 ? mask & ~bit : choice == 2 ? mask | bit : mask ^ bit;
            if (!next)
            {
                notice(TX("위 화면을 하나 이상 켜 두세요","Keep at least one view on."));
                break;
            }
            notice_time = 0;
            if (mask == next) break;
            prefs.top_cycle = next;
            settings_dirty = true;
            // Direct selection is independent of the rotation. Only move
            // away if the user just switched off the current view.
            if (cycle_row == top_view && !(next & bit))
            {
                top_view = next_top_view(&prefs, top_view);
                diagnostics_detail = false;
            }
        }
        break;
    case ACT_CYCLE_ALL:
        if (cycle_row >= 0)
        {
            notice_time = 0;
            prefs.top_cycle = ALL_VIEWS;
            settings_dirty = true;
        }
        break;
    case ACT_BIND_OPEN:
        bind_slot = 0;
        bind_choice = -1;
        break;
    case ACT_BIND_CHOOSE:
        if ((unsigned)arg < BIND_COUNT) bind_slot = arg;
        if (bind_slot >= 0) bind_choice = binding_action(&prefs, bind_slot) - 1;
        break;
    case ACT_BIND_MOVE:
    {
        int *cursor = bind_choice >= 0 ? &bind_choice : &bind_slot;
        int count = bind_choice >= 0 ? FN_COUNT - 1 : BIND_COUNT;
        if (*cursor >= 0 && (arg == 4 || arg == -4))
        {
            // Up and down stay in the column; the last row is not full.
            int column = *cursor % 4, tall = (count - column + 3) / 4;
            *cursor = (*cursor / 4 + tall + arg / 4) % tall * 4 + column;
        }
        else if (*cursor >= 0 && (arg == 1 || arg == -1))
            *cursor = (*cursor + count + arg) % count;
        break;
    }
    case ACT_BIND_APPLY:
    case ACT_BIND_RESET:
        if ((unsigned)bind_slot < BIND_COUNT)
        {
            int choice = arg < 0 ? bind_choice : arg;
            if (act == ACT_BIND_RESET) prefs.binding[bind_slot] = FN_DEFAULT;
            else if ((unsigned)choice < FN_COUNT - 1) prefs.binding[bind_slot] = choice + 1;
            settings_dirty = true;
            bind_choice = -1;
        }
        break;
    case ACT_BIND_BACK:
        if (bind_choice >= 0) bind_choice = -1;
        else bind_slot = -1;
        break;
    case ACT_LANGUAGE:
        prefs.english = arg != 0;
        language_en = prefs.english;
        notice_time = 0;
        settings_dirty = true;
        ui_repaint();
        break;
    case ACT_MOTION:
        prefs.still = !arg;
        settings_dirty = true;
        ui_repaint();
        break;
    case ACT_LID_LOCK:
        prefs.lid_lock = arg != 0;
        settings_dirty = true;
        break;
    case ACT_EFFECTS:
        if ((unsigned)arg < FX_COUNT) prefs.effects = arg;
        settings_dirty = true;
        break;
    case ACT_START_SOUND:
        prefs.start_sound = arg != 0;
        settings_dirty = true;
        break;
    case ACT_SAVER:
        if ((unsigned)arg < SAVER_COUNT) prefs.saver = arg;
        settings_dirty = true;
        // X on the saver itself: it goes away for good, not just for now.
        if (saver && !prefs.saver)
        {
            app_do(ACT_WAKE, 0);
            app_activity();
            notice(TX("화면 보호기 꺼짐   START 설정","Saver is off. Turn it on in Settings."));
        }
        break;
    case ACT_SAVER_PREVIEW:
        enter_saver(prefs.saver ? prefs.saver : SAVER_CLOCK);
        break;
    case ACT_BLOCK:
        decoder_set_block(arg);
        settings_dirty = true;
        break;
    case ACT_IDLE:
        idle = arg >= 0 && arg <= 4 ? arg : 0;
        settings_dirty = true;
        app_activity();
        break;
    case ACT_ECONOMY:
        economy = arg != 0;
        settings_dirty = true;
        break;
    case ACT_DRIVES:
        if (browser_open(&br, "")) mode = MODE_BROWSER;
        break;
    case ACT_REPLAYGAIN:
        player_set_replaygain(arg);
        settings_dirty = true;
        break;
    case ACT_HEADROOM_CYCLE:
        settings_dirty = true;
        player_set_headroom(headroom_steps[(headroom_step() + 1) % 3]);
        break;
    case ACT_REPEAT_CYCLE:
        settings_dirty = true;
        player_set_repeat((player_get_repeat() + 1) % REPEAT_COUNT);
        break;
    case ACT_OUTPUT_TOGGLE:
        toggle_output();
        break;
    case ACT_SHOW_LIST:
        mode = MODE_BROWSER;
        break;
    case ACT_SHOW_PLAYER:
        mode = MODE_PLAYER;
        break;
    case ACT_SCREENS_TOGGLE:
        screens_on = !screens_on;
        set_screens(screens_on && !lid_closed);
        break;
    case ACT_LIST_MOVE:
    {
        int c = br.cursor + arg;
        if (c > br.count - 1)
            c = br.count - 1;
        if (c < 0)
            c = 0;
        br.cursor = c;
        break;
    }
    case ACT_LIST_OPEN:
        open_entry(arg,MOVIE_NORMAL);
        break;
    case ACT_MOVIE_FORCE:
        if (mode==MODE_BROWSER) open_entry(-1,arg==MOVIE_NO_SOUND ? MOVIE_NO_SOUND : MOVIE_FORCE);
        break;
    case ACT_LIST_ROOT:
        browser_open(&br, config_root());
        break;
    case ACT_LIST_UP:
        browser_up(&br);
        break;
    case ACT_LOG_DETAIL:
        diagnostics_detail = !diagnostics_detail;
        break;
    case ACT_LOG_WRITE:
    {
        char file[32];
        if (!diagnostics_count()) notice(TX("재생 후 잠시 기다려 주세요","Wait a moment after starting."));
        else if (diagnostics_save(file, sizeof(file))) notice(file);
        else notice(TX("진단 기록 저장 실패","Cannot save logs."));
        break;
    }
    case ACT_READ_CHECK:
        read_check();
        break;
    case ACT_CARD_TEST:
        card_test();
        break;
    case ACT_SHOW_SETTINGS:
        if (arg == -1)
            arg = mode != MODE_SETTINGS;
        if (arg && mode != MODE_SETTINGS)
        {
            prev_mode = mode;
            settings_page = PAGE_SOUND;
            bind_slot = bind_choice = cycle_row = -1;
            theme_cursor = -1;
            settings_row = 0;
            mode = MODE_SETTINGS;
        }
        else if (!arg && mode == MODE_SETTINGS)
            mode = prev_mode;
        break;
    case ACT_LIST_SELECT:
        if (arg >= 0 && arg < br.count)
            br.cursor = arg;
        break;
    case ACT_LIST_TOP:
        br.top = arg < 0 ? 0 : arg;
        break;
    case ACT_HEADROOM_SET:
        settings_dirty = true;
        if (arg >= 0 && arg < 3 && arg != headroom_step())
            player_set_headroom(headroom_steps[arg]);
        break;
    case ACT_REPEAT_SET:
        settings_dirty = true;
        player_set_repeat((repeat_t)arg);
        break;
    case ACT_LIST_DENSITY:
        settings_dirty = true;
        list_big = arg != 0;
        break;
    case ACT_BRIGHTNESS:
        if (arg >= 1 && arg <= 5)
            brightness = (int)systemSetBacklightLevel((u32)arg);
        break;
    case ACT_TOP_VIEW:
        settings_dirty = true;
        diagnostics_detail = false;
        top_view = arg < 0 || arg > 3 ? 0 : arg;
        break;
    case ACT_SHOW_QUEUE:
        mode = MODE_QUEUE;
        queue_cursor = player_queue_pos() < 0 ? 0 : player_queue_pos();
        queue_top = queue_cursor - 4;
        break;
    case ACT_SHUFFLE_SET:
        settings_dirty = true;
        player_set_shuffle(arg != 0);
        queue_cursor = player_queue_pos() < 0 ? 0 : player_queue_pos();
        queue_top = queue_cursor - 4;
        break;
    case ACT_QUEUE_MOVE:
    {
        int n = player_queue_len();
        int c = queue_cursor + arg;
        int to = c < 0 ? 0 : c >= n ? (n ? n - 1 : 0) : c;
        if (!queue_edit || player_move(queue_cursor, to)) queue_cursor = to;
        break;
    }
    case ACT_POD_PLAY:
        if (!queue_edit && queue_cursor >= 0 && queue_cursor < player_queue_len())
        {
            player_play_queue(queue_cursor);
            mode = MODE_PLAYER;
        }
        break;
    case ACT_QUEUE_PLAY:
        if (queue_edit)
        {
            if (arg >= 0 && player_move(queue_cursor, arg)) queue_cursor = arg;
            queue_edit = false;
            break;
        }
        if (arg >= 0)
            queue_cursor = arg;
        player_play_queue(queue_cursor);
        break;
    case ACT_QUEUE_TOP:
        queue_top = arg < 0 ? 0 : arg;
        break;
    case ACT_SLEEP_SET:
        sleep_min = arg;
        sleep_deadline = arg > 0 ? time(NULL) + arg * 60 : 0;
        break;
    case ACT_THEME_PICKER:
        theme_cursor = arg && mode == MODE_SETTINGS && settings_page == PAGE_DISPLAY ? theme : -1;
        if (theme_cursor >= 0 && !skin_count())
            app_do(ACT_THEME, !theme);
        break;
    case ACT_THEME_MOVE:
    {
        int n = skin_count();
        if (theme_cursor < 0 || !n) break;
        if (arg == 3 || arg == -3)
        {
            int column = theme_cursor % 3;
            int row = step(theme_cursor / 3, arg, (n + 2 - column) / 3);
            theme_cursor = column + row * 3;
        }
        else if (arg == 9 || arg == -9)
        {
            int base = step(theme_cursor / 9, arg, (n + 8) / 9) * 9;
            int next = base + theme_cursor % 9;
            theme_cursor = next < n ? next : n - 1;
        }
        else if (arg == 1 || arg == -1)
            theme_cursor = step(theme_cursor, arg, n);
        break;
    }
    case ACT_THEME:
        if (!ui_pick_theme(arg))
        {
            notice(TX("테마 파일을 확인해 주세요","Check the theme files."));
            break;
        }
        settings_dirty = true;
        theme = skin_count() ? arg : arg != 0;
        theme_cursor = -1;
        break;
    case ACT_LIST_VIEW:
        settings_dirty = true;
        list_flow = arg != 0;
        break;
    case ACT_STOP:
    {
        if (player_playing()) player_toggle_pause();
        player_seek_ms(0);
        break;
    }
    case ACT_VOLUME_SET:
        settings_dirty = true;
        set_volume(arg);
        break;
    case ACT_MUTE_TOGGLE:
        settings_dirty = true;
        if (vol_db > -41)
        {
            unmuted_db = vol_db;
            set_volume(-41);
        }
        else
            set_volume(unmuted_db);
        break;
    case ACT_EXIT:
        if (mode == MODE_STUDIO && !drawer_close()) break;
        if (mode == MODE_READER || mode == MODE_MOVIE) app_do(ACT_VIEW_CLOSE,0);
        exit_requested = true;
        break;
    case ACT_LOCK_TOGGLE:
        ui_cancel_touch();
        locked = !locked;
        break;
    case ACT_EQ_PAGE:
        eq_page = arg != 0 && eq_avail;
        break;
    case ACT_EQ_ON:
        settings_dirty = true;
        eq_on = arg != 0;
        eq_apply();
        break;
    case ACT_EQ_PRESET:
    case ACT_EQ_PRESET_STEP:
    {
        int n = eq_preset_count + 1;    // The presets and the custom curve
        int p = act == ACT_EQ_PRESET ? arg : ((eq_preset + arg) % n + n) % n;
        if (p < 0 || p >= n)
            break;
        settings_dirty = true;
        eq_preset = p;
        eq_on = true;
        eq_apply();
        break;
    }
    case ACT_EQ_BAND:
        eq_set_band(arg >> 8, (arg & 0xFF) + EQ_MIN_DB);
        break;
    case ACT_EQ_SELECT:
        if (arg >= 0 && arg < EQ_BANDS)
            eq_sel = arg;
        break;
    case ACT_EQ_NUDGE:
        eq_set_band(eq_sel, eq_gains()[eq_sel] + arg);
        break;
    case ACT_TONE_STEP:
        settings_dirty = true;
        tone = (tone + TONE_COUNT + arg) % TONE_COUNT;
        player_set_tone(tone);
        break;
    case ACT_WAKE:
        if (!screens_on || saver)
        {
            screens_on = true;
            set_screens(!lid_closed);
        }
        break;
    }
    if (act != ACT_NONE && mode != MODE_MOVIE && screens_on && !lid_closed && !saver)
    {
        int voice = act == ACT_THEME_MOVE && theme_cursor >= 0 ? theme_cursor : theme;
        effects_action(act, arg, prefs.effects, ui_gain, voice);
    }
}

static uint32_t stack_free;

void app_stats(uint32_t span, uint32_t ui_ticks)
{
    stack_free = main_stack_free();
    if (notice_time > 0) notice_time--;
    if (desk_tick())
    {
        // The alarm or the end of the timer: the desk with its bell.
        app_do(ACT_WAKE, 0);
        app_do(ACT_STUDIO, STUDIO_DESK);
    }
    uint32_t dec, src;
    player_take_times(&dec, &src);
    cpu_dec = (uint64_t)dec * 1000 / span;
    cpu_src = (uint64_t)src * 1000 / span;
    cpu_isr = (uint64_t)audio_take_isr_time() * 1000 / span;
    cpu_ui = (uint64_t)ui_ticks * 1000 / span;
    // Sleep timer: pause, then screens off.
    if (sleep_deadline && time(NULL) >= sleep_deadline)
    {
        sleep_deadline = 0;
        sleep_min = 0;
        if (mode == MODE_MOVIE) movie_pause();
#ifdef MUSIC_USB
        else if (pico_usb_speaker()) pico_usb_hush();
#endif
        else if (player_playing()) player_toggle_pause();
        if (screens_on)
        {
            screens_on = false;
            set_screens(false);
        }
    }
    if (mode != MODE_MOVIE && mode != MODE_READER && mode != MODE_STUDIO && screens_on && !lid_closed && (idle || prefs.saver))
    {
        if (idle_elapsed < 120) idle_elapsed++;
        if (idle && idle_elapsed >= idle_limits[idle])
        {
            screens_on = false;
            set_screens(false);
        }
        else if (prefs.saver && !saver && !player_loading() && !catalog_busy() &&
                 !ui_busy() && idle_elapsed >= saver_delay(idle))
            enter_saver(prefs.saver);
    }
    static now_playing_t audible;
    player_now(&audible);
    diagnostic_window_t window = {span, stack_free, cpu_dec, cpu_src, cpu_isr, cpu_ui,
                                  vol_db, top_view, app_screens_visible(), economy};
    // Video PCM does not belong in music diagnostics, history or resume data.
    if (mode != MODE_MOVIE)
    {
        diagnostics_sample(&audible, &window);
        collection_observe(&audible);
#ifdef MUSIC_USB
        const now_playing_t *pc = pico_usb_heard();     // it plays here as well
        heard_observe(pc ? pc : &audible);
#else
        heard_observe(&audible);
#endif
    }
    if (history_delay < 15) history_delay++;
    // The ARM7 switches the lights and drives the cartridge. Give it one job
    // at a time: after a change of the screens the rest waits a second.
    if (power_changed) power_changed = false;
    else
#ifdef MUSIC_WIFI
    if (!pc_transferring())
#endif
        app_save(false);
    // Battery every 10 s (the ARM7 answers over the FIFO).
    static int n;
    if (n++ % 10 == 0)
    {
        u32 b = getBatteryLevel();
        battery = b & BATTERY_LEVEL_MASK;
        charging = b & BATTERY_CHARGER_CONNECTED;
    }
    for (int i = 0; i < PROF_COUNT; i++)
    {
        cpu_prof[i] = (uint64_t)prof_acc[i] * 1000 / span;
        prof_acc[i] = 0;
    }
}

void app_model(app_model_t *m, bool with_status)
{
    if (mode != MODE_QUEUE) queue_edit = false;
    // Anything that left the keyboard (a panel, an error) drops the name.
    if (mode != MODE_LIBRARY && library_view()->naming) library_name_end();
    m->queue_edit = queue_edit;
    m->library = library_view();
    m->menu = menu_items;
    m->pod_home = menu_count && pod_home;
    m->menu_count = menu_count;
    m->menu_cursor = menu_cursor;
    if (player_take_load_failure())
    {
        if (mode == MODE_PLAYER && !player_queue_len()) mode = MODE_BROWSER;
        notice(TX("재생할 수 있는 곡이 없습니다","No playable tracks."));
    }
    m->notice = player_loading() ? TX("재생 가능한 곡 찾는 중 · B 취소","Finding music  ·  B Cancel") :
                notice_time > 0 ? notice_text : NULL;
    if (!m->notice && mode == MODE_PLAYER)
    {
        static char progress[80];
        int scan = player_index_status();
        if (scan >= 0 && scan < SEEK_SCAN_DONE)
        {
            snprintf(progress,sizeof(progress),TX("정밀 탐색 준비  %d%%  ·  B 중단","Seek index  %d%%  ·  B Stop"),scan);
            m->notice = progress;
        }
    }
    m->mode = mode;
    m->screens_visible = app_screens_visible();
    player_now(&m->np);
    static char star_path[512];
    static uint32_t star_first, star_end;
    static unsigned star_revision;
    static bool starred;
    if (m->np.valid && (star_revision != collection_revision() || star_first != m->np.first_cd ||
        star_end != m->np.end_cd || strcmp(star_path, m->np.path)))
    {
        song_t song = {.path=m->np.path, .first=m->np.first_cd, .end=m->np.end_cd};
        starred = collection_contains(&song);
        star_revision = collection_revision();
        star_first = song.first;
        star_end = song.end;
        strcpy(star_path, song.path);
    }
    m->favorite = m->np.valid && starred;
    if (with_status)
        audio_get_status(&m->st);
    m->br = &br;
    m->vol_db = vol_db;
    m->headroom_step = headroom_step();
    m->replaygain = player_get_replaygain();
    m->repeat = player_get_repeat();
    m->msg = m->np.error ? decoder_reason(m->np.error, language_en) : backend_msg;
    m->cpu_dec = cpu_dec;
    m->cpu_src = cpu_src;
    m->cpu_isr = cpu_isr;
    m->cpu_ui = cpu_ui;
    memcpy(m->cpu_prof, cpu_prof, sizeof(cpu_prof));
    m->bad_frames = decoder_bad_frames;
    m->io_errors = decoder_io_errors;
    m->clipped = player_clip_count();
    m->stack_free = stack_free;
    m->settings_page = settings_page;
    m->prefs = prefs;
    m->cycle_row = mode == MODE_SETTINGS && settings_page == PAGE_DISPLAY ? cycle_row : -1;
    m->bind_slot = mode == MODE_SETTINGS ? bind_slot : -1;
    m->bind_choice = mode == MODE_SETTINGS ? bind_choice : -1;
    m->saver = saver;
    m->settings_row = settings_row;
    m->idle = idle;
    m->economy = economy;
    m->block = decoder_get_block();
    m->save_failed = save_failed || collection_failed;
    m->list_big = list_big;
    m->brightness = brightness;
    m->top_view = top_view;
    m->diagnostics_detail = diagnostics_detail;
    m->shuffle = player_get_shuffle();
    m->theme = theme;
    m->theme_cursor = mode == MODE_SETTINGS && settings_page == PAGE_DISPLAY ? theme_cursor : -1;
    m->list_flow = list_flow;
    m->sleep_min = sleep_min;
    m->sleep_left_s = sleep_deadline ? (int)(sleep_deadline - time(NULL)) : 0;
    if (m->sleep_left_s < 0)
        m->sleep_left_s = 0;
    m->locked = locked;
    m->queue_cursor = queue_cursor;
    m->queue_top = queue_top;
    m->battery = battery;
    m->charging = charging;

    // The theme decides whether the EQ applies; the page closes with the
    // settings; while it is open the output FIFO is kept short so changes
    // are heard at once.
    bool av = ui_eq_available();
    if (av != eq_avail)
    {
        eq_avail = av;
        eq_apply();
    }
    if (mode != MODE_SETTINGS || !eq_avail)
        eq_page = false;
    player_set_low_latency(eq_page && m->screens_visible && !saver);
    m->eq_avail = eq_avail;
    m->eq_page = eq_page;
    m->eq_on = eq_on;
    m->eq_running = player_eq_running();
    m->eq_preset = eq_preset;
    m->eq_sel = eq_sel;
    memcpy(m->eq_gain, eq_gains(), sizeof(m->eq_gain));
    m->tone = tone;
#ifdef MUSIC_USB
    pico_usb_model(m);
#endif
}

void app_background(void)
{
    if (mode == MODE_MOVIE || !app_screens_visible() || saver || !player_background_ready()) return;
    int scan = player_index_status();
    if (scan >= 0 && scan < SEEK_SCAN_DONE)
    {
        int result = player_index_step();
        if (result == SEEK_SCAN_DONE) notice(TX("정밀 탐색 준비 완료","Seek index ready"));
        else if (result == SEEK_SCAN_FAILED) notice(TX("준비 실패 · 기존 탐색 유지","Index failed. Standard seek active."));
        // Do not stack a directory read on top of this storage access.
        return;
    }
    const catalog_status_t *found = catalog_status();
    const catalog_phase_t previous = found->phase;
    const uint32_t revision = found->revision;
    uint32_t start = cpuGetTiming();
    // Give input and rendering a turn between chunks. An individual storage
    // call can still stall, so never begin optional work below the threshold.
    int steps = economy ? 1 : player_playing() ? 3 : 12;
    for (int i=0; i<steps && library_step(); i++)
        if (cpuGetTiming() - start > BUS_CLOCK / 250 || !player_background_ready()) break;
    // An automatic check that changed nothing stays silent.
    if (found->revision != revision && !found->resumed)
    {
        char note[96];
        if (found->phase == CAT_VOLATILE) notice(TX("찾기 완료 · 색인 저장 실패","Scan done. Cannot save index."));
        else if (found->partial)
        {
            snprintf(note, sizeof(note), TX("보관함 용량 부족   %u곡 등록","Library full at %u tracks."), found->found);
            notice(note);
        }
        else if (found->unread && !found->quiet)
        {
            snprintf(note, sizeof(note), TX("찾기 완료 · 못 읽은 폴더 %u개","Scan done. Folders not read: %u"), found->unread);
            notice(note);
        }
        else notice(TX("보관함 갱신 완료","Library updated"));
    }
    else if (found->phase == CAT_ERROR && previous != CAT_ERROR)
        notice(catalog_count() ? TX("찾기 실패 · 기존 목록 유지","Scan failed. Library kept.") :
                                 TX("찾기 실패 · 카드를 확인해 주세요","Scan failed. Check the card."));
    if (cpuGetTiming() - start < BUS_CLOCK / 250) studio_background();
}

bool app_exit_requested(void)
{
    return exit_requested;
}
