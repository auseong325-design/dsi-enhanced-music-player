// Reading a QR code: the camera's view above, which looks for a code by
// itself a few times a second, and then what the code says and what to do
// with it. The finder is studio.twl/qr_read.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "scan.h"
#include "camera.h"
#include "desk.h"
#include "files.h"
#include "icons.h"
#include "snap.h"
#include "../../../studio.twl/qr.h"
#include "../../../studio.twl/qr_text.h"

enum { B_SIDE = 1, B_NOW, B_CARD, B_RETRY, B_SAVE, B_COPY, B_CODE, B_AGAIN, B_SECRET, B_UP, B_DOWN, B_HIDE };
enum { VX = 9, VY = 41, VW = 238, VH = 144, CUT_X = (CAMERA_W - VW) / 2, CUT_Y = (CAMERA_H - VH) / 2 };
enum { ROW = 16, SHEET_X = 16, SHEET_W = 226, SHEET_B = 182 };     // the text on the upper screen
enum { LOOKS, FOUND, SHOWS, CODE, PICKS };          // FOUND: the frame around it, for a moment
enum { SEARCH_MS = 180, STILL_MS = 3000, IDLE_MS = 6000, FOUND_MS = 500, GONE_MS = 1500 };

static struct {
    int state;
    uint8_t *still, *grey;          // 640 x 480 from the camera, or NULL; the view in grey
    uint16_t *small, *kept;         // what the upper screen shows of the view, and the one that is searched
    void *room;
    uint32_t views, searched, still_at, until;
    bool live, wants_still, still_asked, wants_side, failed, revealed;
    int seen;                       // searches in a row that saw the marks of a code
    uint32_t last, last_at;         // the code that was just shown, and when the camera saw it last
    bool same, large;               // it is still there; only the large picture could read it
    qr_code_t code;
    int x[4], y[4];                 // its corners in the view
    char text[QR_READ_TEXT], saved[128];
    said_t said;
    editor_t *ed;
} *s;
static bool going;                  // to another page, not a step back
static struct { uint32_t code; bool large; } left;      // what was on the screen then: not read again by itself on the way back

#ifdef MUSIC_UI_TEST
// On the host: camera.pgm in the working directory, 640 x 480, is what the camera sees.
bool scan_test_card(uint8_t *rgb, int x, int y, int w, int h)
{
    static uint8_t *card, none;
    static uint32_t looked;
    if (!looked || (!x && !y && ms() - looked > 300))
    {
        looked = ms() | 1;
        FILE *f = fopen("camera.pgm", "rb");
        none = !f;
        if (f)
        {
            if (!card) card = malloc(PICTURE_W * PICTURE_H);
            if (fseek(f, 15, SEEK_SET) || fread(card, 1, PICTURE_W * PICTURE_H, f) != PICTURE_W * PICTURE_H) none = 1;     // "P5\n640 480\n255\n"
            fclose(f);
        }
    }
    if (none) return false;
    rgb[0] = rgb[1] = rgb[2] = card[y * PICTURE_H / h * PICTURE_W + x * PICTURE_W / w];
    return true;
}
#endif

// ---------------------------------------------------------------------------

static void search_stop(void);
static void camera_on(void)
{
    search_stop();
    s->live = s->still_asked = s->wants_still = s->wants_side = s->same = false;
    s->seen = 0;
    s->still_at = ms() - IDLE_MS / 2;       // the first large picture comes sooner
    s->failed = !camera_start(snap_side(false));
}

static void looks(void)
{
    // The camera still looks at the code that was just read: once it is gone,
    // or with "Read now", it may be read again. The camera needs a moment first.
    s->last = s->text[0] ? hs(1, s->text) : 0;
    s->last_at = ms() + 4000;
    if (s->state == PICKS) pick_close();
    if (s->state == CODE) desk_qr(NULL);
    editor_free(s->ed);
    s->ed = NULL;
    memset(s->saved, 0, sizeof(s->saved));
    memset(&s->said, 0, sizeof(s->said));
    memset(s->text, 0, sizeof(s->text));
    s->state = LOOKS;
    set_focus(-1);
    if (!s->still) s->still = big_alloc(PICTURE_BYTES);
    camera_on();
    redraw_all();
}

