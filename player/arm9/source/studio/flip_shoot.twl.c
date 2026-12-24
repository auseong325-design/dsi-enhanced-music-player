// Pages of the flipbook from the camera: each press adds one behind the open
// page, which shines through the view, so that things can be moved a little
// at a time. A page is one ink on the lower layer; the other layer stays free
// for the pen.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "flip_ui.h"
#include "snap.h"
#include "icons.h"
#include "photo_page.h"

enum { VX = 4, VY = 25, RX = 200, RW = 52 };
enum { WAITS, LIVE, COUNTS, TAKES, FAILS };
enum { P_DROP = 30, P_VIEW };

static struct {
    int state, left, shots;             // shots: pages added since the view was opened
    int more;                           // presses made while a page was being taken
    bool timer, ranged, shines;         // shines: there is a page to be seen through
    uint8_t range[2];
    uint32_t until, seen;
    uint16_t *small, *before;           // the view, and the open page at the same size
    film_t *film;
    void *work;
} *s;

// The open page at the size of the view, in grey.
static void look_back(void)
{
    const flip_t *b = book();
    const int at = flip_at(b);
    s->shines = !flip_blank(b, at);
    if (!s->shines) return;
    uint8_t *yuv = malloc(FLIP_W * FLIP_H * 2);
    if (!yuv) { s->shines = false; return; }
    const uint32_t flip = flip_dark(flip_look(b, at)) ? 0 : 0xffffffffu;
    uint8_t *o = yuv;
    for (int y = 0; y < FLIP_H; y++)
        for (int i = 0; i < FLIP_WORDS; i++)
        {
            uint32_t w = (b->now->layer[0][y][i] | b->now->layer[1][y][i]) ^ flip;
            for (int k = 0; k < 32; k++, w >>= 1, o += 2) { o[0] = w & 1 ? 235 : 24; o[1] = 128; }
        }
    static const slot_t all = {0, 0, FLIP_W, FLIP_H};
    photo_cut(s->before, SMALL_W, SMALL_H, yuv, FLIP_W, &all, s->film, s->work, pump);
    free(yuv);
}

bool shoot_open(void)
{
    shoot_close();
    s = calloc(1, sizeof(*s));
    if (!s) return false;
    s->small = malloc(SMALL_W * SMALL_H * 2);
    s->before = malloc(SMALL_W * SMALL_H * 2);
    s->film = malloc(sizeof(film_t));
    s->work = malloc(PHOTO_CUT_WORK);
    if (!s->small || !s->before || !s->film || !s->work || !snap_sounds(true)) { shoot_close(); return false; }
    film_make(s->film, FILM_GRAY);
    look_back();
    camera_start(snap_side(false));
    return true;
}

void shoot_close(void)
{
    if (!s) return;
    camera_stop();
    snap_sounds(false);
    free(s->small); free(s->before); free(s->film); free(s->work);
    free(s);
    s = NULL;
}

int shoot_more(void)
{
    const flip_t *b = book();
    size_t n = 0;
    // As many as fit if all are like this one.
    if (flip_serial(b, flip_at(b)) > 1) flip_packed(b, flip_at(b), &n);
    if (n < 500) n = 3500;
    const int room = ((int)flip_free(b) - 2 * FLIP_PACKED) / (int)(n + 6), most = FLIP_PAGES - flip_count(b);
    return room < 0 ? 0 : room < most ? room : most;
}

static void add(const uint16_t *view)
{
    flip_t *b = book();
    s->state = LIVE;
    if (!flip_blank(b, flip_at(b)) && !flip_insert(b, flip_at(b) + 1, false)) { flip_full(); return; }
    flip_set_look(b, FLIP_LOOK(FLIP_RED, FLIP_BLACK, 0));
    if (!flip_begin(b)) { flip_full(); return; }
    if (!s->ranged) { photo_range(view, s->range); s->ranged = true; }
    photo_dots(b->now->layer[1], view, s->range, s->work);
    flip_end(b);
    snap_click();
    // Packed now, so that the room left is known.
    if (!flip_commit(b)) flip_full();
    s->shots++;
    fu->layer = 0;
    flip_changed();
    flip_turned();
    photo_live(s->before, view, s->film, false);
    s->shines = true;
}

static void drop(void)
{
    flip_t *b = book();
    const int at = flip_at(b);
    if (!s->shots) return;
    s->shots--;
    if (flip_count(b) > 1) { flip_delete(b, at, 1); if (at) flip_go(b, at - 1); }
    else flip_clear(b);
    flip_changed();
    flip_turned();
    look_back();
}

static void shutter(void)
{
    if (s->state == COUNTS) { s->state = LIVE; return; }        // stops the timer
    if (s->state == FAILS) { s->state = WAITS; camera_start(snap_side(false)); return; }
    if (s->state == TAKES && s->more < 4) s->more++;
    if (s->state != LIVE) return;
    s->state = TAKES;
    s->more = 0;
    if (s->timer) { s->state = COUNTS; s->left = 3; s->until = ms() + 1000; snap_beep(); }
}

