// Timer, stopwatch and alarm. Their clock counts processor ticks and goes on
// while the drawer is closed; desk_tick() is its heartbeat.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <nds.h>
#include "desk_tools.h"
#include "../audio_out.h"
#include "../player.h"
#include "../pc_sound.h"
#include "../storage.h"
#include "../../../common/spu_ipc.h"

// ---------------------------------------------------------------------------
// The clock

static uint64_t ticks;              // since the first call
static uint32_t last_tick;
static bool started;

uint64_t desk_ms(void)
{
    const uint32_t t = cpuGetTiming();
    if (started) ticks += t - last_tick;
    started = true;
    last_tick = t;
    return ticks * 1000 / BUS_CLOCK;
}

// The processor's counter turns over every 128 seconds. If the program stood
// still for longer, the time of day knows; it is believed when two looks in
// a row agree.
static uint32_t catch_up(uint64_t t)     // the milliseconds put in
{
    uint32_t put = 0;
#if !defined(MUSIC_UI_TEST) || defined(DESK_CLOCK)    // screen shots have a made-up clock
    static time_t wall0;
    static uint64_t ms0;
    static int32_t missed;
    const time_t wall = time(NULL);
    if (wall == (time_t)-1) return 0;
    const int64_t late = wall0 ? (int64_t)(wall - wall0) - (int64_t)((t - ms0) / 1000) : 0;
    if (wall0 && late > 2 && late < 7 * 86400)
    {
        if (!missed || late - missed > 2 || late - missed < -2) { missed = (int32_t)late; return 0; }
        ticks += (uint64_t)late * BUS_CLOCK;
        put = (uint32_t)late * 1000;
        t = ticks * 1000 / BUS_CLOCK;
    }
    missed = 0;
    if (!wall0 || late > 2 || late < -2) { wall0 = wall; ms0 = t; }
#else
    (void)t;
#endif
    return put;
}

// ---------------------------------------------------------------------------
// Bell. Its own channel of the sound chip, at its own loudness.

static void bell(void)
{
    static uint8_t clip[BELL_BYTES] __attribute__((aligned(32)));
    static bool made;
    if (!made)
    {
        bell_make(clip);
#ifndef MUSIC_UI_TEST
        DC_FlushRange(clip, sizeof(clip));
#endif
        made = true;
    }
#ifdef MUSIC_UI_TEST
    extern void ui_test_effect(const uint8_t *data, unsigned words, unsigned volume);
    ui_test_effect(clip, BELL_BYTES / 4, 26);
#else
    spu_cue_t msg = {(uint32_t)(uintptr_t)clip, BELL_BYTES / 4, 26};
    fifoSendDatamsg(CUE_FIFO_CHANNEL, sizeof(msg), (u8 *)&msg);
#endif
}

// ---------------------------------------------------------------------------
// State

enum { TIMER_MOST = 99 * 60 + 59 };     // seconds
static struct { bool on, begun; int set; uint32_t left; uint64_t end; } timer = {.set = 180, .left = 180000};
enum { LAPS = 50 };
static struct { bool on; uint64_t from; uint32_t sum; uint32_t lap[LAPS]; int laps, top; } watch;

enum { RING_BELL, RING_QUEUE, RING_SONG };
typedef struct {
    uint8_t version, on, hour, minute, days, sound, spare[2];   // days: bit 0 = Sunday, 0 = once
    uint32_t seconds;
    char song[256], title[96], artist[64];                      // path from the card's root
} alarm_t;
static alarm_t wake = {.version = 1, .hour = 7, .minute = 30, .days = 0x3e};
static bool alarm_read, alarm_dirty;
static uint32_t alarm_seen;             // the last minute that was looked at

static struct {
    enum { QUIET, TIMER_END, ALARM } kind;
    bool music, came;                   // came: the ringing opened the drawer
    uint8_t naps;
    int db;                             // the volume before
    uint64_t since, last;
} ringing;
static uint64_t nap_until;

static uint32_t timer_left(uint64_t t) { return !timer.on ? timer.left : timer.end > t ? (uint32_t)(timer.end - t) : 0; }
static uint32_t watch_now(uint64_t t) { return watch.sum + (watch.on ? (uint32_t)(t - watch.from) : 0); }

static const char *alarm_path(char out[96])
{
    snprintf(out, 96, "%s_dsimusic", card());
    mkdir(out, 0777);
    snprintf(out, 96, "%s_dsimusic/drawer", card());
    mkdir(out, 0777);
    snprintf(out, 96, "%s_dsimusic/drawer/alarm.dat", card());
    return out;
}