static const char *const *labels(void)
{
    static const char *const ko[LINES] = {"이름", "전화", "이메일", "주소", "웹", "회사", "직함", "생일", "메모", "시작", "끝", "장소", "제목", "내용"},
                      *const en[LINES] = {"Name", "Phone", "Email", "Address", "Web", "Company", "Job", "Birthday", "Note", "From", "To", "Place", "Subject", "Message"};
    return language_en ? en : ko;
}

// The words of a network. The password only after a tap; `dots` stand for it.
static size_t network(char *out, size_t size, bool dots)
{
    const said_t *w = &s->said;
    const char *const safe = w->safety == WIFI_OPEN ? TX("없음", "None") : w->safety == WIFI_WEP ? "WEP" : w->safety == WIFI_WPA ? "WPA" : TX("회사용", "Enterprise");
    // On the screen its name stands above, in large letters.
    size_t n = dots ? 0 : snprintf(out, size, "%s: %s\n", TX("와이파이", "Wi-Fi"), w->name);
    n += snprintf(out + n, size - n, "%s: %s", TX("보안", "Security"), safe);
    if (w->hidden) n += snprintf(out + n, size - n, "\n%s", TX("이름을 숨긴 네트워크", "Hidden network"));
    if (w->secret[0] && (s->revealed || dots)) n += snprintf(out + n, size - n, "\n%s: %s", TX("암호", "Password"), s->revealed ? w->secret : "********");
    return n;
}

// What stands on the upper screen; without the dots, what is saved and copied.
static const char *words(size_t *n, bool dots)
{
    static char net[320];
    if (s->said.kind == SAID_WIFI) { *n = network(net, sizeof(net), dots); return net; }
    if (s->said.size) { *n = s->said.size; return s->said.sheet; }
    *n = strlen(s->text);
    return s->text;
}

static void write_sheet(void)
{
    size_t n;
    const char *t = words(&n, true);
    if (s->ed) { editor_set(s->ed, t, n); editor_seek(s->ed, 0); }
}

static void shows(void)
{
    search_stop();
    camera_stop();
    free(s->still);                 // the note, or a picture, may need the room
    s->still = NULL;
    s->state = SHOWS;
    s->revealed = false;
    toast(NULL);
    s->saved[0] = 0;
    // Bytes that are no text come as hexadecimal digits.
    if (s->code.binary) memset(&s->said, 0, sizeof(s->said));
    else said_read(&s->said, s->text, strlen(s->text), labels());
    s->ed = editor_new(QR_READ_TEXT + 64);
    if (s->ed) editor_wrap(s->ed, SHEET_W - 4);
    else toast(TX("메모리가 모자라요", "Not enough memory"));
    write_sheet();
    set_focus(-1);
    redraw_all();
}

static void read_picture(const char *path)
{
    bool opened;
    qr_code_t code = {0};
    if (s->state == PICKS)
    {
        // Straight to the LCD: a large photo takes seconds.
        panel(TOP, VX - 1, VY - 1, VW + 2, VH + 2);
        label(TOP, VX + 4, VY + 56, VW - 8, TX("읽는 중", "Reading"), T->text, CENTER);
        label(TOP, VX + 4, VY + 74, VW - 8, TX("B로 멈춤", "B stops"), T->sub, CENTER);
    }
    const qr_state_t is = scan_picture(path, &code, s->text, &opened);
    if (is == QR_READ)
    {
        if (s->state == PICKS) pick_close();
        s->code = code;
        shows();
        return;
    }
    s->text[0] = 0;
    redraw_all();
    if (is == QR_STOPPED) return;
    toast(!opened ? TX("열 수 없는 사진이에요", "Cannot open this picture") : is == QR_SEEN ? TX("흐려서 읽지 못했어요", "Too blurred to read") : TX("코드를 찾지 못했어요", "No code found"));
}

// ---------------------------------------------------------------------------
// The page

static void page_close(void)
{
    if (!s) return;
    search_stop();
    camera_stop();
    if (s->state == PICKS) pick_close();
    if (s->state == CODE) desk_qr(NULL);
    editor_free(s->ed);
    // A password does not stay in memory that others get.
    if (s->room) memset(s->room, 0, qr_read_room(PICTURE_W, PICTURE_H));
    memset(&s->said, 0, sizeof(s->said));
    memset(s->text, 0, sizeof(s->text));
    free(s->still); free(s->grey); free(s->small); free(s->kept); free(s->room);
    floor_free();
    free(s);
    s = NULL;
}

