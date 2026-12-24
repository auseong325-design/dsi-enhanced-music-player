// Taking the pictures: the camera's view below, the sheet that fills above.
#include <stdio.h>
#include <stdlib.h>
#include <nds.h>
#include "photo_page.h"
#include "icons.h"
#include "snap.h"

enum { B_SHOOT = 1, B_SIDE, B_TIMER, B_FILM, B_KEEP, B_AGAIN, B_FOUR, B_ONE, B_CARD };
enum { VX = 4, VY = 25, RX = 200, RW = 52 };
enum { WAITS, LIVE, COUNTS, TAKES, SHOWS };

static struct {
    int state, side, film, left;
    bool timer, small;
    uint32_t until, seen;               // seen counts the views
    uint8_t *yuv;
} *s;

#ifdef MUSIC_UI_TEST
#include "../../../tests/photo_scene.h"
bool scan_test_card(uint8_t *rgb, int x, int y, int w, int h);  // scan.twl.c: a picture before the camera
void ui_test_scene(uint8_t *rgb, int x, int y, int w, int h, unsigned frame, int which) { if (!scan_test_card(rgb, x, y, w, h)) scene(rgb, x, y, w, h, frame, which); }
#endif

static bool shoot_open(void)
{
    if (!s) s = calloc(1, sizeof(*s));
    if (!s) return false;
    if (!snap_sounds(true)) return false;
    s->state = WAITS;
    if (!s->seen) { s->side = 1; s->timer = false; }
    if (!camera_start(s->side)) return false;
    // Before the pictures come, so that there is no surprise at the first one.
    s->yuv = big_alloc(PICTURE_BYTES + 32);
    s->small = !s->yuv;
    return true;
}

static void shoot_close(void)
{
    if (!s) return;
    camera_stop();
    snap_sounds(false);
    free(s->yuv);
    free(s);
    s = NULL;
}

static uint8_t *picture(void) { return (uint8_t *)(((uintptr_t)s->yuv + 31) & ~(uintptr_t)31); }
static int limit(void) { return b->four ? 4 : 1; }

static void shutter(void)
{
    if (s->state == COUNTS) { s->state = LIVE; return; }        // stops the timer
    if (s->state != LIVE || b->cuts >= limit()) return;
    if (s->timer) { s->state = COUNTS; s->left = 3; s->until = ms() + 1000; snap_beep(); return; }
    s->until = 0;
    s->state = COUNTS;
    s->left = 0;
}