static void alarm_load(void)
{
    if (alarm_read || !*card() || pico_usb_shut()) return;
    alarm_read = true;
    static alarm_t a;
    char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/alarm.dat", card());
    if (store_load(path, &a, sizeof(a), false) != sizeof(a) || a.version != 1 || a.hour > 23 || a.minute > 59 || a.sound > RING_SONG) return;
    a.song[sizeof(a.song) - 1] = a.title[sizeof(a.title) - 1] = a.artist[sizeof(a.artist) - 1] = 0;
    a.days &= 127;
    wake = a;
}

bool alarm_store(void)
{
    char path[96];
    if (!alarm_dirty || pico_usb_shut()) return true;   // kept, and written when the card is back
    if (!store_save(alarm_path(path), &wake, sizeof(wake))) return false;
    alarm_dirty = false;
    return true;
}

// ---------------------------------------------------------------------------
// Ringing

static uint16_t gain(int db)            // 32768 x 10^(db/20), as in app.c
{
    static const uint16_t table[41] = {
        32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045, 11627, 10362, 9235, 8231, 7336, 6538, 5827, 5193, 4629, 4125, 3677,
        3277, 2920, 2603, 2320, 2068, 1843, 1642, 1464, 1305, 1163, 1036, 924, 823, 734, 654, 583, 519, 463, 413, 368, 328};
    return db < -40 ? 0 : db > 0 ? table[0] : table[-db];
}

static const app_model_t *player_state(void)
{
    static app_model_t m;
    app_model(&m, false);
    return &m;
}

enum { FADE = 30, SOFT = -12, NAP = 5 * 60000 };
static int loudest(void) { return ringing.db < SOFT ? SOFT : ringing.db; }

// Somebody who draws or watches a film needs a word, not a siren.
static bool busy(void) { return app_mode() == MODE_MOVIE || (studio_active() && !desk_shown()); }

static bool song_from_queue(void)
{
    // Not once more into the queue every morning.
    static char path[512];
    const size_t root = strlen(card());
    song_t s;
    for (int i = 0; player_queue_song(i, &s, path); i++)
    {
        if (strncmp(path, card(), root) || strcmp(path + root, wake.song)) continue;
        player_play_queue(i);
        return true;
    }
    return false;
}

static bool start_music(void)
{
    if (wake.sound == RING_BELL || app_mode() == MODE_MOVIE || pico_usb_speaker()) return false;
    ringing.db = player_state()->vol_db;
    audio_set_gain(gain(-40));
    bool ok = false;
    if (wake.sound == RING_SONG && *wake.song)
    {
        static note_t n;
        memset(&n, 0, sizeof(n));
        strcpy(n.song, wake.song);
        strcpy(n.title, wake.title);
        strcpy(n.artist, wake.artist);
        n.at = TIME_UNKNOWN;
        ok = song_from_queue() || play_song(&n);
    }
    if (!ok && player_queue_len() > 0)
    {
        if (!player_playing()) app_do(ACT_PLAY_PAUSE, 0);
        ok = player_playing();
    }
    if (!ok) audio_set_gain(gain(ringing.db));
    return ok;
}

static void ring_start(int kind, uint64_t t)
{
    if (ringing.kind == ALARM) return;
    ringing.kind = kind;
    ringing.since = ringing.last = t;
    ringing.music = kind == ALARM && start_music();
    if (kind == TIMER_END) pico_usb_hush();     // the music of the PC pauses for the bell
    if (!ringing.music) bell();
}

static void ring_over(void)
{
    if (ringing.music) audio_set_gain(gain(player_state()->vol_db));
    const bool came = ringing.came;
    ringing.kind = QUIET;
    ringing.music = ringing.came = false;
    if (came && studio_active()) leave_drawer();
}

void ring_stop(void)
{
    if (ringing.kind == QUIET) return;
    if (ringing.music && player_playing()) app_do(ACT_PLAY_PAUSE, 0);
    ringing.naps = 0;
    ring_over();
}

static void ring_nap(uint64_t t)
{
    nap_until = t + NAP;
    const uint8_t naps = ringing.naps + 1;
    ring_stop();
    ringing.naps = naps;
}

static void ring_go_on(void)
{
    // Nobody wants the song to vanish because the volume was down.
    if (ringing.music && ringing.db < SOFT) app_do(ACT_VOLUME_SET, SOFT);
    ringing.naps = 0;
    ring_over();
}

bool desk_ringing(void) { return ringing.kind != QUIET; }