static bool page_open(const char *arg)
{
    going = false;
    snap_sounds(false);             // no shutter here
    if (!(s = calloc(1, sizeof(*s)))) return false;
    s->grey = malloc(CAMERA_W * CAMERA_H);
    s->small = malloc(VW * VH * 2);
    s->kept = malloc(VW * VH * 2);
    s->room = big_alloc(qr_read_room(PICTURE_W, PICTURE_H));
    if (!s->grey || !s->small || !s->kept || !s->room) { page_close(); return false; }
    if (arg) read_picture(arg);
    if (s->state != SHOWS)
    {
        looks();
        s->last = left.code;
        s->large = left.large;
    }
    left.code = 0;
    return true;
}

static bool page_leave(void)
{
    if (going) return true;
    if (s->state == CODE) { desk_qr(NULL); s->state = SHOWS; set_focus(-1); redraw_all(); return false; }
    if (s->state == SHOWS || s->state == PICKS) { looks(); return false; }
    return true;
}

// ---------------------------------------------------------------------------
// The search. It has a stack of its own and goes on for a few milliseconds a
// frame, when there is sound enough: the view moves on, no key is missed. It
// can be given up at every pause. Between its turns it sleeps: a wait for the
// SD card hands over to every thread, and a save with thirty such waits would
// take a fifth of a second longer.

enum { NO_SEARCH, IN_VIEW, IN_STILL };
static struct {
    int in;
    volatile bool done, quit;
    qr_state_t is;
} search;

// 4 pixels of 640 x 480 in 8 bytes, Y U Y V: every second byte.
static bool still_grey(bool (*pause)(void))
{
    const uint32_t *p = (const uint32_t *)s->still;
    uint32_t *o = (uint32_t *)s->still;
    for (int y = 0; y < PICTURE_H; y++)
    {
        for (int x = 0; x < PICTURE_W; x += 4, p += 2)
        {
            const uint32_t a = p[0] & 0xff00ff, b = p[1] & 0xff00ff;
            *o++ = ((a | a >> 8) & 0xffff) | (b | b >> 8) << 16;
        }
        if ((y & 63) == 63 && !pause()) return false;
    }
    return true;
}

static int search_run(void *pause_)
{
    bool (*pause)(void) = (bool (*)(void))pause_;
    if (!pause()) search.is = QR_STOPPED;           // the first turn, too, is the page's to give
    else if (search.in == IN_VIEW) search.is = qr_read(s->room, s->grey, CAMERA_W, CAMERA_H, &s->code, pause);
    else search.is = still_grey(pause) ? qr_read(s->room, s->still, PICTURE_W, PICTURE_H, &s->code, pause) : QR_STOPPED;
    search.done = true;
    return 0;
}

#ifndef MUSIC_UI_TEST
enum { STACK = 8 * 1024, SLICE = BUS_CLOCK / 1000 * 6 };      // with the piece that is under way: up to 12 ms
static uint64_t *stack;
static uint32_t slice;
static bool first;
static cosema_t turns;

static bool rest(void)
{
    if (!search.quit && (first || cpuGetTiming() - slice >= SLICE)) { first = false; cosema_wait(&turns); }
    return !search.quit;
}

static void turn(void) { if (!turns) cosema_signal(&turns); }

static void search_stop(void)
{
    // The next pause ends it, a few milliseconds from here.
    search.quit = true;
    while (search.in && !search.done) { turn(); cothread_yield(); }
    search.in = NO_SEARCH;
    free(stack);
    stack = NULL;
}

static void search_start(int in)
{
    search_stop();
    if (!(stack = malloc(STACK))) return;
    search.done = search.quit = false;
    first = true;
    turns = 0;
    search.in = in;
    if (cothread_create_manual(search_run, (void *)rest, stack, STACK, COTHREAD_DETACHED) < 0) search.in = NO_SEARCH;
}

static void search_on(void)
{
    if (!player_ready()) return;
    slice = cpuGetTiming();
    turn();
    cothread_yield();
}
#else
static bool rest(void) { return true; }
static void search_stop(void) { search.in = NO_SEARCH; }
static void search_start(int in) { search.in = in; search.done = false; }
static void search_on(void) { search_run((void *)rest); }
#endif

