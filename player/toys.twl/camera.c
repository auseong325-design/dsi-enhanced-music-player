// A one-time-use camera in its cardboard sleeve. The thumb wheel winds the
// film tooth by tooth until it locks, the button lets the blade go, the flash
// has to be charged. Held to the eye it looks through the console's own
// camera, and what it takes goes into the drawer as a photo. After 27 pictures
// the film runs back by itself and a new one is in.
#include <malloc.h>
#include <time.h>
#include "toy.h"
#include "phys_camera.h"
#include "gen/camera.h"
#include "../arm9/source/storage.h"
#include "../arm9/source/studio/snap.h"

enum { FILM = 27, TEETH = 24, VIEW_W = 128, VIEW_H = 96, PRINT_W = 64, PRINT_H = 48 };
enum { CAM_OFF, CAM_STARTS, CAM_LIVE, CAM_TAKES, CAM_SLEEPS, CAM_NONE };        // the console's own camera
enum { FLASH_OFF, FLASH_LOADS, FLASH_READY };
#define TURN 6.2831853f
#define TOOTH (TURN / TEETH)
#define REWIND (240 * 37 / 10)          // ticks
#define IDLE (240 * 45)                 // so long the sensor stays on for a film that was wound and laid aside
#define FULL (240 * 90)                 // so long a loaded flash lasts

static body_t b;
static cord_t cord;
static loose_t battery;
static int clock_, quiet_until;
static bool wound, front_;
static int left, rewinding;
static float wind, wheel, want, wheel_w;        // way of the film, the wheel, what the thumb still wants
static int drive;                               // teeth to go by itself
static float press_, key_;                      // travel of the button and of the flash's key, 0..1
static bool finger, key_finger, turning, wheel_held, clicked;
static int let_go_at;                           // when a finger that pressed by itself is taken away
static int flash, lit_until;
static float volts, lamp;
static int tone_at, tone_side;
static int burst;                               // pictures that the flash still lights
static float eye; static bool eye_to;           // 0 on the desk, 1 at the eye
static float dip, dip_v;                        // what is seen in the finder jumps a little
static int touch_x, touch_y, was_x; static bool moved, lowering;
static int cam, used_at, shoot_at, saved_at, blade;
static bool taking, failed_once;
static bool wanted;                             // the sensor is to be opened in the next frame, not between two steps
static bool shut;                               // the card is lent to the PC: no photo
static char trouble[24];
static uint16_t *view, *print_;                 // the picture in the finder; the last photo
static uint8_t view_new, print_new, print_wait;
static int view_at;
static bool has_print, print_changed;
static float print_in;
static uint32_t flash_word[2], lamp_word;
static struct { uint8_t version, left, wound, wind; } keep;
typedef struct { char magic[4]; uint16_t px[PRINT_W * PRINT_H]; } record_t;

#define PRINT_X -5.75f
#define PRINT_Y -4.0f
#define PRINT_Z 1.6f

static float ease(float u) { u = clampf(u, 0, 1); return u * u * (3 - 2 * u); }
static mt then(const mt *a, mt m) { return mt_mul(a, &m); }
static void piece(const mt *m, int i) { gx_part(m, &camera_part[i]); }
static void word(uint32_t at, uint32_t v)               // the 3D circuit reads the memory itself
{
    gx_word(at, v);
    DC_FlushRange(pack.list + at, 4);
}

// Where it is: on the desk, or on its way to the eye, where it shows its back.
static mt camera_mt(void)
{
    // Its back is held a little farther away: there a dot of the print is a dot of the display.
    const float u = ease(eye / .55f), far = clampf(-b.r.m[8], 0, 1) * 2.4f * (1 - u);
    mt m = body_mt(&b, 0, .42f - CAMERA_VY * u, 1.9f - far + 5.6f * u);     // nothing nearer than z = 11 is drawn
    if (u > 0)
    {
        m = then(&m, mt_turn(1, 192 * u));
        m = then(&m, mt_turn(0, -24 * u));
    }
    return m;
}

// ---- The film and its photos

static const char *record_path(void)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/camera.dat", card());
    return path;
}

static void record_load(void)
{
    has_print = false;
    if (!toy_card()) return;
    record_t *r = malloc(sizeof(*r));
    has_print = r && print_ && store_load(record_path(), r, sizeof(*r), false) == sizeof(*r) && !memcmp(r->magic, "CAM1", 4);
    if (has_print) { for (int i = 0; i < PRINT_W * PRINT_H; i++) print_[i] = r->px[i] | 0x8000; print_new = 1; }
    free(r);
}

static void record_save(void)
{
    if (!print_changed || !has_print || !print_ || !toy_card()) return;
    record_t *r = malloc(sizeof(*r));
    if (r)
    {
        memcpy(r->magic, "CAM1", 4);
        memcpy(r->px, print_, sizeof(r->px));
        if (!store_save(record_path(), r, sizeof(*r))) toast(TX("저장하지 못했어요", "Could not save"));
        free(r);
    }
    print_changed = false;
}

static uint16_t mean(uint16_t a, uint16_t c) { return ((a & 0x7BDE) >> 1) + ((c & 0x7BDE) >> 1); }

static void look_through(const uint16_t *s, bool own)   // 256 x 192 to the finder; own: the player's screen, where clear is the background
{
    if (!view) return;
    const uint16_t bare = T->bg;
    uint16_t *d = view;
    for (int y = 0; y < VIEW_H; y++, s += 512)
        for (int x = 0; x < VIEW_W; x++)
        {
            uint16_t p = s[2 * x], q = s[2 * x + 257];
            if (own) { if (!(p & 0x8000)) p = bare; if (!(q & 0x8000)) q = bare; }
            *d++ = mean(p, q) | 0x8000;
        }
    view_new = 3;
}

