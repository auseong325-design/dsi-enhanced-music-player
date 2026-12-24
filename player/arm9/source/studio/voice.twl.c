// The voice page: a pocket recorder. A recording is written while it is
// made; ends can be cut and voices changed afterwards, into a new file.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <nds.h>
#include "shell.h"
#include "cards.h"
#include "voice.h"
#include "../player.h"

enum { READY, RECORDING, PLAYING, COPYING };
enum { REC = 1, PLAY, FIRST, LAST, EFFECT = 10, QUALITY = 20 };
enum { WX = 8, WY = 30, WW = 240, WH = 56 };        // the wave picture
enum { HOLD = 4096, TAIL = 3200, HEAD = 4800 };     // 0.2 s at the end, 0.3 s at the start: the click of the button
enum { SHORT = VOICE_RATE / 2 };

typedef struct {
    int state, fx, hold_n, level, meter, grab, drag;
    bool loaded, hushed, dead_mic;
    char file[NOTE_PATH], path[512];
    note_t note;
    rec_t rec;
    wavin_t tape;
    reel_t reel;
    conv_t conv;
    hum_t hum;
    peaks_t peaks;
    uint32_t skip, first, last, at, scan, scan_per, synced_ms, limit, free_kb, shown;
    int16_t hold[HOLD], work[512];
    uint8_t wave[WW];
    int wave_top;
} deck_t;
static deck_t *d;

static uint32_t rate(void) { return d->tape.w.rate ? d->tape.w.rate : VOICE_RATE; }
static uint32_t to_ms(uint32_t frames, uint32_t hz) { return (uint64_t)frames * 1000 / hz; }
static bool changed_any(void) { return d->loaded && (d->fx || d->first || d->last < d->tape.w.frames); }

// ---- The music is silent while this page makes or takes sound.
static void hush(void) { if (player_playing()) { player_toggle_pause(); d->hushed = true; } }
static void unhush(void)
{
    if (d->hushed && !player_playing()) player_toggle_pause();
    d->hushed = false;
}

static void unload(void)
{
    if (d->loaded) wavin_close(&d->tape);
    d->loaded = false;
    d->first = d->last = d->at = 0;
    d->fx = FX_PLAIN;
    d->grab = 0;
    peaks_open(&d->peaks, VOICE_RATE / 100);
}

static bool load(const char *file)
{
    unload();
    clip_text(d->file, sizeof(d->file), file);
    full_path(file, d->path, sizeof(d->path));
    if (!wavin_open(&d->tape, d->path)) { d->file[0] = 0; return false; }
    d->loaded = true;
    d->last = d->tape.w.frames;
    d->scan = 0;
    d->scan_per = (d->tape.w.frames + PEAKS - 1) / PEAKS;
    peaks_open(&d->peaks, d->scan_per);
    if (!notes_info(file, &d->note)) { memset(&d->note, 0, sizeof(d->note)); d->note.kind = NOTE_VOICE; }
    return true;
}

// The loudest samples of an opened file, some columns a frame. Of a long
// one, each column looks at its first quarter of a second.
static bool scan_step(void)
{
    if (!d->loaded || d->peaks.count >= PEAKS || d->state != READY) return false;
    const uint32_t begin = cpuGetTiming();
    int16_t *s = d->work;
    while (d->scan < d->tape.w.frames && d->peaks.count < PEAKS && cpuGetTiming() - begin < BUS_CLOCK / 160)
    {
        uint32_t left = d->tape.w.frames - d->scan;
        if (left > d->scan_per) left = d->scan_per;
        if (left > 4040) left = 4040;
        int top = 0;
        for (uint32_t i = 0; i < left; )
        {
            const int n = wavin_read(&d->tape, d->scan + i, s, left - i > 512 ? 512 : left - i);
            if (!n) break;
            for (int k = 0; k < n; k++) { const int v = s[k] < 0 ? -(s[k] + 1) : s[k]; if (v > top) top = v; }
            i += n;
        }
        d->peaks.top[d->peaks.count++] = top >> 8;
        d->scan += d->scan_per;
    }
    if (d->scan >= d->tape.w.frames) d->scan_per = 0;
    return true;
}

// ---- Recording

static void look_for_room(void)
{
    struct statvfs v;
    d->free_kb = statvfs(card(), &v) ? 0 : (uint64_t)v.f_bavail * v.f_frsize >> 10;
}

static uint32_t seconds_left(void)
{
    // A megabyte stays for everything else.
    const uint32_t kb = d->free_kb > 1024 ? d->free_kb - 1024 : 0;
    return kb > 1u << 21 ? (1u << 21) / (sp.voice ? 32 : 8) : kb * 1000 / (sp.voice ? 31250 : 7920);
}