bool shoot_tick(void)
{
    if (s->state == FAILS) return false;
    const int sleep = snap_sleeps(snap_side(false));
    if (sleep) { s->state = WAITS; return sleep == 2; }
    if (camera_tick() == CAMERA_FAILED) { s->state = FAILS; set_focus(-1); return true; }
    const uint16_t *view = camera_view();
    bool some = view != NULL;
    if (s->state == COUNTS && (int32_t)(ms() - s->until) >= 0)
    {
        s->until += 1000;
        if (--s->left) snap_beep(); else s->state = TAKES;
        some = true;
    }
    if (!view) return some;
    if (s->state == WAITS) s->state = LIVE;
    if (s->state == TAKES)
    {
        const int had = s->shots;
        add(view);
        if (s->more && s->shots > had) { s->more--; s->state = TAKES; }
    }
    s->seen++;
    photo_live(s->small, view, s->film, false);
    if (s->shines && sp.onion)
    {
        uint32_t *o = (uint32_t *)s->small;
        const uint32_t *g = (const uint32_t *)s->before;
        for (int i = 0; i < SMALL_W * SMALL_H / 2; i++) o[i] = 0x80008000 | (((o[i] & 0x7bde7bde) >> 1) + ((g[i] & 0x7bde7bde) >> 1));
    }
    static const slot_t all = {0, 0, SMALL_W, SMALL_H};
    if (sp.cam_grid) snap_frame(s->small, &all, true);
    if (s->state == COUNTS) snap_digit(s->left, s->small, SMALL_W, SMALL_H);
    return true;
}

void shoot_draw(bool all)
{
    const bool counts = s->state == COUNTS, fails = s->state == FAILS;
    btn(B_C_SIDE, RX, 25, RW, 20, false, snap_side(false) ? TX("바깥쪽", "Outer") : TX("안쪽", "Inner"));
    btn(B_C_TIMER, RX, 47, RW, 20, s->timer, TX("3초 뒤", "3 sec"));
    btn(B_C_TRACE, RX, 69, RW, 20, sp.onion, TX("비침", "Trace"));
    btn(B_C_GRID, RX, 91, RW, 20, sp.cam_grid, TX("격자", "Grid"));
    if (s->shots) btn(B_C_DROP, RX, 113, RW, 20, false, TX("빼기", "Drop"));
    if ((part(P_DROP, s->shots > 0) || all) && !s->shots) fill(BOT, RX, 113, RW, 20, T->bg);
    btn_icon(B_C_SHOOT, RX, 137, RW, 32, false, counts ? TX("멈춤", "Stop") : fails ? TX("다시", "Again") : NULL, counts || fails ? 0 : IC_PHOTO);
    btn(B_C_PLAY, VX, 172, 60, 18, false, TX("재생", "Play"));
    if (!part(P_VIEW, hi(hi(hi(1, s->seen), s->state), s->left)) && !all) return;
    if (s->state != WAITS && !fails) { pixels_draw(BOT, s->small, SMALL_W, SMALL_W, SMALL_H, VX, VY); return; }
    rect(BOT, VX, VY, SMALL_W, SMALL_H, RGB(44, 40, 52));
    label(BOT, VX + 4, VY + 64, SMALL_W - 8, fails ? snap_failed() : TX("카메라를 켜는 중", "Starting the camera"), RGB(230, 226, 236), CENTER);
}

bool shoot_event(int id)
{
    if (id == B_C_SHOOT || id == EV_MENU) shutter();
    else if (id == B_C_SIDE) { snap_side(true); s->ranged = false; s->state = WAITS; camera_start(snap_side(false)); }
    else if (id == B_C_TIMER) s->timer = !s->timer;
    else if (id == B_C_TRACE) { sp.onion = !sp.onion; prefs_changed(); }
    else if (id == B_C_GRID) { sp.cam_grid = !sp.cam_grid; prefs_changed(); }
    else if (id == B_C_DROP) drop();
    return id == B_C_PLAY;
}

bool shoot_input(const pad_t *p)
{
    const uint32_t music = sp.left ? KEY_L : KEY_R, other = sp.left ? KEY_R : KEY_L;
    if ((p->down & KEY_B) || (p->tap && p->y < STRIP && p->x < 55)) { flip_view_set(VIEW_DRAW); return true; }
    if ((focus() < 0 && (p->down & KEY_A)) || (p->down & other) || (p->up & music) ||
        (p->tap && p->x >= VX && p->x < VX + SMALL_W && p->y >= VY && p->y < VY + SMALL_H)) { shutter(); return true; }
    if (p->down & KEY_X) { shoot_event(B_C_SIDE); return true; }
    if (p->down & KEY_Y) { shoot_event(B_C_TIMER); return true; }
    return false;
}