static void digit(uint16_t *px, int x, int y, int n, uint16_t c)
{
    static const uint16_t dots[10] = {075557, 026227, 071747, 071717, 055711, 074717, 074757, 071122, 075757, 075717};
    for (int i = 0; i < 15; i++) if (dots[n] >> (14 - i) & 1) px[(y + i / 3) * PRINT_W + x + i % 3] = c;
}

static void make_print(void)            // from what the finder shows, with the date burnt in as it was then
{
    if (!view || !print_) return;
    for (int y = 0; y < PRINT_H; y++)
        for (int x = 0; x < PRINT_W; x++)
        {
            const uint16_t *s = view + y * 2 * VIEW_W + x * 2;
            print_[y * PRINT_W + x] = mean(mean(s[0], s[1]), mean(s[VIEW_W], s[VIEW_W + 1])) | 0x8000;
        }
    const time_t now_ = time(NULL);
    const struct tm *t = localtime(&now_);
    if (!t) return;
    const int part_[3] = {t->tm_year % 100, t->tm_mon + 1, t->tm_mday};
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 2; k++) digit(print_, 33 + i * 10 + k * 4, 41, k ? part_[i] % 10 : part_[i] / 10 % 10, RGB15(31, 17, 4) | 0x8000);
}

// Pressed, and put down or shut before the picture was there: its frame is still on the film.
static void give_back(void)
{
    if (!taking && shoot_at < 0) return;
    taking = false;
    shoot_at = -1;
    rewinding = 0;
    if (left < FILM) left++;
    wound = true;
    wind = TURN;
    toast(TX("너무 일러요. 필름은 그대로예요", "Too soon for a photo. The frame is still there"));
    toy_changed();
}

static void remember(void)
{
    keep.left = left;
    keep.wound = wound;
    keep.wind = (int)(wind / TOOTH + .01f);
    if (rewinding) { keep.left = FILM; keep.wound = keep.wind = 0; }
}

static void saved(const char *file)     // from inside snap_quick_tick(), or after a screenshot
{
    taking = false;
    saved_at = clock_;
    used_at = clock_;
    failed_once = !file;
    if (!file) return;
    remember();                         // the picture is on the card: its frame must not come back after a power cut
    toy_keep();
    make_print();
    has_print = print_changed = true;
    print_new = 1;
    print_wait = 1;
    print_in = 0;
    toy_top();
}

static void failure(void)               // its number, in brackets
{
    const char *t = snap_failed(), *n = strrchr(t, '(');
    snprintf(trouble, sizeof(trouble), "%.23s", n ? n : t);
}

static void sensor(bool on)
{
    if (on && shut) cam = CAM_NONE;                     // nothing it takes could be kept
    else if (on && (cam == CAM_OFF || cam == CAM_NONE))
    {
        cam = snap_quick_open(SNAP_LAST) ? CAM_STARTS : CAM_NONE;
        if (cam == CAM_NONE) { failure(); snap_quick_close(); }
        else snap_sounds(false);                        // this camera has its own click
        used_at = clock_;
        toy_top();
    }
    else if (!on && cam != CAM_OFF) { if (cam != CAM_NONE) snap_quick_close(); cam = CAM_OFF; }
}

static void lent(void)                  // the card goes to the PC, or comes back
{
    if (shut == !toy_card()) return;
    shut = !shut;
    sensor(false);
    give_back();
    *trouble = 0;
    wanted = eye_to;
    toy_top();
}

static void dark(void)                  // the lid is shut: the camera sleeps
{
    sensor(false);
    give_back();
    wanted = eye_to;
}

static void sensor_frame(void)
{
    if (cam == CAM_NONE || cam == CAM_OFF)
    {
        if (cam == CAM_NONE && eye > .3f && clock_ - view_at > 50) { view_at = clock_; look_through(utext_fb(TOP), true); }
        return;
    }
    const bool took = taking;                           // the tick itself answers with saved(NULL) when the camera fails
    const int was = cam;
    int s = snap_quick_tick();
    // The large picture comes faster than it can wait: the lists of a 3D scene on the same bus make it
    // overflow. So the last picture stands still until it is in, about a fifth of a second.
    for (int i = 0; i < 90 && s == SNAP_TAKES && camera_state() == CAMERA_SHOOTS; i++)
    {
        pump();
        swiWaitForVBlank();
        if (!toy_card()) return;                        // the tick would write the photo
        s = snap_quick_tick();
    }
    if (s == SNAP_FAILED || s == SNAP_OFF)
    {
        failure();
        snap_quick_close();
        cam = CAM_NONE;
        // What was to be taken is taken from the player's own screen instead.
        if (took) { taking = false; shoot_at = clock_ + 1; }
        toy_top();
        return;
    }
    cam = s == SNAP_READY ? CAM_LIVE : s == SNAP_TAKES ? CAM_TAKES : s == SNAP_ASLEEP ? CAM_SLEEPS : CAM_STARTS;
    if (cam != was) toy_top();
    // A few pictures a second are enough behind such a small piece of plastic.
    const uint16_t *v = snap_quick_view();
    if (v && (clock_ - view_at > 34 || clock_ < view_at) && (eye > .2f || taking || cam == CAM_LIVE))
    {
        const bool shown = eye > .2f;
        if (!shown && clock_ - view_at < 110) return;
        view_at = clock_;
        look_through(v, false);
    }
    if (!eye_to && !taking && shoot_at < 0 && clock_ - used_at > (wound ? IDLE : 240 * 6)) sensor(false);
}

static void take_photo(void)            // some pictures after the click, so that it is heard and seen first
{
    shoot_at = -1;
    if (cam == CAM_OFF) sensor(true);
    if (cam != CAM_NONE)
    {
        taking = snap_quick_shoot(FILM_NONE, saved);
        if (!taking) saved(NULL);
        toy_top();
        return;
    }
    if (!toy_card()) { taking = true; give_back(); toy_no_card(); return; }
    char name[64] = "";
    look_through(utext_fb(TOP), true);
    const bool ok = studio_screenshot(now(), name, sizeof(name));
    saved(ok ? name : NULL);
}

