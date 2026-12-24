// The camera for every page (snap.h): one picture at a time, with a page of
// its own that stands in for the one that asked, or without any page.
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "snap.h"
#include "files.h"
#include "icons.h"
#include "photo_page.h"
#include "voice.h"
#include "../app.h"
#include "../pc_sound.h"
#include "../storage.h"

// ---------------------------------------------------------------------------
// Sounds, the timer's number, sleep, saving

enum { CLICK = 5760, BEEP = 2400 };     // samples of 47605 a second
static int16_t *sound;                  // the shutter, then the beep of the timer
static uint16_t *digit;
static int digit_w, digit_h, digit_mid, digit_of = -1;
static bool asleep;

// Two clicks of a leaf shutter: noise on a small body that rings. Made here,
// so it has its own loudness whatever the music does.
static void make_sounds(int16_t *o)
{
    static const struct { int at, n, a1, a2, k; } part[2] = {{0, 260, 30671, 15896, 3}, {2700, 420, 31742, 15993, 2}};
    uint32_t rnd = 0x1234567;
    int peak = 1;
    int32_t *y = calloc(CLICK, 4);
    if (!y) { memset(o, 0, (CLICK + BEEP) * 2); return; }
    for (int p = 0; p < 2; p++)
    {
        int32_t y1 = 0, y2 = 0;
        for (int i = part[p].at; i < CLICK; i++)
        {
            const int t = i - part[p].at;
            rnd = rnd * 1664525u + 1013904223u;
            const int32_t x = t < part[p].n ? ((int32_t)rnd >> 20) * (part[p].n - t) / part[p].n * part[p].k : 0;
            const int32_t v = (int32_t)(((int64_t)part[p].a1 * y1 - (int64_t)part[p].a2 * y2) >> 14) + x;
            y2 = y1; y1 = v;
            y[i] += v + 2 * x;
        }
    }
    for (int i = 0; i < CLICK; i++) if (abs(y[i]) > peak) peak = abs(y[i]);
    for (int i = 0; i < CLICK; i++) o[i] = (int64_t)y[i] * 30000 / peak * (i > CLICK - 256 ? CLICK - i : 256) / 256;
    free(y);
    // 880 Hz, a sine made of two parabolas.
    o += CLICK;
    uint32_t phase = 0;
    for (int i = 0; i < BEEP; i++, phase += 1211)
    {
        const int32_t t = (int32_t)(int16_t)phase, v = (t * 4) - (int32_t)((int64_t)t * abs(t) * 4 >> 15);
        const int e = i < 64 ? i * 4 : i > BEEP - 1024 ? (BEEP - i) / 4 : 256;
        o[i] = v * e >> 9;
    }
}

bool snap_sounds(bool on)
{
    asleep = false;
    if (on)
    {
        if (sound) return true;
        if (!(sound = memalign(32, (CLICK + BEEP) * 2))) return false;
        make_sounds(sound);
        return true;
    }
    if (sound)
    {
        speaker_clip(sound, 0, 0);
        swiWaitForVBlank();
    }
    free(sound); free(digit);
    sound = NULL;
    digit = NULL;
    digit_of = -1;
    return true;
}

void snap_click(void) { if (sound) speaker_clip(sound, CLICK, 90); }
void snap_beep(void) { if (sound) speaker_clip(sound + CLICK, BEEP, 40); }

void snap_digit(int n, uint16_t *px, int w, int h)
{
    if (digit_of != n)
    {
        const char t[2] = {'0' + n, 0};
        free(digit);
        digit = deco_text(t, 0, &digit_w, &digit_h);
        digit_of = n;
        // Its middle, for the middle of the view.
        int x0 = 99, x1 = 0;
        for (int i = 0; digit && i < digit_w * digit_h; i++)
            if (digit[i]) { const int x = i % digit_w; if (x < x0) x0 = x; if (x > x1) x1 = x; }
        digit_mid = (x0 + x1 + 1) / 2;
    }
    if (!digit) return;
    const int left = w / 2 - digit_mid * 4, top = h / 2 - digit_h * 2;
    for (int y = 0; y < digit_h * 4; y++)
        for (int x = 0; x < digit_w * 4; x++)
        {
            const uint16_t p = digit[y / 4 * digit_w + x / 4];
            const int at = left + x, row = top + y;
            if (p && (unsigned)at < (unsigned)w && (unsigned)row < (unsigned)h) px[row * w + at] = p;
        }
}