static bool ring_beat(uint64_t t)       // once a second
{
    const uint32_t sec = (uint32_t)(t - ringing.since) / 1000;
    if (ringing.music)
    {
        const app_model_t *m = player_state();
        // Another volume or a pause is an answer too.
        if (m->vol_db != ringing.db || (sec > 5 && !player_playing() && !player_loading())) { ringing.naps = 0; ring_over(); return true; }
        const int most = loudest();
        if (sec <= FADE + 1) audio_set_gain(gain(sec >= FADE ? most : -40 + (most + 40) * (int)sec / FADE));
        return false;
    }
    if (sec >= (busy() ? 8 : ringing.kind == ALARM ? 120 : 60))
    {
        if (ringing.kind == ALARM && !busy() && ringing.naps < 3) ring_nap(t);
        else ring_stop();
        return true;
    }
    bell();
    return false;
}

static bool due(uint32_t minute)
{
    return minute % 1440 == wake.hour * 60u + wake.minute && (!wake.days || wake.days >> desk_weekday(minute / 1440) & 1);
}

static bool alarm_beat(uint64_t t)
{
    alarm_load();
    if (nap_until && t >= nap_until) { nap_until = 0; ring_start(ALARM, t); return true; }
    const uint32_t minute = clock_minutes();
    if (!wake.on || !minute || !alarm_seen || minute < alarm_seen || minute - alarm_seen > 10) { alarm_seen = minute; return false; }
    bool now_ = false;
    while (alarm_seen < minute) now_ |= due(++alarm_seen);
    if (!now_) return false;
    if (!wake.days) { wake.on = false; alarm_dirty = true; }
    ringing.naps = 0;
    ring_start(ALARM, t);
    return true;
}

// Every frame with the desk open, once a second without it.
bool desk_beat(void)
{
    static uint64_t second;
    uint64_t t = desk_ms();
    bool news = false;
    if (timer.on && t >= timer.end)
    {
        timer.on = timer.begun = false;
        timer.left = timer.set * 1000;
        ring_start(TIMER_END, t);
        news = true;
    }
    if (t - second < 900) return news;
    second = t;
    const uint32_t put = catch_up(t);
    if (put) { t += put; second = t; ringing.since += put; ringing.last += put; }    // not older for it
    news |= alarm_beat(t);
    if (ringing.kind != QUIET && t - ringing.last >= 900) { ringing.last = t; news |= ring_beat(t); }
    if (alarm_dirty && !studio_active() && player_background_ready()) alarm_store();
    return news;
}

bool desk_tick(void)
{
    const int was = ringing.kind;
    desk_beat();
    if (ringing.kind == QUIET || ringing.kind == was) return false;
    if (desk_shown()) return false;     // it shows by itself
    if (studio_active())
    {
        // Another page is open: say it there and leave the page alone.
        toast(ringing.kind == ALARM ? TX("알람이에요", "Alarm") : TX("타이머가 끝났어요", "The timer is up"));
        return false;
    }
    if (app_mode() == MODE_MOVIE) return false;
    ringing.came = true;
    return true;
}

static void clock_words(char *out, size_t size, int minute)
{
    if (language_en) snprintf(out, size, "%d:%02d", minute / 60 % 24, minute % 60);
    else snprintf(out, size, "%s %d:%02d", minute / 60 % 24 < 12 ? "오전" : "오후", (minute / 60 + 11) % 12 + 1, minute % 60);
}

static const seg_t large = {38, 73, 9, 8}, middle = {28, 53, 7, 6}, small = {16, 31, 4, 4}, tiny = {9, 17, 2, 3};

enum { B_FIRST = 0, B_SECOND, B_THIRD };