// ---- Opening and leaving

static void home(void)                  // seen from above; its lines of writing are level, or they cannot be read
{
    if (front_) { b.home = rot_rest(23, -11); return; }
    const rot_t r = rot_rest(6, -4), half = rot_axis(1, 180);
    b.home = rot_mul(&r, &half);
}

static void tie(int32_t a[3], int32_t c[3], mt *m)
{
    *m = camera_mt();
    static const float at[2][3] = {{CAMERA_WIDE / 2 + .30f, 2.10f, 0}, {CAMERA_WIDE / 2 + .30f, 1.72f, 0}};
    for (int i = 0; i < 2; i++)
        for (int r = 0; r < 3; r++)
            (i ? c : a)[r] = (int32_t)(m->m[r][0] * at[i][0] + m->m[r][1] * at[i][1]) + m->m[r][3];
}

static void enter(void)
{
    front_ = true;
    home();
    body_set(&b, b.home);
    b.r = b.home;
    clock_ = quiet_until = 0;
    if (keep.version != 1) keep = (typeof(keep)){.version = 1, .left = FILM};
    if (keep.left > FILM || !keep.left) keep.left = FILM;
    left = keep.left;
    wound = keep.wound == 1;
    wind = wound ? TURN : (keep.wind < TEETH ? keep.wind : 0) * TOOTH;
    wheel = wind;
    want = wheel_w = press_ = key_ = volts = lamp = eye = dip = dip_v = print_in = 0;
    drive = rewinding = flash = burst = blade = tone_at = tone_side = lit_until = 0;
    finger = key_finger = turning = wheel_held = clicked = eye_to = taking = failed_once = wanted = lowering = false;
    let_go_at = shoot_at = saved_at = -1;
    used_at = 0;
    view_at = -1000;
    cam = CAM_OFF;
    shut = !toy_card();
    *trouble = 0;
    battery = (loose_t){{0}, {0}};
    view = memalign(32, VIEW_W * VIEW_H * 2);
    print_ = memalign(32, PRINT_W * PRINT_H * 2);
    if (view) for (int i = 0; i < VIEW_W * VIEW_H; i++) view[i] = RGB15(2, 2, 3) | 0x8000;
    view_new = 3;
    print_new = print_wait = 0;
    print_changed = false;
    record_load();
    if (has_print) print_in = 1;
    for (int i = 0; i < 2; i++) flash_word[i] = pack.list[camera_flash_lit[i]] & 0xFFFF;
    lamp_word = pack.list[camera_lamp_lit[0]] & 0xFFFF;
    mt m;
    int32_t a[3], c[3];
    tie(a, c, &m);
    cord_reset(&cord, a, c);
    snd(S_CARD, .6f, 1, 0);
}

static void leave(void)
{
    sensor(false);
    give_back();
    remember();
    record_save();
    toy_changed();
    free(view);
    free(print_);
    view = print_ = NULL;
}

// ---- What the hand does

static void nod(int axis, float speed) { if (eye < .5f) body_nod(&b, axis, speed); dip_v += speed * .6f; }

static void to_eye(bool to)
{
    if (eye_to == to) return;
    eye_to = to;
    drive = 0;
    wheel_held = finger = turning = false;
    snd(S_CARD, .55f, to ? 1.05f : .95f, 0);
    if (to) wanted = true;
    used_at = clock_;
    toy_top();
}

static void flash_key(void)
{
    key_finger = true;
    let_go_at = clock_ + 26;
    snd(S_FLASH_KEY, .8f, 1, .3f);
    nod(0, .5f);
    if (flash == FLASH_OFF) { flash = FLASH_LOADS; tone_at = 0; }
    else { flash = FLASH_OFF; }
    toy_top();
}

static void look_at_photos(void)
{
    if (!toy_card()) { toy_no_card(); return; }
    browse_kind(NOTE_PHOTO);
    toy_go(STUDIO_BROWSE, NULL);
}

static bool near_to(const mt *m, float x, float y, float z, int px, int py, float r)
{
    float sx, sy;
    gx_where(m, x, y, z, &sx, &sy);
    return (px - sx) * (px - sx) + (py - sy) * (py - sy) < r * r;
}

enum { EYE_X = 226, BUTTON_Y = 62, LAMP_Y = 102, WHEEL_Y = 146 };       // beside the finder, for the fingers