static void begin(void)
{
    if (d->dead_mic) { toast(TX("마이크를 쓸 수 없어요", "No microphone here")); return; }
    look_for_room();
    if (seconds_left() < 5) { errno = ENOSPC; save_failed_notice(); return; }
    unload();
    d->file[0] = 0;
    note_begin(&d->note, NOTE_VOICE);
    if (!notes_name_new(d->note.date, "wav", d->note.file)) { save_failed_notice(); return; }
    full_path(d->note.file, d->path, sizeof(d->path));
    if (!rec_open(&d->rec, d->path, sp.voice)) { save_failed_notice(); return; }
    d->limit = seconds_left() * VOICE_RATE;
    hush();
    if (!mic_start(MIC_GAIN_VOICE))
    {
        rec_close(&d->rec);
        unlink(d->path);
        toast(TX("메모리가 모자라요", "Not enough memory"));
        unhush();
        return;
    }
    // Listed from now on, so that a power cut cannot lose it.
    notes_put(&d->note);
    strcpy(d->file, d->note.file);
    conv_open(&d->conv, VOICE_OUT_Q8, VOICE_RATE * 256);
    d->hum = (hum_t){0};
    d->hold_n = d->level = d->meter = 0;
    d->skip = HEAD;
    d->synced_ms = ms();
    d->state = RECORDING;
    set_focus(REC);
    redraw_all();
}

// Takes what the microphone has. False if the card gave up.
static bool take(void)
{
    int16_t *raw = d->work, out[128];
    int n;
    d->level = 0;
    while ((n = mic_read(raw, CONV_CHUNK)) > 0)
    {
        conv_put(&d->conv, raw, n);
        while ((n = conv_get(&d->conv, out, 128)) > 0)
        {
            hum_run(&d->hum, out, n);
            if (d->skip) { d->skip = d->skip > (uint32_t)n ? d->skip - n : 0; continue; }
            for (int i = 0; i < n; i++) { const int v = abs(out[i]); if (v > d->level) d->level = v; }
            // The last moment waits: it holds the click of the stop button.
            memcpy(d->hold + d->hold_n, out, n * 2);
            d->hold_n += n;
            const int go = d->hold_n - TAIL;
            if (go < 512) continue;
            peaks_run(&d->peaks, d->hold, go);
            if (!rec_put(&d->rec, d->hold, go)) return false;
            memmove(d->hold, d->hold + go, TAIL * 2);
            d->hold_n = TAIL;
        }
    }
    if (ms() - d->synced_ms > 5000)
    {
        d->synced_ms = ms();
        return rec_sync(&d->rec);
    }
    return true;
}

static bool finish(void)
{
    if (d->state != RECORDING) return true;
    const unsigned lost = mic_lost();
    mic_stop();
    d->state = READY;
    const uint32_t frames = d->rec.frames;
    bool ok = rec_close(&d->rec);
    const bool kept = d->rec.frames >= SHORT;
    if (!ok) save_failed_notice();
    else if (lost) toast(TX("잠깐 끊긴 데가 있어요", "There is a small gap"));
    if (!kept)
    {
        unlink(d->path);
        notes_forget(d->file);
        d->file[0] = 0;
        unload();
        if (ok && frames < SHORT && !d->dead_mic) toast(TX("너무 짧아서 지웠어요", "Too short, not kept"));
    }
    else
    {
        // The picture is there already.
        static peaks_t p;
        static char file[NOTE_PATH];
        p = d->peaks;
        strcpy(file, d->file);
        if (load(file)) { d->peaks = p; d->scan_per = 0; d->scan = d->tape.w.frames; }
    }
    look_for_room();
    redraw_all();
    return ok;
}

// ---- Playing and copying

static void silence(void)
{
    if (d->state != PLAYING) return;
    speaker_stop();
    d->state = READY;
}

static int lift(void) { return voice_gain(peaks_all(&d->peaks) * 256 + 128); }

static void play(void)
{
    if (!d->loaded || d->state != READY) return;
    if (!speaker_open()) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    if (d->at < d->first || d->at + rate() / 10 >= d->last) d->at = d->first;
    // From the cursor on.
    reel_open(&d->reel, &d->tape, d->first, d->last, d->fx == FX_BACK ? 0 : d->at - d->first, d->fx, lift(), VOICE_OUT_Q8);
    d->shown = d->reel.done;
    hush();
    d->state = PLAYING;
}