void ring_draw(bool all)
{
    static char was[12];
    char t[16], line[64];
    const bool alarm_rings = ringing.kind == ALARM, lit = ms() / 400 % 3 != 2;
    int y, mo, d, h, mi, s;
    clock_now(&y, &mo, &d, &h, &mi, &s);
    clock_words(line, sizeof(line), h * 60 + mi);
    desk_head(alarm_rings ? TX("알람", "Alarm") : TX("타이머", "Timer"), clock_minutes() ? line : "");
    if (part(0, 1)) desk_window(16, 42, 224, 100);
    if (alarm_rings) snprintf(t, sizeof(t), "%2d%c%02d", h, lit ? ':' : ';', mi);
    else snprintf(t, sizeof(t), lit ? "00:00" : "  ;  ");
    seg_update(&large, (256 - seg_width(&large, "00:00")) / 2, 56, t, T->accent, was, all);
    if (alarm_rings && ringing.music && now()->np.valid)
    {
        const now_playing_t *np = &now()->np;
        const char *name = strrchr(np->path, '/');
        clip_text(line, sizeof(line), *np->info.tags.title ? np->info.tags.title : name ? name + 1 : np->path);
    }
    else snprintf(line, sizeof(line), "%s", alarm_rings ? TX("일어날 시간이에요", "Time to get up") : TX("시간이 다 됐어요", "Time is up"));
    if (part(1, hs(1, line))) { fill(TOP, 0, 150, 256, 24, T->bg); label16(TOP, 16, 154, 224, line, heading_ink(), CENTER); }
    title(alarm_rings ? TX("알람", "Alarm") : TX("타이머", "Timer"));
    action("");
    if (alarm_rings)
    {
        btn(B_FIRST, 28, 34, 200, 40, false, TX("5분 뒤에 다시", "Again in 5 minutes"));
        if (ringing.music) btn(B_SECOND, 28, 82, 200, 40, false, TX("계속 듣기", "Keep listening"));
        btn(B_THIRD, 28, ringing.music ? 130 : 82, 200, 40, true, TX("끄기", "Stop"));
    }
    else
    {
        btn(B_FIRST, 28, 34, 200, 40, false, TX("한 번 더", "Once more"));
        btn(B_THIRD, 28, 82, 200, 40, true, TX("끄기", "Stop"));
    }
}

void ring_event(int id)
{
    const uint64_t t = desk_ms();
    if (ringing.kind == TIMER_END && id == B_FIRST)
    {
        ringing.came = false;
        ring_stop();
        timer.begun = timer.on = true;
        timer.end = t + timer.left;
        pico_usb_go_on();
        tool_go(TOOL_TIMER);
    }
    else if (id == B_FIRST) ring_nap(t);
    else if (id == B_SECOND) ring_go_on();
    else if (id == B_THIRD) ring_stop();
}

// ---------------------------------------------------------------------------
// Buttons that count on while they are held

bool desk_repeat(int id, bool *swallow)
{
    static int held = -1;
    static uint32_t next;
    static int count;
    if (!pressed(id)) { if (held == id) held = -1; return false; }
    if (held != id) { held = id; count = 0; next = ms() + 400; *swallow = false; return false; }
    if (ms() < next) return false;
    next = ms() + (++count > 12 ? 45 : 110);
    *swallow = true;                    // the lift itself no longer counts
    return true;
}

static bool swallow;
static bool lifted(int id)              // an event that only ends a repeat
{
    (void)id;
    const bool r = swallow;
    swallow = false;
    return r;
}

static bool held_key(const pad_t *p, void (*event)(int), int from, int to)
{
    // A held down counts on, for the buttons that change a number.
    if (!(p->rep & KEY_A) || (p->down & KEY_A) || focus() < from || focus() > to) return false;
    event(focus());
    return true;
}

static void minus_plus(int id, int x, int y, const char *what)
{
    // "분 [-][+]"
    char key[16];
    snprintf(key, sizeof(key), "%s", what);
    if (part(20 + id, hs(1, key))) { fill(BOT, x, y, 26, 24, T->bg); label(BOT, x, y + 6, 26, what, T->text, CENTER); }
    btn(id, x + 28, y, 40, 24, false, "－");
    btn(id + 1, x + 72, y, 40, 24, false, "＋");
}

// ---------------------------------------------------------------------------
// Timer

enum { T_MIN = 0, T_SEC = 2, T_QUICK = 4, T_START = 8, T_RESET };
static const uint8_t quick[4] = {3, 5, 10, 30};