static void pen(int what, int x, int y)
{
    if (what == PEN_ON)
    {
        touch_x = was_x = x;
        touch_y = y;
        moved = lowering = false;
        if (eye > .5f || eye_to)
        {
            if (eye < .9f) return;
            if (x >= 198 && y < 86) finger = true;
            else if (x >= 198 && y < 118) flash_key();
            else if (x >= 198) wheel_held = true;
            else lowering = true;
            return;
        }
        const mt m = camera_mt();
        const bool above = b.r.m[7] > .10f, ahead = b.r.m[8] > .15f;
        if (has_print && print_in > .9f)
        {
            const mt one = mt_one;
            if (near_to(&one, PRINT_X, PRINT_Y, PRINT_Z, x, y, 22)) { snd(S_PRINT, .7f, 1, -.4f); look_at_photos(); return; }
        }
        if (above && near_to(&m, CAMERA_SX, CAMERA_HIGH / 2 + .2f, CAMERA_SZ, x, y, 14)) { finger = true; return; }
        if ((above || b.r.m[8] < 0) && near_to(&m, CAMERA_WX, CAMERA_WY, CAMERA_WZ, x, y, 21)) { wheel_held = true; want = 0; return; }
        if (ahead && near_to(&m, CAMERA_KX, CAMERA_KY, CAMERA_FACE, x, y, 13)) { flash_key(); return; }
        if (near_to(&m, CAMERA_VX, CAMERA_VY, ahead ? CAMERA_FACE : -CAMERA_FACE, x, y, 14) && fabsf(b.r.m[8]) > .3f) { to_eye(true); return; }
        turning = true;
        body_down(&b, x, y);
        return;
    }
    if (abs(x - touch_x) + abs(y - touch_y) > 6) moved = true;
    if (what == PEN_GO)
    {
        if (wheel_held)
        {
            // Seen from the front the thumb behind it goes to the left, from the back and at the eye to the right.
            const int d = x - was_x;
            bool on = eye > .5f || b.r.m[0] < 0 ? d > 0 : d < 0;
            if (eye < .5f && b.r.m[0] > 0 && d > 0)
            {
                const mt m = camera_mt();
                float sx, sy;
                gx_where(&m, CAMERA_WX, CAMERA_WY, CAMERA_WZ, &sx, &sy);
                on = y > sy + 4;                        // round its near edge
            }
            if (on) want = clampf(want + abs(d) * .058f, 0, .7f);
            was_x = x;
        }
        else if (turning) body_move(&b, x, y);
        else if (lowering && y - touch_y > 30) { lowering = false; to_eye(false); }
        return;
    }
    if (turning) body_up(&b);
    finger = wheel_held = turning = lowering = false;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    if (eye < .5f && !eye_to) body_tilt(&b, held);
    else if (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) flash_key();
    if (down & KEY_A) finger = true;
    if (up & KEY_A) finger = false;
    if (down & KEY_X) drive = wound ? 1 : 8;            // a stroke of the thumb; held it goes on
    if ((held & KEY_X) && !wound && drive < 2) drive = 2;
    if (down & KEY_Y) to_eye(!eye_to);
}

// ---- 240 times a second

static void shutter(void)
{
    clicked = true;
    toy_read();
    if (!wound || rewinding)                            // nothing is behind it: a dull end of the way
    {
        snd(S_PRESS, .85f, 1, -.1f);
        nod(0, .6f);
        return;
    }
    snd(S_SHUTTER, 1, 1, 0);
    nod(0, .9f);
    blade = 3;
    wound = false;
    wind = 0;
    if (left) left--;
    if (flash == FLASH_READY)
    {
        snd(S_FLASH, .9f, 1, .2f);
        burst = 2;
        flash = FLASH_OFF;
        volts = .15f;
        lamp = 0;
    }
    shoot_at = clock_ + 30;
    used_at = clock_;
    if (!left) rewinding = REWIND + 170;
    toy_changed();
    toy_top();
}

static void button_step(void)
{
    if (!finger && !key_finger && press_ < .01f && key_ < .01f) return;
    const float to = finger ? 1 : 0;
    press_ += (to - press_) * (finger ? .16f : .22f);
    if (!clicked && press_ > .72f) shutter();
    if (clicked && press_ < .35f) { clicked = false; snd(S_RELEASE, .6f, 1, -.1f); }
    if (key_finger && clock_ > let_go_at) { key_finger = false; snd(S_RELEASE, .35f, 1.15f, .3f); }
    key_ += ((key_finger ? 1 : 0) - key_) * .2f;
}

static void wheel_step(void)
{
    if (rewinding)
    {
        if (rewinding < REWIND) wheel -= .05f * clampf(rewinding / 90.f, .1f, 1);
        want = 0;
        drive = 0;
        return;
    }
    if (drive && want < .06f) want += .024f;
    if (wound)
    {
        // The lock holds: a little play, then nothing.
        if (want > .22f && clock_ > quiet_until) { snd(S_KNOCK, .7f, 1, -.3f); nod(1, -1.2f); quiet_until = clock_ + 70; want = 0; drive = 0; }
        if (!wheel_held && !drive) want *= .9f;
        wheel_w += ((want > .05f ? .05f : want) - wheel_w) * .3f;
        return;
    }
    if (want < .002f) { want = 0; wheel_w *= .9f; return; }
    const int tooth = (int)(wind / TOOTH + 1e-3f);
    const float part_ = wind / TOOTH - tooth, limit = part_ > .7f ? .015f : .042f, d = want < limit ? want : limit;
    want -= d;
    wind += d;
    wheel += d;
    wheel_w = 0;
    const int now_ = (int)(wind / TOOTH + 1e-3f);
    if (now_ == tooth) return;
    if (drive) drive--;
    used_at = clock_;
    snd(S_RATCHET, .62f + (now_ & 1) * .06f, .97f + now_ * .003f, -.25f);
    nod(1, -.10f);
    if (tooth < 3 && cam == CAM_OFF) wanted = true;     // so that it sees when the button is pressed
    if (now_ >= TEETH)
    {
        wind = TURN;
        wound = true;
        want = 0;
        drive = 0;
        snd(S_LOCK, .95f, 1, -.25f);
        nod(1, -1.1f);
        toy_changed();
        toy_top();
    }
}

static void film_step(void)
{
    if (!rewinding) return;
    rewinding--;
    if (rewinding == REWIND || rewinding == REWIND - 1) nod(1, .8f);
    if (rewinding < REWIND && rewinding > 60 && !(rewinding % 7)) nod(2, rewinding % 14 ? .12f : -.12f);
    if (rewinding == 60) { snd(S_REWIND_END, 1, 1, -.2f); nod(1, -1.0f); }
    if (rewinding == 0)
    {
        left = FILM;
        wound = false;
        wind = 0;
        snd(S_CARD, .7f, 1.1f, 0);
        toy_changed();
        toy_top();
    }
}