int snap_side(bool change)
{
    if (change) { sp.cam_side = !sp.cam_side; prefs_changed(); }
    return !sp.cam_side;
}

int snap_sleeps(int side)
{
    if (!app_screens_visible())
    {
        if (!asleep) camera_stop();
        asleep = true;
        return 1;
    }
    if (!asleep) return 0;
    asleep = false;
    camera_start(side);
    return 2;
}

const char *snap_failed(void)
{
    static char t[80];
    unsigned detail = 0;
    const int e = camera_error(&detail);
    if (e == CAMERA_NO_MEMORY) return TX("메모리가 모자라요", "Not enough memory");
    snprintf(t, sizeof(t), TX("카메라를 쓸 수 없어요 (%d-%X)", "No camera (%d-%X)"), e, detail);
    return t;
}

bool snap_write(const char *path, const uint8_t *yuv, int w, int h)
{
    // In the dark a picture is full of noise and takes three times the room of
    // a calm one: coarser then, until it fits. The last step always does.
    static const uint8_t quality[] = {88, 78, 64, 48, 28};
    int room = 320 * 1024, size = 0;
    void *work = malloc(photo_jpeg_work());
    uint8_t *out = big_alloc(room);
    if (!out) out = malloc(room = 200 * 1024);
    for (unsigned i = 0; work && out && !size && i < sizeof(quality); i++) size = photo_jpeg(work, yuv, w, h, out, room, quality[i], pump);
    const bool ok = size > 0 && store_replace(path, out, size);
    free(work); free(out);
    return ok;
}

bool snap_keep(const uint8_t *yuv, int w, int h, char *file)
{
    static char path[NOTE_PATH + 16];
    note_t *n = malloc(sizeof(*n));
    if (!n) return false;
    note_begin(n, NOTE_PHOTO);
    bool ok = notes_name_new(n->date, "jpg", n->file);
    if (ok) { full_path(n->file, path, sizeof(path)); ok = snap_write(path, yuv, w, h) && notes_put(n); }
    if (ok && file) strcpy(file, n->file);
    free(n);
    return ok;
}

uint16_t *snap_print(const uint16_t *px, int w, int h)
{
    enum { RIM = PRINT_MORE_W / 2, OVER = PRINT_MORE_H - PRINT_MORE_W, TAPE = 9 };
    const int W = w + PRINT_MORE_W, H = h + PRINT_MORE_H, long_ = W < 60 ? 22 : 30, left = (W - long_) / 2;
    uint16_t *o = calloc((size_t)W * H, 2);
    if (!o) return NULL;
    for (int y = OVER; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            const bool edge = !x || y == OVER || x == W - 1 || y == H - 1;
            const int i = x - RIM, j = y - OVER - RIM;
            o[y * W + x] = (unsigned)i < (unsigned)w && (unsigned)j < (unsigned)h ? px[j * w + i] | 0x8000 :
                           edge ? RGB(156, 146, 140) : RGB(255, 254, 250);
        }
    for (int y = 0; y < TAPE; y++)
        for (int x = left + (y & 1); x < left + long_ - (y & 1); x++)
        {
            uint16_t *p = &o[y * W + x];
            const uint16_t tape = y == 0 || y == TAPE - 1 ? RGB(232, 204, 122) : RGB(250, 228, 150);
            *p = *p ? blend(*p, tape, 176) | 0x8000 : tape;
        }
    return o;
}

void print_draw(int screen, const uint16_t *print, int w, int h, int x, int y)
{
    for (int j = 0; j < h; j++)
    {
        uint16_t *o = utext_fb(screen) + (y + j) * 256 + x;
        for (int i = 0; i < w; i++) if (print[j * w + i] & 0x8000) o[i] = print[j * w + i];
    }
}

static uint16_t dark(uint16_t c) { return 0x8000 | (c >> 2 & 0x1ce7); }

void snap_frame(uint16_t *px, const slot_t *f, bool grid)
{
    for (int y = 0; y < SMALL_H; y++, px += SMALL_W)
    {
        const bool in = y >= f->y && y < f->y + f->h;
        for (int x = 0; x < (in ? f->x : SMALL_W); x++) px[x] = dark(px[x]);
        if (!in) continue;
        for (int x = f->x + f->w; x < SMALL_W; x++) px[x] = dark(px[x]);
        if (!grid) continue;
        const bool line = y == f->y + f->h / 3 || y == f->y + f->h * 2 / 3;
        for (int x = f->x; line && x < f->x + f->w; x++) px[x] = blend(px[x], 0xffff, 110) | 0x8000;
        if (line) continue;
        px[f->x + f->w / 3] = blend(px[f->x + f->w / 3], 0xffff, 110) | 0x8000;
        px[f->x + f->w * 2 / 3] = blend(px[f->x + f->w * 2 / 3], 0xffff, 110) | 0x8000;
    }
}