static void timer_draw(bool all)
{
    static char was[12];
    const uint64_t t = desk_ms();
    const uint32_t left = timer_left(t);
    const int sec = (int)((left + 999) / 1000);
    char text[16], line[64] = "", when[24];
    if (timer.on && clock_minutes())
    {
        int y, mo, d, h, mi, s;
        clock_now(&y, &mo, &d, &h, &mi, &s);
        clock_words(when, sizeof(when), (h * 3600 + mi * 60 + s + sec) / 60);
        snprintf(line, sizeof(line), TX("%s에 끝나요", "Until %s"), when);
    }
    else if (timer.begun && !timer.on) snprintf(line, sizeof(line), "%s", TX("잠깐 멈춤", "Paused"));
    desk_head(TX("타이머", "Timer"), line);
    if (part(0, 1)) { desk_window(16, 44, 224, 132); all = true; }
    snprintf(text, sizeof(text), "%02d%c%02d", sec / 60, !timer.on || left / 500 % 2 ? ':' : ';', sec % 60);
    seg_update(&large, (256 - seg_width(&large, "00:00")) / 2, 60, text, T->text, was, all);
    // Twenty blocks that run out.
    enum { N = 25 };
    const uint32_t whole = timer.set * 1000u;
    int blocks = whole ? (int)(((uint64_t)left * N + whole - 1) / whole) : 0;
    if (blocks > N) blocks = N;
    if (part(1, blocks))
        for (int i = 0; i < N; i++) rect(TOP, 48 + i * 7, 150, 5, 12, i < blocks ? T->accent : desk_ghost());
    if (part(2, timer.on)) sprite_draw(TOP, &desk_bell, 30, 150, timer.on ? T->text : desk_ghost());

    title(TX("타이머", "Timer"));
    action("");
    for (int i = 0; i < 4; i++)
    {
        char name[16];
        snprintf(name, sizeof(name), TX("%d분", "%d min"), quick[i]);
        btn(T_QUICK + i, 6 + 62 * i, 28, 58, 24, timer.set == quick[i] * 60, name);
    }
    minus_plus(T_MIN, 6, 58, TX("분", "min"));
    minus_plus(T_SEC, 134, 58, TX("초", "sec"));
    btn(T_START, 6, 90, 158, 46, timer.on, timer.on ? TX("멈춤", "Pause") : timer.begun ? TX("이어서", "Go on") : TX("시작", "Start"));
    btn(T_RESET, 170, 90, 80, 46, false, TX("처음으로", "Reset"));
}

static void timer_set(int sec)
{
    timer.set = sec < 0 ? 0 : sec > TIMER_MOST ? TIMER_MOST : sec;
    timer.left = timer.set * 1000;
    timer.on = timer.begun = false;
}

static void timer_count(int id)
{
    // While it runs, a minute more or less for this time only.
    const int by = id == T_MIN ? -60 : id == T_MIN + 1 ? 60 : id == T_SEC ? -1 : 1;
    if (!timer.begun) { timer_set(timer.set + by); return; }
    const uint64_t t = desk_ms();
    int64_t left = (int64_t)timer_left(t) + by * 1000;
    if (left < 1000) left = 1000;
    if (left > TIMER_MOST * 1000) left = TIMER_MOST * 1000;
    timer.left = (uint32_t)left;
    timer.end = t + left;
    if (left > timer.set * 1000) timer.set = (int)((left + 999) / 1000);
}

static void timer_event(int id)
{
    if (id >= T_MIN && id < T_QUICK) { if (!lifted(id)) timer_count(id); }
    else if (id >= T_QUICK && id < T_QUICK + 4) timer_set(quick[id - T_QUICK] * 60);
    else if (id == T_START)
    {
        const uint64_t t = desk_ms();
        if (timer.on) { timer.left = timer_left(t); timer.on = false; }
        else if (timer.left) { timer.on = timer.begun = true; timer.end = t + timer.left; }
        else toast(TX("시간을 정해 주세요", "Set a time first"));
    }
    else if (id == T_RESET || id == EV_ACTION) timer_set(timer.set);
}

static bool timer_input(const pad_t *p)
{
    if (p->down & KEY_X) { timer_event(T_START); return true; }
    if (p->down & KEY_Y) { timer_event(T_RESET); return true; }
    return held_key(p, timer_count, T_MIN, T_QUICK - 1);
}

static bool timer_tick(void)
{
    static uint32_t shown;
    const uint32_t left = timer_left(desk_ms()) / 500;
    bool dirty = left != shown;
    shown = left;
    for (int i = T_MIN; i < T_QUICK; i++) if (desk_repeat(i, &swallow)) { timer_count(i); dirty = true; }
    return dirty;
}

static void time_enter(void) { swallow = false; }
const tool_t tool_timer = {time_enter, timer_draw, timer_event, timer_input, timer_tick};

// ---------------------------------------------------------------------------
// Stopwatch

enum { W_START = 0, W_LAP };
enum { LAP_Y = 27, LAP_H = 17, LAP_ROWS = 4 };

static void watch_words(char *out, size_t size, uint32_t t)
{
    const unsigned c = t / 10;
    if (c >= 360000) snprintf(out, size, "%u:%02u:%02u.%02u", c / 360000, c / 6000 % 60, c / 100 % 60, c % 100);
    else snprintf(out, size, "%02u:%02u.%02u", c / 6000, c / 100 % 60, c % 100);
}