static void flash_step(void)
{
    if (flash == FLASH_OFF && !tone_at && volts < .01f && lamp < .01f) { lamp = 0; return; }
    const float full = flash == FLASH_LOADS || flash == FLASH_READY ? 1.05f : 0;
    volts += (full - volts) * (full > 0 ? DT / .95f : DT / 6);
    if (flash == FLASH_LOADS && volts > .955f) { flash = FLASH_READY; lit_until = clock_ + FULL; toy_top(); }
    if (flash == FLASH_READY && clock_ > lit_until) { flash = FLASH_OFF; toy_top(); }
    const float glow = flash == FLASH_OFF ? 0 : clampf((volts - .84f) * 8, 0, 1) * (flash == FLASH_READY ? 1 : .55f + .45f * (clock_ >> 3 & 1));
    lamp += (glow - lamp) * .12f;
    // The oscillator: its tone climbs with the voltage and becomes faint when it is full. Two tones take
    // turns, as the circuit cannot bend one without a rattle.
    if (flash == FLASH_OFF) { if (tone_at) { snd_tone(0, 0, 0); snd_tone(1, 0, 0); tone_at = 0; } return; }
    if (--tone_at > 0) return;
    tone_at = 19;
    const float loud = flash == FLASH_READY ? .05f - (float)(clock_ - (lit_until - FULL)) * .00004f : .11f;
    snd_tone(tone_side, 0, 0);
    tone_side ^= 1;
    if (loud > .012f) snd_tone(tone_side, 2300 + 5600 * volts * volts, loud);
}

static void step(void)
{
    clock_++;
    if (eye < .5f) body_step(&b);
    if (eye_to ? eye < 1 : eye > 0) eye = clampf(eye + (eye_to ? DT : -DT) * 1.9f, 0, 1);
    button_step();
    wheel_step();
    film_step();
    flash_step();
    if (eye > .5f) { dip_v += (-dip * 420 - dip_v * 16) * DT; dip += dip_v * DT; }
    else dip = dip_v = 0;
    if (has_print && eye < .1f && !print_wait && print_in < 1)
    {
        if (print_in == 0) snd(S_PRINT, .7f, 1, -.5f);
        print_in += DT * 2.6f;
        if (print_in >= 1) { print_in = 1; snd(S_PRINT, .3f, .8f, -.5f); }
    }
    if (clock_ & 3) return;
    if (eye < .3f)
    {
        mt m;
        int32_t a[3], c[3];
        static const int32_t half[3] = {(int32_t)((CAMERA_WIDE / 2 + .1f) * 4096), (int32_t)((CAMERA_HIGH / 2 + .1f) * 4096), (int32_t)((CAMERA_DEEP / 2 + .15f) * 4096)};
        tie(a, c, &m);
        const int32_t hard = cord_step(&cord, a, c, m.m, half);
        if (hard > 900 && clock_ > quiet_until) { snd(S_CORD, clampf(hard * .00016f, .08f, .6f), 1, .5f); quiet_until = clock_ + 22; }
    }
    if (b.jolt > .3f && eye < .5f)                      // the battery and the cartridge have a little play
    {
        static const float room[3] = {.10f, .07f, .05f};
        const float k = loose_step(&battery, b.pull, room, .25f, 4 * DT);
        if (k > 26 && clock_ > quiet_until) { snd(S_RATTLE, clampf((k - 20) * .008f, .06f, .9f), .95f, battery.v[0] > 0 ? -.3f : .3f); quiet_until = clock_ + 12; }
    }
}

static void frame(void)
{
    snd_loop(0, S_REWIND, rewinding && rewinding < REWIND && rewinding > 60 ? .8f : 0, 1);
    if (blade) blade--;
    lent();
    if (wanted) { wanted = false; sensor(true); }
    sensor_frame();
    if (shoot_at >= 0 && clock_ >= shoot_at) take_photo();
}

static void vblank(void)
{
    if (!view || !print_) return;
    enum { HALF = VIEW_W * VIEW_H };                    // bytes of half the picture
    if ((view_new & 1) && gx_live(CAMERA_VIEW_AT, view, HALF)) view_new &= ~1;
    if (!(view_new & 1) && (view_new & 2) && gx_live(CAMERA_VIEW_AT + HALF, view + HALF / 2, HALF)) view_new &= ~2;
    else if (print_new && gx_live(CAMERA_SMALL_AT, print_, PRINT_W * PRINT_H * 2)) print_new = print_wait = 0;
}

// ---- The picture

static void shade_at(float x, float y, float z, float w, float h, float tilt)
{
    mt m = mt_move(x, y, z);
    m = then(&m, mt_turn(0, tilt));
    m = then(&m, mt_scale(w, h, 1));
    piece(&m, CAMERA_SHADOW);
}

static void sheet_of(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow, float w, float h)
{
    gx_plain(m, attr, rgb, glow);
    gx_strip(QUADS);
    nrm(0, 0, 1);
    vtx(-w / 2, -h / 2, 0);
    vtx(w / 2, -h / 2, 0);
    vtx(w / 2, h / 2, 0);
    vtx(-w / 2, h / 2, 0);
    gx_done();
}

static void picture(const mt *m, uint32_t attr, uint32_t tex, uint32_t pal, float w, float h, float u0, float v0, float u1, float v1, uint16_t glow)
{
    gx_image(m, attr, RGB15(31, 31, 31), glow, tex, pal);
    gx_strip(QUADS);
    nrm(0, 0, 1);
    texel(u0, v1);
    vtx(-w / 2, -h / 2, 0);
    texel(u1, v1);
    vtx(w / 2, -h / 2, 0);
    texel(u1, v0);
    vtx(w / 2, h / 2, 0);
    texel(u0, v0);
    vtx(-w / 2, h / 2, 0);
    gx_done();
}

static float cell(void)                 // which number stands below the window
{
    if (rewinding) return rewinding > REWIND ? FILM : rewinding < 60 ? 0 : FILM * (rewinding - 60) / (float)(REWIND - 60);
    return FILM - left + (wound ? 1 : wind / TURN);
}