// ---------------------------------------------------------------------------
// Looking for it

static void found(int times)        // times: a pixel of the view is so many tenths of one of the picture
{
    s->state = FOUND;
    s->large = times != 10;
    s->until = ms() + FOUND_MS;
    snprintf(s->text, sizeof(s->text), "%s", s->code.text);
    for (int i = 0; i < 4; i++)
    {
        const int x = s->code.x[i] * 10 / times;
        s->x[i] = VX - CUT_X + (camera_which() ? x : CAMERA_W - 1 - x);
        s->y[i] = VY - CUT_Y + s->code.y[i] * 10 / times;
    }
}

static bool just_read(void)
{
    if (s->last && s->last == hs(1, s->code.text)) { s->last_at = ms(); return s->same = true; }
    return false;
}

static void viewed(qr_state_t is)
{
    if (is == QR_READ && !just_read()) { found(10); return; }
    if (is == QR_READ) { s->still_at = ms(); s->seen = 0; return; }
    if (!s->large && (int32_t)(ms() - s->last_at) > GONE_MS) { s->last = 0; s->same = false; }
    s->seen = is == QR_SEEN ? s->seen + 1 : s->seen ? s->seen - 1 : 0;
    // It is there but too small, dense or dark for the view: a large picture.
    // Now and then also without a sign of one.
    if (ms() - s->still_at > (s->seen > 1 ? STILL_MS : IDLE_MS)) s->wants_still = true;
}

static void still_viewed(qr_state_t is)
{
    s->still_at = ms();
    s->seen = 0;
    if (is != QR_READ && (int32_t)(ms() - s->last_at) > GONE_MS) { s->last = 0; s->same = false; }
    if (is == QR_READ && !just_read()) found(25);
    else if (s->still_asked) toast(is == QR_SEEN ? TX("흐려서 읽지 못했어요", "Too blurred to read") : TX("코드를 찾지 못했어요", "No code found"));
    s->still_asked = false;
}

static void view_taken(const uint16_t *v, bool look)
{
    const bool turned = !camera_which();        // the inner one is a mirror
    for (int y = 0; y < VH; y++)
    {
        const uint16_t *p = v + (y + CUT_Y) * CAMERA_W + (turned ? CAMERA_W - 1 - CUT_X : CUT_X);
        uint16_t *o = s->small + y * VW;
        if (turned) for (int x = 0; x < VW; x++) *o++ = *p-- | 0x8000;
        else for (int x = 0; x < VW; x++) *o++ = *p++ | 0x8000;
    }
    s->views++;
    s->live = true;
    if (!look) return;
    memcpy(s->kept, s->small, VW * VH * 2);
    // Two pixels at a time: green counts most; 31 of each make 248.
    const uint32_t *p = (const uint32_t *)v;
    uint32_t *o = (uint32_t *)s->grey;
    #define GREY(c) (((c) & 0x1f001f) * 2 + ((c) >> 5 & 0x1f001f) * 5 + ((c) >> 10 & 0x1f001f))
    for (int i = 0; i < CAMERA_W * CAMERA_H / 4; i++, p += 2)
    {
        const uint32_t a = GREY(p[0]), b = GREY(p[1]);
        *o++ = ((a | a >> 8) & 0xffff) | (b | b >> 8) << 16;
    }
    #undef GREY
    s->searched = ms();
    search_start(IN_VIEW);
}

static void change_side(void)
{
    snap_side(true);
    camera_on();
    redraw_all();
}