// ---------------------------------------------------------------------------
// One picture: the camera, its large picture, and the view when there is no
// room for that. Both users below go through this.

static struct {
    bool on, small, wanted, taking, taken;  // small: the picture comes from the view
    int w, h;                       // of the picture
    int views;                      // since the camera started; the first ones are dark
    uint8_t *yuv;
    const uint16_t *view;           // a new one in this frame
} c;

static void shot_close(void)
{
    if (!c.on) return;
    camera_stop();
    snap_sounds(false);
    free(c.yuv);
    memset(&c, 0, sizeof(c));
}

static bool shot_open(void)
{
    shot_close();
    c.on = true;
    if (!snap_sounds(true)) { c.on = false; return false; }
    // Before the pictures come, so that there is no surprise at the first one.
    c.w = PICTURE_W; c.h = PICTURE_H;
    c.yuv = big_alloc(PICTURE_BYTES);
    if (!c.yuv)
    {
        c.small = true;
        c.w = CAMERA_W; c.h = CAMERA_H;
        c.yuv = big_alloc(CAMERA_W * CAMERA_H * 2);
    }
    if (!c.yuv) { shot_close(); return false; }
    camera_start(snap_side(false));
    return true;
}

// SNAP_*, and the next view in c.view. c.taken is set once for each picture.
static int shot_tick(void)
{
    c.view = NULL;
    const int sleep = snap_sleeps(snap_side(false));
    if (sleep)
    {
        // What was being taken is taken again.
        if (c.taking) { c.taking = false; c.wanted = true; }
        return sleep == 1 ? SNAP_ASLEEP : SNAP_STARTS;
    }
    const int s = camera_tick();
    if (s == CAMERA_FAILED || s == CAMERA_OFF) { c.wanted = c.taking = false; return SNAP_FAILED; }
    if (c.taking)
    {
        if (!camera_shot() || s != CAMERA_LIVE) return SNAP_TAKES;
        c.taking = false;
        c.taken = true;
        return SNAP_READY;
    }
    if (s == CAMERA_STARTS) c.views = 0;
    if (s != CAMERA_LIVE) return SNAP_STARTS;
    c.view = camera_view();
    if (c.view) c.views++;
    if (!c.wanted) return c.views ? SNAP_READY : SNAP_STARTS;
    if (c.small)
    {
        if (!c.view) return SNAP_TAKES;
        photo_to_yuv(c.yuv, c.view, CAMERA_W * CAMERA_H);
        c.taken = true;
    }
    else if (camera_shoot(c.yuv)) c.taking = true;
    else return SNAP_TAKES;
    c.wanted = false;
    snap_click();
    return SNAP_TAKES;
}

// ---------------------------------------------------------------------------
// Without a page

static struct { bool on; int film; snap_saved_t done; } q;

bool snap_quick_open(int side)
{
    if (!q.on && c.on) return false;        // the viewfinder is open
    if (side != SNAP_LAST && side != snap_side(false)) snap_side(true);
    q.done = NULL;
    q.on = shot_open();
    return q.on && camera_state() != CAMERA_FAILED;
}

void snap_quick_close(void)
{
    if (q.on) shot_close();
    q.on = false;
    q.done = NULL;
}

int snap_quick_side(int side)
{
    if (side >= 0 && side != snap_side(false) && q.on && !c.taking) { snap_side(true); camera_start(snap_side(false)); }
    return snap_side(false);
}

const uint16_t *snap_quick_view(void) { return q.on ? c.view : NULL; }

bool snap_quick_shoot(int film, snap_saved_t done)
{
    if (!q.on || q.done || !done || camera_state() == CAMERA_FAILED) return false;
    q.film = (unsigned)film < PHOTO_FILMS ? film : FILM_NONE;
    q.done = done;
    return true;
}