static void watch_draw(bool all)
{
    static char was[12], was2[12], was3[12];
    const uint32_t t = watch_now(desk_ms()), before = watch.laps ? watch.lap[watch.laps - 1] : 0;
    const unsigned c = t / 10, sec = c / 100, hour = sec / 3600;
    char text[24], line[48] = "";
    if (watch.laps) snprintf(line, sizeof(line), TX("랩 %d", "Lap %d"), watch.laps + 1);
    desk_head(TX("초시계", "Stopwatch"), line);
    if (part(0, 1)) { desk_window(16, 44, 224, 132); all = true; }
    // Minutes and seconds, then hundredths; above an hour, hours in front.
    snprintf(text, sizeof(text), "%02u:%02u", hour ? hour % 100 : sec / 60, hour ? sec / 60 % 60 : sec % 60);
    const int x = 30, end = x + seg_width(&middle, "00:00");
    seg_update(&middle, x, 62, text, T->text, was, all);
    snprintf(text, sizeof(text), "%02u", hour ? sec % 60 : c % 100);
    seg_update(&small, end + 9, 62 + middle.h - small.h, text, T->text, was2, all);
    if (part(3, watch.laps ? 1 : 2))
    {
        rect(TOP, 28, 132, 200, 1, watch.laps ? T->line : T->panel);
        rect(TOP, 28, 140, 200, 24, T->panel);
        memset(was3, 0, sizeof(was3));
        if (watch.laps) label(TOP, 34, 143, 60, TX("이번 랩", "This lap"), T->sub, LEFT);
    }
    if (watch.laps)
    {
        const unsigned l = (t - before) / 10;
        snprintf(text, sizeof(text), "%02u:%02u.%02u", l / 6000 % 100, l / 100 % 60, l % 100);
        seg_update(&tiny, 222 - seg_width(&tiny, "00:00.00"), 141, text, T->accent, was3, false);
    }

    title(TX("초시계", "Stopwatch"));
    action("");
    if (part(4, 1)) panel(BOT, 6, LAP_Y - 2, 244, LAP_ROWS * LAP_H + 4);
    if (watch.top > watch.laps - LAP_ROWS) watch.top = watch.laps - LAP_ROWS;
    if (watch.top < 0) watch.top = 0;
    // The latest lap first, the quickest and the slowest marked.
    int best = -1, worst = -1;
    uint32_t low = 0, high = 0;
    for (int i = 0; i < watch.laps && watch.laps > 2; i++)
    {
        const uint32_t v = watch.lap[i] - (i ? watch.lap[i - 1] : 0);
        if (best < 0 || v < low) { best = i; low = v; }
        if (worst < 0 || v > high) { worst = i; high = v; }
    }
    for (int r = 0; r < LAP_ROWS; r++)
    {
        const int i = watch.laps - 1 - watch.top - r, y = LAP_Y + r * LAP_H;
        if (!part(5 + r, i < 0 ? hi(9, watch.laps ? 0 : 1) : hi(hi(hi(hi(4, i), watch.lap[i]), best), worst))) continue;
        rect(BOT, 8, y, 240, LAP_H, T->panel);
        if (i < 0) continue;
        char n[8], a[24], b[24];
        snprintf(n, sizeof(n), "%d", i + 1);
        watch_words(a, sizeof(a), watch.lap[i] - (i ? watch.lap[i - 1] : 0));
        watch_words(b, sizeof(b), watch.lap[i]);
        const uint16_t ink = i == best ? desk_day_inks()[1] : i == worst ? desk_day_inks()[0] : T->text;
        label(BOT, 14, y + 3, 24, n, T->sub, LEFT);
        label(BOT, 44, y + 3, 90, a, ink, LEFT);
        label(BOT, 140, y + 3, 100, b, T->sub, RIGHT);
    }
    if (!watch.laps && part(9, 1)) label(BOT, 8, LAP_Y + 27, 240, TX("랩을 누르면 여기에 적혀요", "Laps are written here"), T->sub, CENTER);
    btn(W_START, 6, 102, 119, 38, watch.on, watch.on ? TX("멈춤", "Stop") : t ? TX("이어서", "Go on") : TX("시작", "Start"));
    btn(W_LAP, 131, 102, 119, 38, false, watch.on || !t ? TX("랩", "Lap") : TX("처음으로", "Reset"));
}