static bool page_tick(void)
{
    if (s->state == PICKS)
    {
        const char *path = pick_chosen();
        if (!path) return false;
        read_picture(path);
        return true;
    }
    if (s->state != LOOKS && s->state != FOUND) return false;
    if (s->failed) return false;
    const int slept = snap_sleeps(snap_side(false));
    if (slept == 1) return false;
    if (slept) s->live = false;
    const bool shooting = camera_state() == CAMERA_SHOOTS;
    const int c = camera_tick();
    if (c == CAMERA_FAILED) { s->failed = true; redraw_all(); return true; }
    if (s->state == FOUND)
    {
        if ((int32_t)(ms() - s->until) < 0) return false;
        shows();
        return true;
    }
    if (shooting)
    {
        if (!camera_shot() || c != CAMERA_LIVE) return false;
        if (s->wants_side) change_side();
        else search_start(IN_STILL);
        return true;
    }
    if (search.in && !search.done) search_on();
    if (search.in && search.done)
    {
        const int in = search.in;
        search_stop();
        if (in == IN_VIEW) viewed(search.is); else still_viewed(search.is);
        if (s->state == FOUND)
        {
            // The frame belongs to the view that was searched.
            uint16_t *t = s->small;
            s->small = s->kept;
            s->kept = t;
            s->views++;
        }
        return true;
    }
    if (!s->still) s->wants_still = false;
    if (s->wants_still && !search.in && s->live && c == CAMERA_LIVE && camera_shoot(s->still))
    {
        s->wants_still = false;
        memcpy(s->kept, s->small, VW * VH * 2);
        return true;
    }
    const uint16_t *v = camera_view();
    if (!v) return false;
    view_taken(v, !search.in && ms() - s->searched >= SEARCH_MS);
    return true;
}

// ---------------------------------------------------------------------------
// Drawing

enum { PIC_CAMERA, PIC_PICTURE, PIC_COPY, PIC_CODE, PIC_KEY, PIC_TURN, PICS };
static const sprite_t pics[PICS] = {
#include "scan_art.inc"
};

// A button with a picture above its words, or left of them if it is low.
static void tile(int id, int x, int y, int w, int h, const char *text, const sprite_t *p)
{
    const bool on = pressed(id) || focus() == id;
    zone(id, x, y, w, h);
    if (!part(8 + id, hs(hi(hi(1, on), y | h << 8 | w << 16), text))) return;
    const uint16_t ink = on ? T->btn_on_text : T->btn_text;
    fill(BOT, x, y, w, h, T->bg);
    kit_button(BOT, x, y, w, h, on, NULL);
    if (h >= 42)
    {
        sprite_draw(BOT, p, x + (w - p->w) / 2, y + 5 + (19 - p->h) / 2, 0);
        kit_text(BOT, FONT_12, x + 2, y + h - 18, w - 4, text, ink, CENTER, !on);
        return;
    }
    const int left = x + (w - utext_width(text) - p->w - 6) / 2;
    sprite_draw(BOT, p, left, y + (h - p->h) / 2, 0);
    kit_text(BOT, FONT_12, left + p->w + 6, y + (h - 12) / 2 - 1, x + w - left - p->w - 8, text, ink, LEFT, !on);
}

// A line of dots, w wide, inside the view.
static void stroke(int x0, int y0, int x1, int y1, int w, uint16_t c)
{
    const int dx = x1 - x0, dy = y1 - y0, n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    if (n > 2000) return;
    for (int i = 0; i <= n; i++)
    {
        const int x = x0 + (n ? dx * i / n : 0) - w / 2, y = y0 + (n ? dy * i / n : 0) - w / 2;
        if (x >= VX && y >= VY && x + w <= VX + VW && y + w <= VY + VH) rect(TOP, x, y, w, w, c);
    }
}

static void draw_view(bool all)
{
    if (all) panel(TOP, VX - 1, VY - 1, VW + 2, VH + 2);
    if (!part(1, hi(hi(hi(1, s->views), s->state), s->failed << 1 | s->live)) && !all) return;
    if (s->failed || !s->live)
    {
        rect(TOP, VX, VY, VW, VH, T->panel);
        label(TOP, VX + 4, VY + 64, VW - 8, s->failed ? snap_failed() : TX("카메라를 켜는 중", "Starting the camera"), T->text, CENTER);
        return;
    }
    pixels_draw(TOP, s->small, VW, VW, VH, VX, VY);
    if (s->state == FOUND)
    {
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < 4; i++)
                stroke(s->x[i], s->y[i], s->x[(i + 1) & 3], s->y[(i + 1) & 3], pass ? 2 : 4, pass ? T->accent : RGB(24, 22, 30));
        return;
    }
    // Where to hold it: four corners.
    enum { SIDE = 116, LEG = 14, X0 = VX + (VW - SIDE) / 2, Y0 = VY + (VH - SIDE) / 2 };
    for (int i = 0; i < 4; i++)
    {
        const int x = i & 1 ? X0 + SIDE : X0, y = i & 2 ? Y0 + SIDE : Y0, lx = i & 1 ? x - LEG : x, ly = i & 2 ? y - LEG : y;
        rect(TOP, lx - 1, y - 1, LEG + 4, 4, RGB(24, 22, 30)); rect(TOP, x - 1, ly - 1, 4, LEG + 4, RGB(24, 22, 30));
        rect(TOP, lx, y, LEG + 2, 2, RGB(250, 248, 252)); rect(TOP, x, ly, 2, LEG + 2, RGB(250, 248, 252));
    }
}