static void draw_dial(const mt *body)
{
    const float at = clampf(cell(), 0, 28);
    const int low = at > 14;
    const float u = (at - low * 14) * CAMERA_CELL, over = u + CAMERA_CELL - 255;
    mt m = then(body, mt_move(CAMERA_NX, CAMERA_HIGH / 2 + .125f, CAMERA_NZ));
    m = then(&m, mt_turn(0, -90));
    picture(&m, SOLID, CAMERA_DIAL_TEX, CAMERA_DIAL_TPAL, 1.36f, .94f, u - (over > 0 ? over : 0), low * 16 + 1.5f, u + CAMERA_CELL - (over > 0 ? over : 0), low * 16 + 14.5f, RGB15(5, 5, 5));
    m = then(&m, mt_move(0, 0, .03f));
    piece(&m, CAMERA_SLIT);
}

static void draw_cord(void)
{
    // A flat band, a little darker below: its width lies across its way.
    gx_plain(&mt_one, BOTH, RGB15(27, 9, 8), RGB15(4, 1, 1));
    gx_strip(QUAD_STRIP);
    for (int i = 0; i < CORD; i++)
    {
        const int32_t *p = cord.p[i ? i - 1 : 0], *q = cord.p[i < CORD - 1 ? i + 1 : i];
        const float dx = (q[0] - p[0]) / 4096.f, dy = (q[1] - p[1]) / 4096.f, l = sqrtf(dx * dx + dy * dy) + .02f, nx = -dy / l, ny = dx / l, w = .10f;
        const float x = cord.p[i][0] / 4096.f, y = cord.p[i][1] / 4096.f, z = cord.p[i][2] / 4096.f;
        nrm(nx * .7f, ny * .7f, .7f);
        vtx(x + nx * w, y + ny * w, z);
        nrm(-nx * .7f, -ny * .7f, .7f);
        vtx(x - nx * w, y - ny * w, z);
    }
    gx_done();
}

static void lights(void)                // of the lamp and of the flash
{
    const int k = (int)(lamp * 31);
    word(camera_lamp_lit[0], lamp_word | (uint32_t)RGB15(k, k * 17 / 31, k * 3 / 31) << 16);
    for (int i = 0; i < 2; i++) word(camera_flash_lit[i], flash_word[i] | (burst ? RGB15(31, 31, 31) : 0u) << 16);
}

static void draw_camera(float u)
{
    const mt m = camera_mt();
    if (u < .2f) shade_at(b.at[0] + .3f, -3.1f, -1.2f, 15.5f, 7.f, -68);
    lights();
    piece(&m, CAMERA_BODY);
    piece(&m, CAMERA_GLASS);
    if (blade)                                          // light falls through for a moment
    {
        const mt q = then(&m, mt_move(CAMERA_LX, CAMERA_LY, CAMERA_FACE + .38f));
        sheet_of(&q, SOLID, RGB15(28, 28, 26), RGB15(20, 20, 18), .34f, .34f);
    }
    piece(&m, CAMERA_FLASH);
    mt q = then(&m, mt_move(CAMERA_KX, CAMERA_KY, CAMERA_FACE - key_ * .15f));
    piece(&q, CAMERA_KEY);
    q = then(&m, mt_move(CAMERA_SX, CAMERA_HIGH / 2 + .1f - press_ * .19f, CAMERA_SZ));
    piece(&q, CAMERA_BUTTON);
    q = then(&m, mt_move(CAMERA_WX, CAMERA_WY, CAMERA_WZ));
    q = then(&q, mt_turn(1, -(wheel + wheel_w) * 57.2958f));
    piece(&q, CAMERA_WHEEL);
    q = then(&m, mt_move(CAMERA_PX, CAMERA_HIGH / 2, CAMERA_PZ));
    piece(&q, CAMERA_LAMP);
    draw_dial(&m);
    if (u < .6f) draw_cord();
    if (burst && b.r.m[8] > 0)
        for (int i = 0; i < 3; i++)                     // the air around it
        {
            q = then(&m, mt_move(CAMERA_FX, CAMERA_FY, CAMERA_FACE + .5f + i * .1f));
            gx_plain(&q, GLASSY(burst == 2 ? 13 : 6, 50 + i), RGB15(31, 31, 31), RGB15(31, 31, 31));
            gx_strip(TRIANGLES);
            nrm(0, 0, 1);
            for (int k = 0; k < 8; k++)
            {
                const float a = k * .7854f + i * .26f, r = 2.1f + i * 1.7f;
                vtx(0, 0, 0);
                vtx(cosf(a) * r, sinf(a) * r * .8f, 0);
                vtx(cosf(a + .7854f) * r, sinf(a + .7854f) * r * .8f, 0);
            }
            gx_done();
        }
}

static void draw_print(void)
{
    if (!has_print || print_in <= .01f) return;
    const float e = ease(print_in), x = PRINT_X - (1 - e) * 4;
    shade_at(x + .15f, PRINT_Y - .12f, PRINT_Z - .1f, 3.6f, 3.1f, -52);
    mt m = mt_move(x, PRINT_Y, PRINT_Z);
    m = then(&m, mt_turn(0, -46));
    m = then(&m, mt_turn(2, 9 + (1 - e) * 30));
    sheet_of(&m, SOLID, RGB15(30, 30, 29), RGB15(3, 3, 3), 2.74f, 2.14f);
    m = then(&m, mt_move(0, 0, .03f));
    picture(&m, SOLID, CAMERA_SMALL_TEX, CAMERA_SMALL_TPAL, 2.48f, 1.86f, 0, 0, PRINT_W, PRINT_H, RGB15(5, 5, 5));
}

// Places beside the finder are given in dots of the display.
static mt at_dot(float x, float y, float z) { const float k = (26 - z) / 26 / 16; return mt_move((x - 128) * k, (107.5f - y) * k, z); }