static bool feed(void)
{
    int room = speaker_room();
    for (int n; room >= 512; room -= n)
    {
        n = reel_pull(&d->reel, d->work, 512);
        if (!n) break;
        speaker_write(d->work, n, now()->vol_db);
        if (n < 512) break;
    }
    const uint32_t heard = speaker_played();
    const uint32_t part = d->shown + (uint32_t)(((uint64_t)heard * (rate() * effect_speed(d->fx)) << 0) / VOICE_OUT_Q8);
    const uint32_t len = d->last - d->first, in = part < len ? part : len;
    d->at = d->fx == FX_BACK ? d->last - in : d->first + in;
    // The meter shows what is heard now, from the picture.
    const int col = d->peaks.count ? (uint64_t)d->at * d->peaks.count / d->tape.w.frames : 0;
    d->level = d->peaks.count ? d->peaks.top[col < d->peaks.count ? col : d->peaks.count - 1] * lift() : 0;
    return !(d->reel.ended && heard >= speaker_written());
}

// Without an effect the blocks move over as they are, cut at whole ones.
static bool whole_blocks(void)
{
    const wav_t *w = &d->tape.w;
    return !d->fx && !w->pcm && w->block == IMA_BLOCK && w->rate == VOICE_RATE;
}

static note_t copy_note;
static char copy_path[512];
static void copy_begin(void)
{
    silence();
    copy_note = d->note;
    copy_note.kind = NOTE_VOICE;
    copy_note.date = clock_minutes();
    if (!notes_name_new(copy_note.date, "wav", copy_note.file)) { save_failed_notice(); return; }
    full_path(copy_note.file, copy_path, sizeof(copy_path));
    if (!rec_open(&d->rec, copy_path, d->tape.w.pcm)) { save_failed_notice(); return; }
    if (whole_blocks()) d->shown = d->first / IMA_FRAMES;
    else reel_open(&d->reel, &d->tape, d->first, d->last, 0, d->fx, d->fx ? lift() : 256, VOICE_RATE * 256);
    d->state = COPYING;
    redraw_all();
}

static bool copy_step(bool *more)
{
    const uint32_t begin = cpuGetTiming();
    *more = true;
    while (cpuGetTiming() - begin < BUS_CLOCK / 70)
    {
        if (whole_blocks())
        {
            uint32_t end = (d->last + IMA_FRAMES / 2) / IMA_FRAMES;
            const uint32_t all = d->tape.w.bytes / IMA_BLOCK;
            if (end > all || d->last == d->tape.w.frames) end = all;
            const uint8_t *p = d->shown < end ? wavin_raw(&d->tape, d->shown * IMA_BLOCK, IMA_BLOCK) : NULL;
            if (!p) { *more = false; return d->shown >= end; }
            if (!rec_blocks(&d->rec, p, 1)) return false;
            d->shown++;
            continue;
        }
        const int n = reel_pull(&d->reel, d->work, 512);
        if (!n) { *more = false; return true; }
        if (!rec_put(&d->rec, d->work, n)) return false;
    }
    return true;
}

static void copy_drop(void)
{
    const int why = errno;
    if (d->state != COPYING) return;
    rec_close(&d->rec);
    unlink(copy_path);
    d->state = READY;
    errno = why;
    redraw_all();
}

static void copy_tick(void)
{
    bool more;
    if (!copy_step(&more)) { copy_drop(); save_failed_notice(); return; }
    if (more) return;
    if (!rec_close(&d->rec)) { copy_drop(); save_failed_notice(); return; }
    d->state = READY;
    if (!notes_put(&copy_note)) save_failed_notice();
    else toast(TX("새 녹음으로 저장했어요", "Saved as a new one"));
    load(copy_note.file);
    look_for_room();
    redraw_all();
}

// ---- The page

static void page_close(void)
{
    if (!d) return;
    if (d->state == RECORDING) finish();
    copy_drop();
    silence();
    speaker_close();
    unload();
    unhush();
    free(d);
    d = NULL;
}

static bool page_open(const char *arg)
{
    page_close();
    d = big_alloc(sizeof(*d));
    if (!d) return false;
    memset(d, 0, sizeof(*d));
    d->rec.fd = d->tape.fd = -1;
    unload();
    d->free_kb = UINT32_MAX;
    const char *below = arg ? drawer_file(arg) : NULL;
    if (below && !load(below)) toast(TX("이 녹음은 열 수 없어요", "This recording cannot be opened"));
    set_focus(d->loaded ? PLAY : REC);
    return true;
}

static bool leave(void)
{
    // A recording ends with the page and is kept.
    if (d->state == RECORDING) return finish();
    copy_drop();
    silence();
    return true;
}