int snap_quick_tick(void)
{
    if (!q.on) return SNAP_OFF;
    enum { SETTLED = 8 };           // views until the brightness is right
    int s = shot_tick();
    if (s == SNAP_READY && c.views < SETTLED) s = SNAP_STARTS;
    if (!q.done) return s;
    if (c.taken)
    {
        c.taken = false;
        static char file[NOTE_PATH];
        film_t *f = q.film ? malloc(sizeof(*f)) : NULL;
        if (f) { film_make(f, q.film); photo_film(c.yuv, c.w, c.h, f, pump); }
        free(f);
        const bool ok = snap_keep(c.yuv, c.w, c.h, file);
        const snap_saved_t done = q.done;
        q.done = NULL;
        done(ok ? file : NULL);
        return q.on ? s : SNAP_OFF;
    }
    if (s == SNAP_FAILED)
    {
        const snap_saved_t done = q.done;
        q.done = NULL;
        done(NULL);
        return q.on ? s : SNAP_OFF;
    }
    if (s == SNAP_READY && !c.taking) c.wanted = true;
    return s == SNAP_ASLEEP ? s : SNAP_TAKES;
}

// ---------------------------------------------------------------------------
// The viewfinder. It stands in for the page that asked: the shell sees this
// page in its place, and nothing of the other one is closed.

enum { B_SHOOT = 1, B_SIDE, B_TIMER, B_FILM, B_GRID, B_KEEP, B_AGAIN };
enum { VX = 4, VY = 25, RX = 200, RW = 52 };
enum { WAITS, LIVE, COUNTS, TAKES, SHOWS, FAILS };

static const page_t page_snap;
static const page_t *host;
static struct {
    snap_done_t done;
    snap_want_t want;
    char title[48];
    int state, left;
    bool late, cut_done;            // the picture above still shows the one before; its pixels are there
    uint32_t until, seen;           // seen counts what the view shows
    slot_t cut, shape;              // the part that is taken: of the picture, of the view
    uint16_t *small, *px, *print;   // the view, the answer, the answer as it is shown above
    int print_w, print_h, print_by, strip;
    film_t *film;
    void *work;
} *g;
static uint8_t film_now;            // as long as the program runs
static bool timer, keep;

static void put_away(void)
{
    shot_close();
    free(g->small); free(g->px); free(g->film); free(g->work);
    if (g->print != g->px) free(g->print);
    free(g);
    g = NULL;
}

static void finish(uint16_t *px)
{
    const snap_done_t done = g->done;
    if (px)
    {
        if (g->print == g->px) g->print = NULL;
        g->px = NULL;
    }
    put_away();
    page_swap(host);
    host = NULL;
    done(px);
}

bool ask_photo(const snap_want_t *want, snap_done_t done)
{
    if (g || q.on || want->w < 8 || want->h < 8 || want->w > PICTURE_W || want->h > PICTURE_H) return false;
    g = calloc(1, sizeof(*g));
    bool ok = g != NULL;
    if (ok)
    {
        g->want = *want;
        g->done = done;
        clip_text(g->title, sizeof(g->title), want->title);
        g->small = malloc(SMALL_W * SMALL_H * 2);
        g->film = malloc(sizeof(film_t));
        g->work = malloc(PHOTO_CUT_WORK);
        g->px = big_alloc((size_t)want->w * want->h * 2);
        // Above it is shown whole: smaller, or each pixel some times.
        int w = want->w, h = want->h, by = 1;
        if (w > 232 || h > 132)
        {
            if (w * 132 > h * 232) { h = h * 232 / w; w = 232; } else { w = w * 132 / h; h = 132; }
            g->print = malloc((size_t)w * h * 2);
        }
        else { g->print = g->px; while (w * (by + 1) <= 232 && h * (by + 1) <= 132) by++; }
        g->print_w = w; g->print_h = h; g->print_by = by;
        ok = g->small && g->film && g->work && g->px && g->print && shot_open();
        if (!ok) put_away();
    }
    if (!ok) { toast(TX("메모리가 모자라요", "Not enough memory")); return false; }
    photo_shape(c.w, c.h, want->w, want->h, &g->cut);
    photo_shape(SMALL_W, SMALL_H, want->w, want->h, &g->shape);
    film_make(g->film, film_now);
    host = page_swap(&page_snap);
    return true;
}

static void restart(void)
{
    g->state = WAITS;
    c.wanted = c.taken = false;
    camera_start(snap_side(false));
}

static void shutter(void)
{
    if (g->state == COUNTS) { g->state = LIVE; return; }        // stops the timer
    if (g->state == FAILS) { restart(); return; }
    if (g->state != LIVE) return;
    if (timer) { g->state = COUNTS; g->left = 3; g->until = ms() + 1000; snap_beep(); return; }
    g->state = TAKES;
    c.wanted = true;
}