static void draw_eye(void)
{
    enum { X0 = 10, X1 = 194, Y0 = 34, Y1 = 172 };
    const float dx = wheel_held || drive ? (wind / TOOTH - (int)(wind / TOOTH)) * .8f : 0, dy = dip * 26;
    mt m = at_dot((X0 + X1) / 2 + dx, (Y0 + Y1) / 2 + dy, 0);
    picture(&m, SOLID, CAMERA_VIEW_TEX, CAMERA_VIEW_TPAL, 11.7f, 8.8f, 0, 0, VIEW_W, VIEW_H, burst ? RGB15(24, 24, 24) : RGB15(7, 7, 7));
    // Bright lines show what will be on the picture; they hang in the glass.
    const mt l = at_dot((X0 + X1) / 2, (Y0 + Y1) / 2, .2f);
    gx_plain(&l, GLASSY(17, 20), RGB15(31, 30, 24), RGB15(14, 13, 9));
    gx_strip(QUADS);
    nrm(0, 0, 1);
    for (int i = 0; i < 8; i++)
    {
        const float sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1, w = i & 4 ? .06f : .8f, h = i & 4 ? .7f : .06f;
        const float x = sx * 4.75f - (sx > 0 ? w : 0), y = sy * 3.45f - (sy > 0 ? h : 0);
        vtx(x, y, 0);
        vtx(x + w, y, 0);
        vtx(x + w, y + h, 0);
        vtx(x, y + h, 0);
    }
    gx_done();
    m = at_dot((X0 + X1) / 2, (Y0 + Y1) / 2, .4f);
    gx_image(&m, 2u << 6 | 31u << 16 | 21u << 24 | 1u << 13, RGB15(31, 31, 31), 0, CAMERA_TUNNEL_TEX, CAMERA_TUNNEL_TPAL);
    gx_strip(QUADS);
    static const float tw = 5.98f, th = 4.5f;
    texel(0, 64); vtx(-tw, -th, 0);
    texel(64, 64); vtx(tw, -th, 0);
    texel(64, 0); vtx(tw, th, 0);
    texel(0, 0); vtx(-tw, th, 0);
    gx_done();
    // The back of the camera, much too near to be sharp.
    m = at_dot(128, 107.5f, 0);
    gx_plain(&m, SOLID, RGB15(4, 4, 5), RGB15(1, 1, 1));
    gx_strip(QUADS);
    static const float px_[4][4] = {{-8.2f, 4.55f, 8.2f, 5.6f}, {-8.2f, -5.6f, 8.2f, -4.02f}, {-8.2f, -4.02f, -7.4f, 4.55f}, {4.12f, -4.02f, 8.2f, 4.55f}};
    static const float lean[4][2] = {{0, -.35f}, {0, .45f}, {.45f, 0}, {-.2f, .1f}};
    for (int i = 0; i < 4; i++)
    {
        const float *r = px_[i];
        nrm(lean[i][0], lean[i][1], .85f);
        vtx(r[0], r[1], .5f);
        vtx(r[2], r[1], .5f);
        nrm(lean[i][0] * .3f, lean[i][1] * .3f, .95f);
        vtx(r[2], r[3], .5f);
        vtx(r[0], r[3], .5f);
    }
    gx_done();
    // What the right hand has under its fingers.
    lights();
    const float shake = dip * 40;
    m = at_dot(EYE_X, BUTTON_Y + press_ * 3 + shake, 9.6f);
    m = then(&m, mt_turn(0, 38));
    piece(&m, CAMERA_BUTTON);
    m = at_dot(EYE_X, LAMP_Y + shake, 10.4f);
    m = then(&m, mt_turn(0, 60));
    piece(&m, CAMERA_LAMP);
    m = at_dot(EYE_X, WHEEL_Y + shake, 9.4f);
    m = then(&m, mt_turn(0, 16));
    m = then(&m, mt_turn(1, (wheel + wheel_w) * 57.2958f));
    piece(&m, CAMERA_WHEEL);
}

static void veil(uint16_t rgb, int alpha, int id)       // over everything: the flash, or the dark while it comes to the eye
{
    if (alpha < 1) return;
    const mt m = mt_move(0, .4f, 10.7f);
    sheet_of(&m, GLASSY(alpha > 31 ? 31 : alpha, id), rgb, rgb, 11, 9);
}

static void draw(void)
{
    gx_begin(26, 0, 0);
    const float u = eye / .55f;
    if (eye < .55f)
    {
        draw_print();
        draw_camera(u);
        veil(RGB15(1, 1, 2), (int)((u - .55f) * 72), 60);
    }
    else
    {
        draw_eye();
        veil(RGB15(1, 1, 2), (int)((.95f - eye) * 85), 60);
    }
    if (burst) { veil(RGB15(31, 31, 31), burst == 2 ? 15 : 7, 61); burst--; }
}

// ---- The upper sheet