static bool tick(void)
{
    if (d->state == RECORDING || d->state == PLAYING)
    {
        if (player_playing())
        {
            // The music was started again: it goes first.
            d->hushed = false;
            if (d->state == RECORDING) finish(); else silence();
            return true;
        }
    }
    if (d->state == RECORDING)
    {
        const bool ok = take();
        if (mic_dead())
        {
            d->dead_mic = true;
            finish();
            toast(TX("마이크를 쓸 수 없어요", "No microphone here"));
            return true;
        }
        if (!ok || d->rec.frames >= d->limit)
        {
            if (finish()) toast(TX("카드가 가득 차서 멈췄어요", "Stopped, the card is full"));
            return true;
        }
    }
    else if (d->state == PLAYING)
    {
        if (!feed()) { silence(); d->at = d->first; return true; }
    }
    else if (d->state == COPYING) { copy_tick(); return true; }
    else
    {
        d->level = 0;
        if (d->free_kb == UINT32_MAX && player_ready()) { look_for_room(); return true; }
        if (d->scan_per && player_ready()) return scan_step();
    }
    // The needle falls slower than it rises.
    static uint32_t last;
    const int full = d->level > 32767 ? 32767 : d->level;
    int target = 0;
    for (int v = full >> 6; v; v >>= 1) target += 100;      // 6 dB a step, 9 steps
    if (full > 63) { const int e = 31 - __builtin_clz(full); target = (e - 6) * 100 + (int)(((uint32_t)full << 7 >> e) - 128) * 100 / 128 + 100; }
    if (target >= d->meter) d->meter = target;
    else { d->meter -= 45; if (d->meter < target) d->meter = target; }
    if (ms() - last < 33 || (d->state == READY && !d->meter)) return false;
    last = ms();
    return true;
}

static uint32_t length_now(void) { return d->state == RECORDING ? to_ms(d->rec.frames + d->hold_n, VOICE_RATE) : 0; }

// ---- Upper screen: the recorder

enum { BODY_X = 22, BODY_Y = 50, BODY_W = 212, BODY_H = 100 };
static uint16_t tint(int r, int g, int b) { return RGB(r, g, b); }

static void reel_draw(int cx, int cy, int r, int turn)
{
    const uint16_t ink = tint(30, 30, 40), brown = tint(92, 62, 48), white = tint(236, 234, 226);
    for (int y = -r; y <= r; y++)
    {
        int w = 0;
        while (w * w + y * y <= r * r + r) w++;
        rect(TOP, cx - w + 1, cy + y, 2 * w - 1, 1, brown);
    }
    static const int8_t round[7] = {4, 6, 7, 7, 7, 6, 4};
    for (int y = 0; y < 7; y++) rect(TOP, cx - round[y] / 2 - (round[y] > 6), cy - 3 + y, round[y] + (round[y] > 6), 1, white);
    // Three teeth, at one of four angles.
    static const int8_t teeth[4][3][2] = {{{0, -2}, {-2, 1}, {2, 1}}, {{1, -2}, {-2, 0}, {1, 2}}, {{0, 2}, {-2, -1}, {2, -1}},
                                          {{-1, -2}, {2, 0}, {-1, 2}}};
    for (int i = 0; i < 3; i++) rect(TOP, cx + teeth[turn & 3][i][0], cy + teeth[turn & 3][i][1], 1, 1, ink);
    rect(TOP, cx, cy, 1, 1, ink);
}

static void digits(int x, int y, uint32_t s)
{
    // Counter wheels, minutes and seconds.
    char t[8];
    if (s > 5999) s = 5999;
    snprintf(t, sizeof(t), "%02u%02u", (unsigned)(s / 60), (unsigned)(s % 60));
    for (int i = 0; i < 4; i++)
    {
        const int cx = x + i * 11 + (i > 1) * 5;
        rect(TOP, cx, y, 10, 15, tint(30, 30, 40));
        rect(TOP, cx, y + 7, 10, 1, tint(62, 62, 74));
        const char one[2] = {t[i], 0};
        label(TOP, cx, y + 2, 10, one, tint(250, 250, 244), CENTER);
    }
    rect(TOP, x + 23, y + 4, 2, 2, tint(30, 30, 40));
    rect(TOP, x + 23, y + 9, 2, 2, tint(30, 30, 40));
}