static void taken(void)
{
    if (!booth_cut()) { s->state = LIVE; toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    uint8_t *rgb = b->cut[b->cuts];
    if (!s->small)
    {
        photo_from_yuv(rgb, picture(), PICTURE_W, PICTURE_H, b->work, pump);
        if (b->keep && !snap_keep(picture(), PICTURE_W, PICTURE_H, NULL)) save_failed_notice();
    }
    b->shot |= 1 << b->cuts;
    b->film[b->cuts++] = s->film;
    booth_compose();
    film_make(&b->curve, s->film);
    photo_small(b->small, rgb, &b->curve);
    s->state = SHOWS;
    s->until = ms() + 900;
}

static bool shoot_tick(void)
{
    // The cameras sleep while the lid is closed.
    const int slept = snap_sleeps(s->side);
    if (slept == 1) return false;
    if (slept) s->state = WAITS;
    const int c = camera_tick();
    if (c == CAMERA_FAILED)
    {
        toast(snap_failed());
        booth_go(BOOTH_PICK);
        return true;
    }
    const uint16_t *v = s->state == TAKES || s->state == SHOWS ? NULL : camera_view();
    if (v)
    {
        if (s->state == WAITS) s->state = LIVE;
        s->seen++;
        film_t *f = NULL;
        if (s->film) { f = &b->curve; film_make(f, s->film); }
        photo_live(b->small, v, f, !camera_which());
        if (s->state == COUNTS && s->left) snap_digit(s->left, b->small, SMALL_W, SMALL_H);
    }
    switch (s->state)
    {
    case COUNTS:
        if (s->left)
        {
            if ((int32_t)(ms() - s->until) < 0) break;
            s->until += 1000;
            if (--s->left) snap_beep();
            return true;
        }
        if (camera_state() != CAMERA_LIVE) break;
        snap_click();
        if (s->small)
        {
            // Without room for a large picture the view itself is taken.
            if (!v) break;
            if (!booth_cut()) { s->state = LIVE; toast(TX("메모리가 모자라요", "Not enough memory")); return true; }
            photo_from_pixels(b->cut[b->cuts], v, CAMERA_W, CAMERA_H, 0, false, b->work, NULL);
            taken();
        }
        else if (camera_shoot(picture())) s->state = TAKES;
        return true;
    case TAKES:
        if (camera_shot() && c == CAMERA_LIVE) { taken(); return true; }
        break;
    case SHOWS:
        if ((int32_t)(ms() - s->until) < 0) break;
        if (b->cuts >= limit()) { booth_go(BOOTH_DECO); return true; }
        s->state = LIVE;
        if (s->timer) shutter();
        return true;
    }
    return v != NULL;
}

static void shoot_draw(bool all)
{
    char n[24];
    snprintf(n, sizeof(n), "%d / %d", b->cuts < limit() ? b->cuts : limit(), limit());
    heading(TX("스티커 사진", "Sticker photo"), n);
    title(TX("찍기", "Shoot"));
    action(b->cuts ? TX("꾸미기", "Decorate") : "");
    const bool busy = s->state == TAKES || s->state == SHOWS;
    btn_icon(B_SHOOT, RX, 137, RW, 32, busy, s->state == COUNTS && s->left ? TX("멈춤", "Stop") : NULL, s->state == COUNTS && s->left ? 0 : IC_PHOTO);
    btn(B_SIDE, RX, 25, RW, 20, false, s->side ? TX("바깥쪽", "Outer") : TX("안쪽", "Inner"));
    btn(B_TIMER, RX, 47, RW, 20, s->timer, TX("3초 뒤", "3 sec"));
    btn(B_FILM, RX, 69, RW, 20, s->film, film_name(s->film));
    btn(B_KEEP, RX, 91, RW, 20, b->keep, TX("원본도", "Original"));
    if (b->cuts) btn(B_AGAIN, RX, 113, RW, 20, false, TX("다시", "Again"));
    btn(B_FOUR, 4, 172, 62, 18, b->four, TX("네 컷", "Four"));
    btn(B_ONE, 69, 172, 62, 18, !b->four, TX("한 장", "Single"));
    btn(B_CARD, 134, 172, 118, 18, false, TX("카드에서 고르기", "From the card"));
    if (part(3, b->cuts > 0) && !b->cuts && !all) fill(BOT, RX, 113, RW, 20, T->bg);
    // The view: white for a moment, then the picture as it was.
    if (part(2, hi(hi(hi(1, s->seen), s->state), s->left)) || all)
    {
        if (s->state == WAITS)
        {
            rect(BOT, VX, VY, SMALL_W, SMALL_H, RGB(44, 40, 52));
            label(BOT, VX, VY + 64, SMALL_W, TX("카메라를 켜는 중", "Starting the camera"), RGB(230, 226, 236), CENTER);
        }
        else if (s->state == TAKES) rect(BOT, VX, VY, SMALL_W, SMALL_H, RGB(255, 255, 255));
        else pixels_draw(BOT, b->small, SMALL_W, SMALL_W, SMALL_H, VX, VY);
    }
    if (part(1, b->sheets) || all)
    {
        if (all) booth_table();
        booth_print(0, 0, PHOTO_W, PHOTO_H);
    }
}

static void shoot_event(int id)
{
    const bool busy = s->state == TAKES;
    if (id == B_SHOOT || id == EV_MENU) shutter();
    else if (busy) return;
    else if (id == B_SIDE)
    {
        s->side = !s->side;
        s->state = WAITS;
        camera_start(s->side);
    }
    else if (id == B_TIMER) s->timer = !s->timer;
    else if (id == B_FILM) s->film = (s->film + 1) % PHOTO_FILMS;
    else if (id == B_KEEP) { b->keep = !b->keep; booth_prefs(); }
    else if (id == B_AGAIN && b->cuts) { booth_drop(); booth_compose(); if (s->state == SHOWS) s->state = LIVE; }
    else if (id == B_FOUR || id == B_ONE) { b->four = id == B_FOUR; booth_prefs(); booth_compose(); }
    else if (id == B_CARD) booth_go(BOOTH_PICK);
    else if (id == EV_ACTION && b->cuts) booth_go(BOOTH_DECO);
}

static bool shoot_input(const pad_t *p)
{
    if (focus() < 0 && (p->down & KEY_A)) { shutter(); return true; }
    if (p->down & KEY_X) { shoot_event(B_SIDE); return true; }
    if (p->down & KEY_Y) { shoot_event(B_TIMER); return true; }
    return false;
}

const booth_mode_t booth_shoot = {shoot_open, shoot_close, shoot_draw, shoot_event, shoot_input, shoot_tick};