// A small code that can be read.
static const uint32_t sample[21] = {
    0x1fc77f, 0x105d41, 0x17475d, 0x17595d, 0x17495d, 0x105241, 0x1fd57f, 0x000800, 0x1f72aa, 0x0a317e, 0x09f1d9,
    0x1d1960, 0x10c7e3, 0x001439, 0x1fd427, 0x10466a, 0x175c83, 0x1759a0, 0x175438, 0x1052f0, 0x1fd442
};

static void draw_looks(bool all)
{
    heading(TX("QR 읽기", "Read a QR code"), "");
    title(TX("QR 읽기", "Read a QR code"));
    action("");
    inside(false);
    draw_view(all);
    const bool closer = camera_state() == CAMERA_SHOOTS || s->wants_still || search.in == IN_STILL, near = s->seen > 0, found_it = s->state == FOUND;
    if (all)
    {
        panel(BOT, 8, 27, 240, 62);
        rect(BOT, 16, 34, 48, 48, RGB(250, 248, 252));
        for (int y = 0; y < 21; y++) for (int x = 0; x < 21; x++) if (sample[y] >> (20 - x) & 1) rect(BOT, 19 + x * 2, 37 + y * 2, 2, 2, RGB(24, 22, 30));
    }
    if (part(2, near | found_it << 1 | s->failed << 2 | closer << 3 | s->same << 4) || all)
    {
        rect(BOT, 74, 34, 168, 48, T->panel);
        label16(BOT, 76, 39, 166, s->failed ? TX("사진으로 읽어요", "Use a picture") : found_it ? TX("찾았어요", "Found it") : TX("코드를 비춰 주세요", "Show it a code"), T->text, LEFT);
        label(BOT, 76, 63, 166, s->failed ? TX("카메라 없이도 읽을 수 있어요", "Works without a camera") :
              found_it ? "" : s->same ? TX("방금 읽은 코드예요", "This one was just read") : closer ? TX("자세히 보는 중", "Having a closer look") : near ? TX("조금 더 가까이", "A little closer") : TX("네모 안에 다 들어오게", "All of it inside the square"), T->sub, LEFT);
    }
    if (s->failed) tile(B_RETRY, 8, 96, 240, 46, TX("카메라 다시 켜기", "Try the camera again"), &pics[PIC_CAMERA]);
    else
    {
        tile(B_NOW, 8, 96, 118, 46, TX("지금 읽기", "Read now"), &pics[PIC_CAMERA]);
        tile(B_SIDE, 130, 96, 118, 46, snap_side(false) != s->wants_side ? TX("바깥쪽 카메라", "Outer camera") : TX("안쪽 카메라", "Inner camera"), &pics[PIC_TURN]);
    }
    tile(B_CARD, 8, 148, 240, 34, TX("사진에서 읽기", "Read from a picture"), &pics[PIC_PICTURE]);
}

static const char *kind_name(void)
{
    static const char *const ko[SAID_KINDS] = {"글", "웹 주소", "와이파이", "연락처", "전화번호", "이메일", "문자", "위치", "일정"},
                      *const en[SAID_KINDS] = {"Text", "Web address", "Wi-Fi", "Contact", "Phone number", "Email", "Message", "Place", "Event"};
    if (s->code.binary) return TX("데이터", "Data");
    return (language_en ? en : ko)[s->said.kind];
}

static int sheet_y(void) { return s->said.name[0] ? 72 : 46; }
static int sheet_rows(void) { return (SHEET_B - sheet_y()) / ROW; }
static bool secret(void) { return s->said.kind == SAID_WIFI && s->said.secret[0]; }
static bool clean(void) { return !s->code.binary && strlen(s->text) <= QR_TEXT; }    // short enough for our own maker
static bool longer(void) { return s->ed && editor_lines(s->ed) > sheet_rows(); }