static void body(void)
{
    const uint16_t ink = tint(30, 30, 40), metal = tint(196, 200, 208), light = tint(226, 229, 234), dark = tint(150, 155, 166);
    const int x = BODY_X, y = BODY_Y;
    rrect(TOP, x, y, BODY_W, BODY_H, ink);
    rrect(TOP, x + 1, y + 1, BODY_W - 2, BODY_H - 2, metal);
    rect(TOP, x + 3, y + 2, BODY_W - 6, 1, light);
    rect(TOP, x + 3, y + BODY_H - 4, BODY_W - 6, 2, dark);
    // The microphone holes.
    for (int j = 0; j < 7; j++)
        for (int i = 0; i < 6; i++) rect(TOP, x + 12 + i * 5 + (j & 1) * 2, y + 12 + j * 5, 2, 2, tint(62, 64, 76));
    label(TOP, x + 8, y + 50, 40, "MIC", tint(62, 64, 76), CENTER);
    // The window with its small cassette.
    rrect(TOP, x + 54, y + 10, 98, 54, ink);
    rect(TOP, x + 56, y + 12, 94, 50, tint(58, 60, 72));
    rrect(TOP, x + 60, y + 16, 86, 42, tint(236, 226, 200));
    rect(TOP, x + 62, y + 18, 82, 8, T->accent);
    rect(TOP, x + 66, y + 21, 48, 1, tint(255, 255, 255));
    rect(TOP, x + 118, y + 21, 14, 1, tint(255, 255, 255));
    // The keys below: record, play, stop.
    rect(TOP, x + 159, y + 10, 45, 15, ink);
    label(TOP, x + 158, y + 30, 47, "LEVEL", tint(62, 64, 76), CENTER);
}

static void key_cap(int i, bool down, int sign)
{
    const int x = BODY_X + 54 + i * 34, y = BODY_Y + 71;
    const uint16_t ink = tint(30, 30, 40), face = down ? tint(150, 155, 166) : tint(236, 238, 242);
    rect(TOP, x, y, 32, 24, tint(196, 200, 208));
    rrect(TOP, x, y + down * 3, 30, 20 - down * 3 + 1, ink);
    rect(TOP, x + 1, y + 1 + down * 3, 28, 17 - down * 2, face);
    if (!down) rect(TOP, x + 1, y + 17, 28, 2, tint(150, 155, 166));
    const int cx = x + 15, cy = y + 9 + down * 2;
    if (sign == 0) { rect(TOP, cx - 3, cy - 2, 7, 5, tint(220, 52, 60)); rect(TOP, cx - 2, cy - 3, 5, 7, tint(220, 52, 60)); }
    if (sign == 1) for (int k = 0; k < 6; k++) rect(TOP, cx - 2 + k, cy - 5 + k, 1, 11 - 2 * k, ink);
    if (sign == 2) rect(TOP, cx - 3, cy - 3, 7, 7, ink);
}

static void meter_draw(int v)
{
    // Ten lamps: seven green, two yellow, one red.
    for (int i = 0; i < 10; i++)
    {
        const bool on = v > i * 90 + 20;
        const uint16_t c = i > 8 ? tint(230, 60, 60) : i > 6 ? tint(250, 210, 70) : tint(110, 210, 110);
        rect(TOP, BODY_X + 162 + i * 4, BODY_Y + 13, 3, 9, on ? c : blend(tint(30, 30, 40), c, 60));
    }
}

static void upper(bool all)
{
    const bool busy = d->state == RECORDING || d->state == PLAYING;
    char left[64];
    if (d->note.date && *d->file)
    {
        date_text(d->note.date, false, left, sizeof(left));
        const size_t n = strlen(left);
        int y, mo, day, h, mi;
        notes_date(d->note.date, &y, &mo, &day, &h, &mi);
        snprintf(left + n, sizeof(left) - n, " %02d:%02d", h, mi);
    }
    else snprintf(left, sizeof(left), "%s", TX("새 녹음", "New recording"));
    heading(left, d->state == RECORDING ? TX("녹음 중", "Recording") : d->state == COPYING ? TX("저장하는 중", "Saving") : "");
    if (all) { panel(TOP, 8, 40, 240, 146); body(); }
    const uint32_t len = d->loaded ? d->tape.w.frames : 0;
    const uint32_t now_ms = d->state == RECORDING ? length_now() : len ? to_ms(d->at, rate()) : 0;
    if (part(1, now_ms / 1000) || all) digits(BODY_X + 157, BODY_Y + 46, now_ms / 1000);
    const int turn = busy ? now_ms / 140 : 0;
    if (part(2, turn & 3) || all) { reel_draw(BODY_X + 84, BODY_Y + 41, 11, turn); reel_draw(BODY_X + 122, BODY_Y + 41, 11, turn + 1); }
    if (part(3, d->meter / 30) || all) meter_draw(d->meter);
    if (part(4, d->state) || all)
    {
        key_cap(0, d->state == RECORDING, 0);
        key_cap(1, d->state == PLAYING, 1);
        key_cap(2, false, 2);
        const bool on = d->state == RECORDING;
        rrect(TOP, BODY_X + 16, BODY_Y + 73, 9, 9, tint(30, 30, 40));
        rect(TOP, BODY_X + 18, BODY_Y + 75, 5, 5, on ? tint(255, 70, 60) : tint(110, 40, 44));
        if (on) rect(TOP, BODY_X + 18, BODY_Y + 75, 2, 2, tint(255, 200, 190));
        label(TOP, BODY_X + 28, BODY_Y + 72, 24, "REC", tint(62, 64, 76), LEFT);
    }
    // The song it remembers.
    char song[176] = "";
    if (*d->note.title && *d->file)
        snprintf(song, sizeof(song), "♪ %s%s%s", d->note.title, *d->note.artist ? " · " : "", d->note.artist);
    if (part(5, hs(3, song)) || all)
    {
        rect(TOP, 12, 158, 232, 20, T->panel);
        label(TOP, 16, 162, 224, song, T->sub, CENTER);
    }
}