// What was taken, with the film of now: first the view, then the rest in
// small parts, so that no key is lost meanwhile.
static void develop(void)
{
    static const slot_t all = {0, 0, PICTURE_W, PICTURE_H}, view = {0, 0, CAMERA_W, CAMERA_H};
    film_make(g->film, film_now);
    photo_cut(g->small, SMALL_W, SMALL_H, c.yuv, c.w, c.small ? &view : &all, g->film, g->work, pump);
    snap_frame(g->small, &g->shape, false);
    g->state = SHOWS;
    g->seen++;
    g->late = true;
    g->cut_done = false;
    g->strip = 0;
    photo_cut_open(g->work, g->px, g->want.w, g->want.h, c.yuv, c.w, &g->cut, g->film);
}

// Some of the print, or all of it. True when it is there.
static bool print(bool whole)
{
    const uint32_t from = cpuGetTiming();
    // The smaller copy goes in strips that are whole in both sizes.
    int strips = g->want.h, b = g->print_h;
    while (b) { const int r = strips % b; strips = b; b = r; }
    const int in = g->want.h / strips, out = g->print_h / strips;
    if (g->print == g->px) strips = 0;
    while (!g->cut_done || g->strip < strips)
    {
        if (!g->cut_done) g->cut_done = photo_cut_rows(g->work, 16);
        else
        {
            shrink(g->px + g->strip * in * g->want.w, g->want.w, in, g->print + g->strip * out * g->print_w, g->print_w, out, 0xffff);
            g->strip++;
        }
        pump();
        if (!whole && cpuGetTiming() - from >= BUS_CLOCK / 120) return false;
    }
    g->late = false;
    return true;
}

// Not while a PC has the card.
static bool can_keep(void) { return g->want.keep && !pico_usb_shut(); }

static void use(void)
{
    if (g->late) print(true);
    if (can_keep() && keep && !snap_keep(c.yuv, c.w, c.h, NULL)) { save_failed_notice(); keep = false; return; }
    finish(g->px);
}

static bool tick(void)
{
    if (g->state == FAILS) return false;
    if (g->state == SHOWS)
    {
        // The camera rests behind a picture that is being looked at.
        if (shot_tick() == SNAP_ASLEEP || !g->late) return false;
        return print(false);
    }
    const int s = shot_tick();
    if (s == SNAP_ASLEEP) { if (g->state == COUNTS) g->state = LIVE; return false; }
    if (s == SNAP_FAILED) { g->state = FAILS; set_focus(-1); return true; }
    if (c.taken) { c.taken = false; develop(); return true; }
    if (s == SNAP_STARTS && g->state == LIVE) g->state = WAITS;
    bool some = false;
    if (g->state == COUNTS && (int32_t)(ms() - g->until) >= 0)
    {
        g->until += 1000;
        if (--g->left) snap_beep();
        else { g->state = TAKES; c.wanted = true; }
        some = true;
    }
    if (c.view && g->state != TAKES)
    {
        if (g->state == WAITS) g->state = LIVE;
        g->seen++;
        photo_live(g->small, c.view, film_now ? g->film : NULL, !camera_which());
        snap_frame(g->small, &g->shape, sp.cam_grid);
        if (g->state == COUNTS) snap_digit(g->left, g->small, SMALL_W, SMALL_H);
        some = true;
    }
    return some;
}