static void draw_shows(bool all)
{
    char t[40] = "";
    if (s->code.parts > 1) snprintf(t, sizeof(t), TX("조각 %d / %d", "Part %d of %d"), s->code.part + 1, s->code.parts);
    heading(kind_name(), t);
    title(TX("QR 읽기", "Read a QR code"));
    action("");
    inside(true);
    if (all)
    {
        panel(TOP, 8, 40, 240, 146);
        if (s->said.name[0])
        {
            label16(TOP, SHEET_X, 47, SHEET_W, s->said.name, T->text, LEFT);
            rect(TOP, SHEET_X, 67, SHEET_W, 1, T->line);
        }
    }
    if (s->ed) editor_sheet(s->ed, TOP, SHEET_X, sheet_y(), SHEET_W, SHEET_B - sheet_y(), SHEET_PLAIN, all, false);
    const bool more = longer();
    int y = secret() || more ? 30 : 48;
    tile(B_SAVE, 8, y, 118, 46, s->saved[0] ? TX("메모 열기", "Open the note") : TX("메모로 저장", "Save as a note"), &icons[IC_MEMO]);
    tile(B_COPY, 130, y, 118, 46, TX("복사", "Copy"), &pics[PIC_COPY]);
    y += 51;
    if (clean()) tile(B_CODE, 8, y, 118, 46, TX("QR로 보기", "Show as QR"), &pics[PIC_CODE]);
    tile(B_AGAIN, clean() ? 130 : 8, y, clean() ? 118 : 240, 46, TX("다시 읽기", "Read another"), &pics[PIC_CAMERA]);
    y += 51;
    if (secret())
        tile(B_SECRET, 8, y, 240, 34, s->revealed ? TX("암호 가리기", "Hide password") : TX("암호 보기", "Show password"), &pics[PIC_KEY]);
    else if (more)
    {
        const int top = editor_top(s->ed), end = top + sheet_rows();
        btn(B_UP, 8, y, 76, 34, false, TX("위로", "Up"));
        btn(B_DOWN, 172, y, 76, 34, false, TX("아래로", "Down"));
        snprintf(t, sizeof(t), "%d-%d / %d", top + 1, end < editor_lines(s->ed) ? end : editor_lines(s->ed), editor_lines(s->ed));
        if (part(3, hs(1, t)) || all)
        {
            fill(BOT, 86, y + 8, 84, 18, T->bg);
            label(BOT, 86, y + 11, 84, t, T->sub, CENTER);
        }
    }
}

static void page_draw(bool all)
{
    if (all) floor_draw();
    if (s->state == CODE)
    {
        inside(true);
        action("");
        if (desk_qr(s->text)) label(BOT, 8, 70, 240, TX("다른 카메라로 읽을 수 있어요", "Another camera can read it now"), T->sub, CENTER);
        else label(BOT, 8, 70, 240, TX("메모리가 모자라요", "Not enough memory"), T->sub, CENTER);
        btn(B_HIDE, 78, 96, 100, 32, false, TX("닫기", "Close"));
    }
    else if (s->state == PICKS)
    {
        heading(TX("QR 읽기", "Read a QR code"), "");
        title(TX("사진 고르기", "Choose a picture"));
        action("");
        inside(true);
        if (all)
        {
            panel(TOP, VX - 1, VY - 1, VW + 2, VH + 2);
            label(TOP, VX + 4, VY + 64, VW - 8, TX("코드가 찍힌 사진을 골라 주세요", "Choose a picture of a code"), T->sub, CENTER);
        }
        pick_draw(all);
    }
    else if (s->state == SHOWS) draw_shows(all);
    else draw_looks(all);
}

// ---------------------------------------------------------------------------
// Buttons

static void save(void)
{
    if (s->saved[0])
    {
        going = true;
        left.code = hs(1, s->text);
        left.large = s->large;
        static char path[sizeof(s->saved)];
        memcpy(path, s->saved, sizeof(path));
        go(STUDIO_MEMO, path);
        return;
    }
    static note_t note;
    char name[NOTE_PATH];
    text_form_t form = {0};
    size_t n;
    const char *t = words(&n, false);
    note_begin(&note, NOTE_TEXT);
    if (!n || !notes_name_new(note.date, "txt", name)) { save_failed_notice(); return; }
    strcpy(note.file, name);
    full_path(name, s->saved, sizeof(s->saved));
    if (!text_write(s->saved, t, n, &form)) { s->saved[0] = 0; save_failed_notice(); return; }
    if (!notes_put(&note)) save_failed_notice();
    else toast(TX("메모로 저장했어요", "Saved as a note"));
}