// ---- Lower screen

static void columns(void)
{
    const peaks_t *p = &d->peaks;
    memset(d->wave, 0, sizeof(d->wave));
    d->wave_top = peaks_all(p);
    if (d->state == RECORDING)
    {
        // The last seconds run in from the right until all of it fits.
        for (int x = 0; x < WW; x++)
        {
            const int i = p->count - WW + x;
            if (i >= 0) d->wave[x] = p->top[i];
        }
        return;
    }
    const uint32_t per = p->per ? p->per : 1, total = d->loaded ? (d->tape.w.frames + per - 1) / per : 0;
    if (!total) return;
    for (int x = 0; x < WW; x++)
    {
        uint32_t a = x * total / WW, b = (x + 1) * total / WW;
        if (b == a) b = a + 1;
        for (; a < b && a < (uint32_t)p->count; a++) if (p->top[a] > d->wave[x]) d->wave[x] = p->top[a];
    }
}

static int x_of(uint32_t frame) { return d->loaded ? (int)((uint64_t)frame * WW / d->tape.w.frames) : 0; }

static void handle(int x, bool last, bool on)
{
    // A bookmark in the line of its edge, inside the picture.
    const uint16_t c = on ? T->accent_dark : T->accent;
    const int e = WX + (x >= WW ? WW - 1 : x);
    rect(BOT, e, WY, 1, WH, c);
    for (int i = 0; i < 9; i++)
    {
        const int w = 9 - i, y[2] = {WY + i, WY + WH - 1 - i};
        for (int k = 0; k < 2; k++)
        {
            rect(BOT, last ? e - w : e + w, y[k], 1, 1, T->panel);
            rect(BOT, last ? e - w + 1 : e, y[k], w, 1, c);
        }
    }
}

static void wave_draw(bool all)
{
    const int a = x_of(d->first), b = x_of(d->last), at = d->state == PLAYING || d->at > d->first ? x_of(d->at) : -1;
    const bool cut = d->loaded && d->state != COPYING;
    uint32_t key = hi(hi(hi(hi(hi(7, d->state), a), b), at), d->peaks.count);
    key = hi(hi(hi(key, d->peaks.per), focus() == FIRST || focus() == LAST ? focus() : 0), d->grab);
    if (!part(6, key) && !all) return;
    columns();
    if (all)
    {
        rrect(BOT, WX - 2, WY - 2, WW + 4, WH + 4, blend(T->line, T->text, 60));
    }
    rect(BOT, WX, WY, WW, WH, T->panel);
    const uint16_t in = T->accent, out = blend(T->panel, T->text, 60), mid = blend(T->panel, T->text, 40);
    const int m = WY + WH / 2;
    rect(BOT, WX, m, WW, 1, mid);
    const int top = d->wave_top < 24 ? 24 : d->wave_top;
    for (int x = 0; x < WW; x++)
    {
        const int h = d->wave[x] * (WH / 2 - 3) / top;
        const bool inside = !cut || (x >= a && x < b);
        if (d->wave[x]) rect(BOT, WX + x, m - h, 1, 2 * h + 1, inside ? in : out);
    }
    if (cut)
    {
        handle(a, false, d->grab == FIRST || focus() == FIRST);
        handle(b, true, d->grab == LAST || focus() == LAST);
        if (at >= 0) rect(BOT, WX + (at < WW ? at : WW - 1), WY + 1, 1, WH - 2, T->text);
    }
}