static void watch_event(int id)
{
    const uint64_t t = desk_ms();
    if (id == W_START)
    {
        if (watch.on) watch.sum = watch_now(t);
        else watch.from = t;
        watch.on = !watch.on;
    }
    else if (id == W_LAP)
    {
        if (watch.on)
        {
            if (watch.laps == LAPS) { toast(TX("랩은 50개까지예요", "50 laps at most")); return; }
            watch.lap[watch.laps++] = watch_now(t);
            watch.top = 0;
        }
        else { memset(&watch, 0, sizeof(watch)); redraw_all(); }
    }
}

static bool watch_input(const pad_t *p)
{
    static bool on;
    static int y0, top0;
    // A stopwatch acts when it is pressed, not when it is let go.
    if (p->down & KEY_X) { watch_event(W_START); return true; }
    if (p->down & KEY_Y) { watch_event(W_LAP); return true; }
    if (p->tap && p->y >= 102 && p->y < 140 && p->x >= 6 && p->x < 250)
    {
        app_tap();
        set_focus(-1);
        watch_event(p->x < 128 ? W_START : W_LAP);
        return true;
    }
    if (p->tap && p->y >= LAP_Y && p->y < LAP_Y + LAP_ROWS * LAP_H) { on = true; y0 = p->y; top0 = watch.top; return true; }
    if (!on) return false;
    if (p->touch) watch.top = top0 + (y0 - p->y) / LAP_H;
    else on = false;
    return true;
}

static bool watch_tick(void)
{
    static uint64_t shown;
    if (!watch.on || desk_ms() - shown < 33) return false;
    shown = desk_ms();
    return true;
}

const tool_t tool_watch = {time_enter, watch_draw, watch_event, watch_input, watch_tick};

// ---------------------------------------------------------------------------
// Alarm

enum { A_HOUR = 0, A_MIN = 2, A_ON = 4, A_DAY = 5, A_SOUND = 12 };

static int alarm_wait(void)         // minutes until it rings, -1 = never
{
    const uint32_t minute = clock_minutes();
    if (!wake.on || !minute) return -1;
    for (uint32_t d = 0; d < 8; d++)
    {
        const uint32_t at = (minute / 1440 + d) * 1440 + wake.hour * 60u + wake.minute;
        if (at > minute && due(at)) return (int)(at - minute);
    }
    return -1;
}

static void sound_words(char *out, size_t size)
{
    if (wake.sound == RING_SONG && *wake.title)
    {
        if (*wake.artist) snprintf(out, size, "%s · %s", wake.title, wake.artist);
        else snprintf(out, size, "%s", wake.title);
    }
    else if (wake.sound == RING_QUEUE)
    {
        if (player_queue_len()) snprintf(out, size, TX("대기열의 %d곡", "%d songs in the queue"), player_queue_len());
        else snprintf(out, size, "%s", TX("대기열이 비어 있으면 벨소리", "The bell if the queue is empty"));
    }
    else snprintf(out, size, "%s", TX("벨소리", "Bell"));
}