static void top(bool all)
{
    const uint16_t band = blend(T->panel, T->text, 190), hole = T->panel;
    const int tooth = rewinding ? rewinding / 8 % 8 : (int)(wind / TOOTH + .01f) % 8;
    char n[8];
    snprintf(n, sizeof(n), "%d", left);
    if (area(0, 16, 122, 66, 40, left | tooth << 5 | wound << 9 | (rewinding > 0) << 10 | T->accent << 12, all))
    {
        for (int y = 122; y < 162; y++) line2(16, y, 81, y, band);
        for (int x = -8; x < 72; x += 8)                // the holes run along as it is wound
            for (int y = 0; y < 4; y++)
            {
                const int a = 16 + x + tooth, e = a + 3;
                if (e < 17 || a > 80) continue;
                line2(a < 16 ? 16 : a, 124 + y, e > 81 ? 81 : e, 124 + y, hole);
                line2(a < 16 ? 16 : a, 156 + y, e > 81 ? 81 : e, 156 + y, hole);
            }
        for (int y = 131; y < 153; y++) line2(28, y, 69, y, wound ? T->accent : blend(T->panel, T->text, 60));
        label16(TOP, 28, 134, 42, rewinding ? "..." : n, wound ? T->panel : T->text, CENTER);
    }
    char s[64], u[64] = "", v[64] = "", w[112] = "";
    uint16_t ink = T->sub;
    if (rewinding) snprintf(s, sizeof(s), "%s", TX("스물일곱 장을 다 찍었어요", "All 27 are taken"));
    else snprintf(s, sizeof(s), TX("남은 필름 %d장", "%d pictures left"), left);
    if (rewinding) snprintf(u, sizeof(u), "%s", TX("필름을 되감고 새로 넣어요", "Rewinding, then a new film"));
    else if (wound) snprintf(u, sizeof(u), "%s", TX("다 감겼어요, 찍어도 돼요", "Wound, ready to shoot"));
    else if (wind > 0) snprintf(u, sizeof(u), TX("감는 중, %d칸 남았어요", "Winding, %d teeth to go"), TEETH - (int)(wind / TOOTH + .01f));
    else snprintf(u, sizeof(u), "%s", TX("톱니를 감아 주세요", "Wind the wheel"));
    if (flash == FLASH_READY) { snprintf(v, sizeof(v), "%s", TX("플래시 준비", "Flash ready")); ink = T->accent; }
    else if (flash == FLASH_LOADS) snprintf(v, sizeof(v), "%s", TX("플래시 충전 중", "Flash is charging"));
    else snprintf(v, sizeof(v), "%s", TX("플래시 꺼짐", "Flash is off"));
    if (shut) snprintf(w, sizeof(w), "%s", TX("PC에 이어진 동안은 사진이 남지 않아요", "While on the PC no photo is kept"));
    else if (taking || shoot_at >= 0) snprintf(w, sizeof(w), "%s", TX("사진을 서랍에 넣는 중", "Putting the photo into the drawer"));
    else if (saved_at >= 0 && failed_once) snprintf(w, sizeof(w), "%s %s", TX("사진을 저장하지 못했어요", "The photo could not be saved"), trouble);
    else if (cam == CAM_NONE && saved_at < 0) snprintf(w, sizeof(w), TX("카메라 없이 윗화면을 찍어요 %s", "Takes the screen above %s"), trouble);
    else if (cam == CAM_NONE && saved_at >= 0 && clock_ - saved_at < 240 * 12) snprintf(w, sizeof(w), "%s %s", TX("카메라 대신 윗화면을 넣었어요", "Took the screen above instead"), trouble);
    else if (saved_at >= 0 && clock_ - saved_at < 240 * 12) snprintf(w, sizeof(w), "%s", TX("서랍의 사진에 넣었어요", "It is with the drawer's photos"));
    else if (cam == CAM_NONE) snprintf(w, sizeof(w), "%s", TX("카메라 없이 윗화면을 찍어요", "Without a camera it takes this screen"));
    else if (eye_to) snprintf(w, sizeof(w), "%s", cam == CAM_STARTS ? TX("카메라가 켜지고 있어요", "The camera is starting") : TX("쓸어내리면 눈에서 내려요", "Stroke down to lower it"));
    else if (has_print) snprintf(w, sizeof(w), "%s", TX("왼쪽 사진을 누르면 서랍이 열려요", "Tap the print to see all photos"));
    row(1, 90, 122, 150, s, T->text, LEFT);
    row(2, 90, 136, 150, u, T->sub, LEFT);
    row(3, 90, 150, 150, v, ink, LEFT);
    row(4, 16, 167, 224, w, T->sub, LEFT);
}

static int menu(const char *items[3])
{
    items[0] = flash == FLASH_OFF ? TX("플래시 충전", "Charge the flash") : TX("플래시 끄기", "Flash off");
    if (eye_to) items[1] = cam == CAM_NONE ? TX("눈에서 내리기", "Lower it") : TX("앞뒤 카메라 바꾸기", "The other camera");
    else items[1] = front_ ? TX("뒷면 보기", "See its back") : TX("앞면 보기", "See its front");
    items[2] = TX("찍은 사진 보기", "The photos taken");
    return 3;
}

static void chosen(int i)
{
    if (i == 0) flash_key();
    else if (i == 2) look_at_photos();
    else if (!eye_to) { front_ = !front_; home(); b.homing = true; snd(S_CARD, .5f, 1, 0); }
    else if (cam == CAM_NONE) to_eye(false);
    else { snap_quick_side(snap_quick_side(-1) == SNAP_INNER ? SNAP_OUTER : SNAP_INNER); cam = CAM_STARTS; toy_top(); }
}

static void taste(void) { for (int i = 0; i < 4; i++) snd_in(1 + i * 17, S_RATCHET, .7f, 1, -.2f); snd_in(76, S_LOCK, .9f, 1, -.2f); snd_in(150, S_SHUTTER, 1, 1, 0); }

static void forget(void)
{
    has_print = print_changed = false;
    if (toy_card() && !store_remove(record_path())) toast(TX("저장하지 못했어요", "Could not save"));
    taking = false;
    shoot_at = -1;
    leave();
    keep = (typeof(keep)){0};
    enter();
}

const toy_t toy_camera = {
    .id = "camera", .make = CAMERA_MAKE, .ko = "일회용 사진기", .en = "Film camera",
    .tip_ko = {"톱니 X|끝까지 밀어 감는다", "단추 A|찰칵, 번개는 플래시", "창 Y|눈에 대고 본다"},
    .tip_en = {"Wheel X|wind to the end", "Button A|click; bolt: flash", "Finder Y|to the eye"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .dark = dark, .save = &keep, .save_size = sizeof(keep)};