static void clock_text(char *out, size_t n, uint32_t t)
{
    if (t >= 3600000) snprintf(out, n, "%u:%02u:%02u", (unsigned)(t / 3600000), (unsigned)(t / 60000 % 60), (unsigned)(t / 1000 % 60));
    else snprintf(out, n, "%u:%02u.%u", (unsigned)(t / 60000), (unsigned)(t / 1000 % 60), (unsigned)(t / 100 % 10));
}

static void times(bool all)
{
    char a[24] = "", b[24] = "", c[24] = "";
    if (d->state == RECORDING) clock_text(c, sizeof(c), length_now());
    else if (d->loaded)
    {
        clock_text(a, sizeof(a), to_ms(d->first, rate()));
        clock_text(b, sizeof(b), to_ms(d->last, rate()));
        const uint32_t len = to_ms(d->last - d->first, rate());
        clock_text(c, sizeof(c), d->state == PLAYING ? to_ms(d->at > d->first ? d->at - d->first : 0, rate()) :
                   (uint32_t)((uint64_t)len * 256 / effect_speed(d->fx)));
    }
    if (!part(7, hs(hs(hs(5, a), b), c)) && !all) return;
    fill(BOT, 4, 91, 248, 14, T->bg);
    label(BOT, 8, 92, 70, a, T->sub, LEFT);
    label(BOT, 88, 92, 80, c, T->text, CENTER);
    label(BOT, 178, 92, 70, b, T->sub, RIGHT);
}

static void left_text(char *out, size_t n)
{
    const uint32_t s = seconds_left();
    if (d->free_kb == UINT32_MAX) *out = 0;
    else if (s >= 3600 * 24) snprintf(out, n, "%s", TX("하루 넘게 녹음 가능", "Room for a day and more"));
    else if (s >= 3600) snprintf(out, n, TX("%u시간 %u분 녹음 가능", "Room for %u h %u min"), (unsigned)(s / 3600), (unsigned)(s / 60 % 60));
    else snprintf(out, n, TX("%u분 녹음 가능", "Room for %u min"), (unsigned)(s / 60));
}

static void draw(bool all)
{
    static const char *const fx_ko[VOICE_FX] = {"그대로", "빠르게", "느리게", "거꾸로", "로봇"};
    static const char *const fx_en[VOICE_FX] = {"Plain", "Fast", "Slow", "Back", "Robot"};
    upper(all);
    action((d->state == READY || d->state == PLAYING) && changed_any() ? TX("저장 Y", "Save Y") : "");
    wave_draw(all);
    times(all);
    const bool rec = d->state == RECORDING, idle = d->state == READY || d->state == PLAYING;
    if (part(8, d->state == RECORDING || d->state == COPYING) && !all) fill(BOT, 0, 106, 256, 86, T->bg);
    if (d->state == COPYING)
    {
        const uint32_t total = whole_blocks() ? (d->last - d->first) / IMA_FRAMES + 1 : d->last - d->first;
        const uint32_t done = whole_blocks() ? d->shown - d->first / IMA_FRAMES : d->reel.done;
        const int w = (uint64_t)done * 200 / total;
        rect(BOT, 28, 128, 200, 9, blend(T->line, T->text, 60));
        rect(BOT, 29, 129, 198, 7, T->panel);
        rect(BOT, 29, 129, w > 198 ? 198 : w, 7, T->accent);
        return;
    }
    if (rec)
    {
        btn(REC, 48, 116, 160, 40, focus() != REC, TX("멈춤", "Stop"));
        return;
    }
    // The grips can be reached with the D-pad too.
    if (d->loaded)
    {
        zone(FIRST, WX, WY, 1, WH);
        zone(LAST, WX + WW - 1, WY, 1, WH);
    }
    const int w = d->loaded ? 118 : 240;
    btn(REC, 8, 108, w, 32, false, TX("녹음", "Record"));
    const int cx = 8 + (w - utext_width(TX("녹음", "Record"))) / 2 - 10;
    // On a button that is red itself the dot takes the colour of the text.
    const uint16_t face = utext_fb(BOT)[123 * 256 + cx - 8];
    const uint16_t red = (face & 31) > 16 && (face >> 5 & 31) < 14 ? T->btn_on_text : tint(222, 50, 58);
    for (int i = 0; i < 9; i++)
    {
        static const uint8_t cut[9] = {3, 1, 1, 0, 0, 0, 1, 1, 3};
        rect(BOT, cx - 4 + cut[i], 119 + i, 9 - 2 * cut[i], 1, red);
    }
    if (d->loaded)
        btn(PLAY, 130, 108, 118, 32, false, d->state == PLAYING ? TX("멈춤", "Stop") : TX("듣기", "Play"));
    if (d->loaded)
        for (int i = 0; i < VOICE_FX; i++)
            btn(EFFECT + i, 8 + i * 48 + (i > 2), 146, i == 2 ? 47 : 46, 20, d->fx == i, language_en ? fx_en[i] : fx_ko[i]);
    if (idle)
    {
        btn(QUALITY, 8, 172, 84, 17, false, sp.voice ? TX("음질 높음", "High quality") : TX("음질 보통", "Normal quality"));
        char t[48];
        left_text(t, sizeof(t));
        if (part(9, hs(1, t)) || all)
        {
            fill(BOT, 96, 172, 156, 17, T->bg);
            label(BOT, 98, 174, 150, t, T->sub, RIGHT);
        }
    }
}