static void alarm_draw(bool all)
{
    static char was[12];
    static const char *const ko[] = {"일", "월", "화", "수", "목", "금", "토"}, *const en[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    char text[16], line[176];
    const int wait = alarm_wait();
    const uint16_t ink = wake.on ? T->text : blend(T->panel, T->text, 110);
    if (!clock_minutes()) snprintf(line, sizeof(line), "%s", TX("시계를 먼저 맞춰 주세요", "Set the clock first"));
    else if (nap_until) snprintf(line, sizeof(line), TX("%d분 뒤에 다시", "Again in %d min"), (int)((nap_until - desk_ms()) / 60000) + 1);
    else if (wait < 0) snprintf(line, sizeof(line), "%s", TX("꺼져 있어요", "Off"));
    else if (wait >= 1440 && wait / 60 % 24 == 0) snprintf(line, sizeof(line), wait < 2880 ? TX("%d일 뒤", "In %d day") : TX("%d일 뒤", "In %d days"), wait / 1440);
    else if (wait >= 1440) snprintf(line, sizeof(line), TX("%d일 %d시간 뒤", "In %d d %d h"), wait / 1440, wait / 60 % 24);
    else if (wait >= 60) snprintf(line, sizeof(line), TX("%d시간 %d분 뒤", "In %d h %d min"), wait / 60, wait % 60);
    else snprintf(line, sizeof(line), TX("%d분 뒤", "In %d min"), wait);
    desk_head(TX("알람", "Alarm"), line);
    if (part(0, 1)) { desk_window(16, 42, 224, 118); all = true; }
    all |= part(1, wake.on);
    snprintf(text, sizeof(text), "%2d:%02d", wake.hour, wake.minute);
    seg_update(&middle, 74, 56, text, ink, was, all);
    if (part(2, hi(wake.hour < 12, wake.on)))
    {
        rect(TOP, 28, 56, 40, 32, T->panel);
        label(TOP, 28, 58, 40, wake.hour < 12 ? TX("오전", "AM") : TX("오후", "PM"), ink, CENTER);
        sprite_draw(TOP, &desk_bell, 42, 78, wake.on ? T->accent : desk_ghost());
    }
    if (part(3, hi(wake.days, wake.on)))
        for (int i = 0; i < 7; i++)
        {
            const bool lit = wake.days >> i & 1;
            const int x = 28 + i * 29;
            rrect(TOP, x, 118, 26, 15, lit && wake.on ? T->accent : desk_ghost());
            label(TOP, x, 119, 26, language_en ? en[i] : ko[i], lit && wake.on ? T->on_accent : ink, CENTER);
        }
    sound_words(line, sizeof(line));
    if (part(4, hs(hi(1, wake.on), line)))
    {
        rect(TOP, 28, 138, 200, 15, T->panel);
        const uint16_t c = wake.on ? T->sub : ink;
        icon_draw(TOP, IC_NOTE, 30, 139, c);
        label(TOP, 44, 139, 184, line, c, LEFT);
    }
    // What can keep it silent, in one line. The volume of the console itself
    // cannot be read from here.
    if (part(5, 1)) label(TOP, 10, 168, 236, TX("켜 둔 채 기기 음량을 올려 두세요", "Keep it on, with the volume up"), heading_ink(), CENTER);

    title(TX("알람", "Alarm"));
    action("");
    minus_plus(A_HOUR, 6, 28, TX("시", "hr"));
    minus_plus(A_MIN, 134, 28, TX("분", "min"));
    for (int i = 0; i < 7; i++) btn(A_DAY + i, 6 + 35 * i, 58, 34, 24, wake.days >> i & 1, language_en ? en[i] : ko[i]);
    btn(A_SOUND, 6, 88, 78, 24, wake.sound == RING_BELL, TX("벨소리", "Bell"));
    btn(A_SOUND + 1, 89, 88, 78, 24, wake.sound == RING_QUEUE, TX("대기열", "Queue"));
    btn(A_SOUND + 2, 172, 88, 78, 24, wake.sound == RING_SONG, TX("이 노래", "This song"));
    btn(A_ON, 6, 118, 244, 26, wake.on, wake.on ? TX("알람 켜짐", "Alarm on") : TX("알람 꺼짐", "Alarm off"));
}

static void alarm_changed(void)
{
    alarm_dirty = true;
    alarm_seen = clock_minutes();       // not for the minute that is now
    nap_until = 0;
}

static void alarm_count(int id)
{
    if (id < A_MIN) wake.hour = (wake.hour + (id == A_HOUR ? 23 : 1)) % 24;
    else wake.minute = (wake.minute + (id == A_MIN ? 59 : 1)) % 60;
    wake.on = true;
    alarm_changed();
}

static void alarm_event(int id)
{
    if (id >= A_HOUR && id < A_ON) { if (!lifted(id)) alarm_count(id); return; }
    if (id == A_ON) wake.on = !wake.on;
    else if (id >= A_DAY && id < A_DAY + 7) wake.days ^= 1 << (id - A_DAY);
    else if (id == A_SOUND || id == A_SOUND + 1) wake.sound = id - A_SOUND;
    else if (id == A_SOUND + 2)
    {
        static note_t n;
        note_begin(&n, NOTE_OTHER);
        if (*n.song)
        {
            strcpy(wake.song, n.song);
            strcpy(wake.title, n.title);
            strcpy(wake.artist, n.artist);
            wake.seconds = n.len;
        }
        else if (!*wake.song) { toast(TX("먼저 노래를 틀어 주세요", "Play a song first")); return; }
        wake.sound = RING_SONG;
    }
    else return;
    alarm_changed();
}

static bool alarm_input(const pad_t *p)
{
    if (p->down & KEY_X) { alarm_event(A_ON); return true; }
    return held_key(p, alarm_count, A_HOUR, A_ON - 1);
}

static bool alarm_tick(void)
{
    static uint32_t minute;
    bool dirty = clock_minutes() != minute;
    minute = clock_minutes();
    for (int i = A_HOUR; i < A_ON; i++) if (desk_repeat(i, &swallow)) { alarm_count(i); dirty = true; }
    return dirty;
}

static void alarm_enter(void) { swallow = false; alarm_load(); }
const tool_t tool_alarm = {alarm_enter, alarm_draw, alarm_event, alarm_input, alarm_tick};