static void draw(bool all)
{
    const bool shows = g->state == SHOWS, busy = g->state == TAKES;
    heading(g->title, NULL);
    title(TX("사진 찍기", "Camera"));
    action("");
    inside(true);
    // The buttons that make no sense now leave their place empty.
    if (part(4, shows | (g->state == FAILS) << 1) || all) fill(BOT, RX, VY, RW, 192 - VY, T->bg);
    if (!shows && g->state != FAILS)
    {
        btn(B_SIDE, RX, 25, RW, 20, false, snap_side(false) ? TX("바깥쪽", "Outer") : TX("안쪽", "Inner"));
        btn(B_TIMER, RX, 47, RW, 20, timer, TX("3초 뒤", "3 sec"));
        btn(B_GRID, RX, 91, RW, 20, sp.cam_grid, TX("격자", "Grid"));
    }
    if (g->state != FAILS) btn(B_FILM, RX, 69, RW, 20, film_now, film_name(film_now));
    if (shows) btn(B_AGAIN, RX, 113, RW, 20, false, TX("다시", "Again"));
    const bool counts = g->state == COUNTS;
    btn_icon(B_SHOOT, RX, 137, RW, 32, busy || shows, shows ? TX("쓰기", "Use") : counts ? TX("멈춤", "Stop") :
             g->state == FAILS ? TX("다시", "Again") : NULL, shows || counts || g->state == FAILS ? 0 : IC_PHOTO);
    if (part(5, can_keep()) || all) fill(BOT, VX, 172, 134, 18, T->bg);
    if (can_keep()) btn(B_KEEP, VX, 172, 134, 18, keep, TX("원본도 서랍에 넣기", "Keep the original too"));
    // The view: white for a moment, then the picture as it was.
    if (part(2, hi(hi(hi(1, g->seen), g->state), g->left)) || all)
    {
        if (g->state == WAITS || g->state == FAILS)
        {
            rect(BOT, VX, VY, SMALL_W, SMALL_H, RGB(44, 40, 52));
            label(BOT, VX + 4, VY + 64, SMALL_W - 8, g->state == WAITS ? TX("카메라를 켜는 중", "Starting the camera") : snap_failed(),
                  RGB(230, 226, 236), CENTER);
        }
        else if (busy) rect(BOT, VX, VY, SMALL_W, SMALL_H, RGB(255, 255, 255));
        else pixels_draw(BOT, g->small, SMALL_W, SMALL_W, SMALL_H, VX, VY);
    }
    // Above: a print of the size that was asked for.
    if (part(1, (shows && !g->late) | film_now << 1) || all)
    {
        const int by = g->print_by, w = g->print_w * by, h = g->print_h * by, x = 128 - w / 2, y = 113 - h / 2;
        rect(TOP, x - 5, y - 5, w + 10, h + 10, blend(T->line, T->text, 90));
        rect(TOP, x - 4, y - 4, w + 8, h + 8, RGB(255, 255, 255));
        if (!shows || g->late) rect(TOP, x, y, w, h, RGB(214, 216, 222));
        else if (by == 1) pixels_draw(TOP, g->print, g->print_w, w, h, x, y);
        else
            for (int j = 0; j < g->print_h; j++)
                for (int i = 0; i < g->print_w; i++) rect(TOP, x + i * by, y + j * by, by, by, g->print[j * g->print_w + i]);
    }
}

static void event(int id)
{
    const bool shows = g->state == SHOWS;
    if (id == B_SHOOT || id == EV_MENU) { if (shows) use(); else shutter(); }
    else if (g->state == TAKES) return;
    else if (id == B_FILM)
    {
        film_now = (film_now + 1) % PHOTO_FILMS;
        film_make(g->film, film_now);
        if (shows) develop();
    }
    else if (id == B_KEEP) keep = !keep;
    else if (id == B_AGAIN) { g->state = LIVE; set_focus(-1); }
    else if (shows) return;
    else if (id == B_SIDE) { snap_side(true); restart(); }
    else if (id == B_TIMER) timer = !timer;
    else if (id == B_GRID) { sp.cam_grid = !sp.cam_grid; prefs_changed(); }
}

static bool input(const pad_t *p)
{
    pen_skip(p);        // the page behind this one draws nothing of it
    const bool shows = g->state == SHOWS;
    const uint32_t music = sp.left ? KEY_L : KEY_R, other = sp.left ? KEY_R : KEY_L;
    if (shows && (p->down & (KEY_B | KEY_Y))) { event(B_AGAIN); return true; }
    if (focus() < 0 && (p->down & KEY_A)) { event(B_SHOOT); return true; }
    if (shows) return false;
    if ((p->down & other) || (p->up & music)) { shutter(); return true; }
    if (p->tap && p->x >= VX && p->x < VX + SMALL_W && p->y >= VY && p->y < VY + SMALL_H) { shutter(); return true; }
    if (g->state == FAILS || g->state == TAKES) return false;
    if (p->down & KEY_X) { event(B_SIDE); return true; }
    if (p->down & KEY_Y) { event(B_TIMER); return true; }
    return false;
}

// The way back leads to the page that asked. If the whole drawer closes, that
// page is asked too.
static bool leave(void)
{
    const page_t *p = host;
    finish(NULL);
    return studio_done() && (!p->leave || p->leave());
}

static void page_close(void)
{
    const page_t *p = host;
    finish(NULL);
    if (p->close) p->close();
}

static const page_t page_snap = {.ko = "사진 찍기", .en = "Camera", .leave = leave, .close = page_close, .draw = draw, .event = event,
                                 .input = input, .tick = tick};