static void set_effect(int fx)
{
    const bool on = d->state == PLAYING;
    silence();
    d->fx = fx;
    d->at = d->first;
    if (on || fx) play();
}

static void event(int id)
{
    if (id == EV_MENU) id = REC;
    if (id == REC)
    {
        if (d->state == RECORDING) { finish(); set_focus(PLAY); }
        else if (d->state != COPYING) { silence(); begin(); }
    }
    else if (id == PLAY)
    {
        if (d->state == PLAYING) silence(); else play();
    }
    else if (id >= EFFECT && id < EFFECT + VOICE_FX) set_effect(id - EFFECT);
    else if (id == FIRST || id == LAST) d->grab = d->grab == id ? 0 : id;
    else if (id == QUALITY) { sp.voice = !sp.voice; prefs_changed(); }
    else if (id == EV_ACTION && (d->state == READY || d->state == PLAYING) && changed_any()) copy_begin();
}

static void move_edge(int which, int64_t frame)
{
    // At least half a second stays.
    const int64_t least = rate() / 2, all = d->tape.w.frames;
    if (which == FIRST)
    {
        if (frame > (int64_t)d->last - least) frame = (int64_t)d->last - least;
        d->first = frame < 0 ? 0 : frame;
    }
    else
    {
        if (frame < (int64_t)d->first + least) frame = (int64_t)d->first + least;
        d->last = frame > all ? all : frame;
    }
    d->at = d->first;
}

static bool input(const pad_t *p)
{
    if (d->state == COPYING) return (p->down & KEY_B) == 0 && !p->tap && !p->lift;
    if ((p->down & KEY_X) && (d->loaded || d->state == PLAYING)) { event(PLAY); return true; }
    if (!d->loaded || d->state == RECORDING) return false;
    if (p->down & KEY_Y) { event(EV_ACTION); return true; }
    if (d->grab)
    {
        if (p->down & (KEY_A | KEY_B)) { d->grab = 0; return true; }
        const int step = p->rep & KEY_RIGHT ? 1 : p->rep & KEY_LEFT ? -1 : p->rep & KEY_UP ? 10 : p->rep & KEY_DOWN ? -10 : 0;
        if (step)
        {
            silence();
            move_edge(d->grab, (int64_t)(d->grab == FIRST ? d->first : d->last) + step * (int)(rate() / 10));
            return true;
        }
        if (p->tap) d->grab = 0;
    }
    if (p->tap && p->y >= WY - 4 && p->y < WY + WH + 4)
    {
        const int x = p->x - WX, a = x_of(d->first), b = x_of(d->last);
        const int near_a = abs(x - a), near_b = abs(x - b);
        // A grip, or the place to listen from.
        d->drag = near_a < 12 && near_a <= near_b ? FIRST : near_b < 12 ? LAST : -1;
        if (d->drag > 0) silence();
    }
    if (d->drag)
    {
        const int64_t f = (int64_t)(p->x - WX) * d->tape.w.frames / WW;
        if (d->drag > 0 && !p->tap) move_edge(d->drag, f);
        if (d->drag < 0 && d->fx != FX_BACK && f >= d->first && f < d->last && (p->tap || p->touch))
        {
            const bool on = d->state == PLAYING;
            if (on && p->tap) silence();
            if (d->state == READY) d->at = f;
            if (on && p->tap) play();
        }
        if (!p->touch) d->drag = 0;
        return true;
    }
    return false;
}

const page_t page_voice = {.ko = "녹음", .en = "Voice", .action_ko = "", .action_en = "", .open = page_open, .leave = leave,
                           .close = page_close, .draw = draw, .event = event, .input = input, .tick = tick};