static void copy(void)
{
    size_t n;
    const char *t = words(&n, false);
    editor_t *e = editor_new(n + 1 + 64);
    bool ok = e && editor_set(e, t, n);
    if (ok)
    {
        editor_seek(e, 0);
        editor_mark(e, true);
        editor_seek(e, n);
        ok = editor_cut(e, false);
    }
    editor_free(e);
    toast(ok ? TX("복사했어요", "Copied") : TX("메모리가 모자라요", "Not enough memory"));
}

static void page_event(int id)
{
    if (s->state == CODE) { page_leave(); return; }
    if (s->state == PICKS) { pick_event(id); return; }
    if (s->state == FOUND) return;
    if (s->state == SHOWS) switch (id)
    {
    case B_SAVE: save(); break;
    case B_COPY: copy(); break;
    case B_CODE: s->state = CODE; set_focus(-1); redraw_all(); break;
    case B_AGAIN: case EV_MENU: looks(); break;
    case B_SECRET:
        // The note on the card, if there is one, stays as it was saved.
        s->revealed = !s->revealed;
        s->saved[0] = 0;
        write_sheet();
        break;
    case B_UP: editor_scroll(s->ed, 1 - sheet_rows()); break;
    case B_DOWN: editor_scroll(s->ed, sheet_rows() - 1); break;
    }
    else switch (id)
    {
    case B_SIDE:
        // The camera finishes its picture first.
        if (camera_state() == CAMERA_SHOOTS) s->wants_side = !s->wants_side;
        else change_side();
        break;
    case B_RETRY: camera_on(); redraw_all(); break;
    case B_NOW: case EV_MENU:
        if (s->failed || !s->live) break;
        s->still_asked = true;
        s->last = 0;
        s->same = false;
        if (s->still) s->wants_still = true;
        else { s->still_asked = false; s->searched = 0; }
        break;
    case B_CARD:
        search_stop();
        camera_stop();
        free(s->still);
        s->still = NULL;
        s->state = PICKS;
        set_focus(-1);
        if (!pick_open()) looks();
        redraw_all();
        break;
    }
}

static bool page_input(const pad_t *p)
{
    if (s->state == CODE)
    {
        if (p->down & (KEY_A | KEY_B)) { page_leave(); return true; }
        return false;
    }
    if (s->state == PICKS)
    {
        if ((p->down & KEY_B) && pick_up()) return true;
        return pick_input(p);
    }
    if (s->state == FOUND) return false;
    if (s->state == LOOKS)
    {
        if (p->down & KEY_X) { if (!s->failed) page_event(B_SIDE); return true; }
        if (focus() < 0 && (p->down & KEY_A)) { page_event(s->failed ? B_RETRY : B_NOW); return true; }
        return false;
    }
    if (p->down & KEY_X) { page_event(B_AGAIN); return true; }
    if (longer() && (p->rep & (KEY_UP | KEY_DOWN)))
    {
        editor_scroll(s->ed, p->rep & KEY_UP ? -1 : 1);
        return true;
    }
    if (longer() && (p->rep & (KEY_LEFT | KEY_RIGHT)))
    {
        // Up and down move the text, so left and right go through all buttons.
        int id[8], n = 0, at = -1;
        for (int i = B_SAVE; i <= B_DOWN; i++)
        {
            if ((i == B_CODE && !clean()) || (i == B_SECRET && !secret()) || (i >= B_UP && secret())) continue;
            if (i == focus()) at = n;
            id[n++] = i;
        }
        set_focus(id[at < 0 ? 0 : (at + (p->rep & KEY_LEFT ? n - 1 : 1)) % n]);
        return true;
    }
    return false;
}

const page_t page_scan = {.ko = "QR 읽기", .en = "Read a QR code", .open = page_open, .leave = page_leave, .close = page_close, .draw = page_draw,
                          .event = page_event, .input = page_input, .tick = page_tick};
