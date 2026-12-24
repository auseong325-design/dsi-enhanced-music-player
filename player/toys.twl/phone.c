// A folding telephone of 2004: a lid on a spring, twenty-one keys that sink
// one by one, blue light for ten seconds, three-stroke Hangul, and a call
// that ends when it is shut. Its screens know the time and the song.
#include "phone.h"
#include "phone_strap.h"
#include "gen/phone.h"
#include "../arm9/source/gfx.h"
#include "../arm9/source/utext.h"

enum { HAND, TURN };                        // the keys close at hand, or the whole thing to turn about
enum { K_RING = 19, K_OK = 20, KEYS_N = 21, SPOTS = 25 };   // four more places for the thumb: left, right, up and down on the ring
enum { LAMP = 2400, LIDS = 20, SECOND = 240 };
enum { HOME_CALL = 1 };
static const char face[KEYS_N + 1] = "123456789*0#scelrmt?k";
static const float LINK = .50f, LOW = -5.95f, HIGH = -3.55f;    // the eye over the figures, or over the round key

phone_t phone;
phone_keep_t phone_keep;
extern void toy_read(void) __attribute__((weak));

static body_t b;
static lid_t lid;
static beads_t beads;
static float cam[4], lean[2], whip_to, shake_, lid_dx, lid_dy, look, look_to, lid_ways[LIDS][3], hand_w, tones[2];
static int view_, under, press_t, long_done, tone_end, look_wait, slide, buzz_t, last_second, drag_px, drag_x, drag_y, on_x, on_y;
static int depth[KEYS_N];                   // how far a key is down, of 256
static int song_step, song_time, thumb, bead_wait;
static bool dirty, live, strapped, lid_hand, whip_hand, thumb_on, own_song, moving;
static int lit_as;
static uint32_t title_of;

static mt toy_mt(void)
{
    const mt m = body_mt(&b, shake_, 0, 0), c = mt_move(-cam[0], -cam[1], -cam[2]);
    return mt_mul(&m, &c);
}
static mt lid_mt(const mt *m)
{
    mt p = mt_move(0, PHONE_PINY, PHONE_PINZ);
    const mt r = mt_turn(0, 180 - lid.a);
    p = mt_mul(m, &p);
    return mt_mul(&p, &r);
}
// The free end of the lid at an angle, seen from the lower half.
static void lid_end(float a, float *y, float *z)
{
    const float t = (180 - a) * (3.14159265f / 180), s = sinf(t), c = cosf(t);
    *y = PHONE_PINY + PHONE_TIP * c + .4f * s;
    *z = PHONE_PINZ + PHONE_TIP * s - .4f * c;
}
// Where the eye stands to see all of it: further away the more it is open, or the antenna is out of it.
static void eye_at(float a, float *y, float *dist)
{
    const float o = a / LID_OPEN, up = whip_to * (1 - o);
    *y = -4.6f + 3.9f * o + up * .45f;
    *dist = 25 + 21 * o + up * 2.2f;
}
// That end in the picture at an angle, as the eye will see it once it stands still. The finger
// is measured against this way and not against a view that moves because of the finger.
static void lid_spot(const float way[3], float *x, float *y)
{
    const float *m = b.r.m, k = 415.8f / (way[2] - m[7] * way[0] - m[8] * way[1]);
    *x = 128 + (m[1] * way[0] + m[2] * way[1] + b.at[0]) * k;
    *y = 107.5f - (m[4] * way[0] + m[5] * way[1] + b.at[1]) * k;
}
static void lid_way(float a, float way[3])
{
    float eye;
    lid_end(a, &way[0], &way[1]);
    eye_at(a, &eye, &way[2]);
    way[0] -= eye;
    way[1] -= .5f;
}
// That way runs up and then down a little while the lid opens, so the angle is the one
// that brings the end closest to the finger, not a step for every dot.
static float lid_aim(void)
{
    const float px = drag_x - lid_dx, py = drag_y - lid_dy;
    float best = 1e9f, at = lid.hand;
    for (int i = 0; i < LIDS + 6; i++)
    {
        const float a = i < LIDS ? i * (LID_OPEN / (LIDS - 1)) : at + (i & 1 ? 1 : -1) * (float)(4 >> ((i - LIDS) / 2));
        if (a < 0 || a > LID_OPEN) continue;
        float x, y, way[3];
        if (i >= LIDS) lid_way(a, way);
        lid_spot(i < LIDS ? lid_ways[i] : way, &x, &y);
        const float d = (x - px) * (x - px) + (y - py) * (y - py) + (a - lid.hand) * (a - lid.hand) * .008f;
        if (d < best) { best = d; at = a; }
    }
    return at;
}
// Let go: what the finger was about to do decides, also when the lid has not quite come along.
static void lid_free(void)
{
    const float to = lid.hand + clampf(hand_w, -900, 900) * .09f, far = LID_OVER - lid.a;
    lid_hand = lid.held = false;
    if ((to > LID_OVER) == (lid.a > LID_OVER)) return;
    const float w = sqrtf(2 * (far > 0 ? 14000.f : 9800.f) * fabsf(far)) * 1.12f + 60;
    lid.w = far > 0 ? fmaxf(lid.w, w) : fminf(lid.w, -w);
}

static bool is_open(void) { return lid.a > 100; }
static bool ringing_own(void) { return phone_keep.own && phone_keep.notes; }
bool phone_home(const char *n) { return n[0] == HOME_CALL; }
const char *phone_tone_word(int kind)
{
    static const char *const ko[TONES] = {"전화음", "또각", "삑", "피아노", "드럼", "끔"}, *const en[TONES] = {"tones", "click", "beep", "piano", "drums", "off"};
    return language_en ? en[kind % TONES] : ko[kind % TONES];
}

static void go_(int s)
{
    phone.state = s;
    phone.since = 0;
    if (s == IDLE) phone.number[0] = 0;     // half a number is not kept behind the clock
    dirty = true;
}
// Locked keys still take a call, speak and hang up.
static bool barred(void) { return phone.locked && phone.state != RINGING && phone.state != CALLING && phone.state != TALK; }
static void wake(void) { if (phone.lamp < LAMP) phone.lamp = LAMP; phone.off = false; dirty = true; }
static void quiet(void) { snd_tone(0, 0, 0); snd_tone(1, 0, 0); tone_end = 0; }
static void both(float a, float la, float c, float lc) { snd_tone(0, a, la); snd_tone(1, c, lc); }
static void song_stop(void) { if (phone.song) dirty = true; phone.song = false; }
static void song_start(bool own) { own_song = own; phone.song = true; song_step = -1; song_time = 0; dirty = true; }
static void ring_stop(void) { song_stop(); buzz_t = 0; shake_ = 0; }
static void set_view(int v)
{
    view_ = v;
    b.home = v == HAND ? rot_axis(0, -13) : rot_rest(-29, 15);
    b.homing = true;
    dirty = true;
}

static void enter(void)
{
    phone_keep_t *k = &phone_keep;
    k->tone %= TONES;
    k->charm %= CHARMS;
    k->manner &= 1;
    k->own &= 1;
    k->whip &= 1;
    if (k->notes > NOTES) k->notes = 0;
    for (int i = 0; i < k->notes; i++) if ((k->tune[i] & 31) > NOTE_HIGH) k->tune[i] = NOTE_REST;
    k->redial[sizeof(k->redial) - 1] = 0;
    for (char *p = k->redial; *p; p++) if ((*p < '0' || *p > '9') && *p != '*' && *p != '#') { *p = 0; break; }

    phone = (phone_t){.lamp = LAMP, .open = true, .whip = k->whip ? 3.2f : 0};
    whip_to = phone.whip;
    body_set(&b, rot_axis(0, -13));
    set_view(HAND);
    b.homing = false;
    lid = (lid_t){LID_OPEN, 0, false, LID_OPEN};
    look = look_to = LOW;
    cam[0] = 0;
    cam[1] = LOW;
    cam[2] = .3f;
    cam[3] = 13.4f;
    memset(depth, 0, sizeof(depth));
    under = -1;
    thumb = K_OK;
    thumb_on = strapped = lid_hand = whip_hand = moving = false;
    look_wait = slide = buzz_t = long_done = tone_end = bead_wait = 0;
    shake_ = tones[0] = tones[1] = 0;
    last_second = lit_as = -1;
    title_of = 0;
    sms_start(&phone.sms, language_en ? SMS_ABC : SMS_KOREAN);
    lcd_open();
    dirty = true;
    snd(S_PLACE, .6f, 1.1f, 0);
}
static void leave(void) { lcd_close(); }

// ---------------------------------------------------------------------------
// Keys

static float two_12(int n) { return powf(2, n / 12.f); }

static void key_tone(int i)
{
    static const uint16_t row_[4] = {697, 770, 852, 941}, col[3] = {1209, 1336, 1477};
    static const int8_t scale[12] = {0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19};
    tones[0] = tones[1] = 0;
    if (phone_keep.manner) return;
    switch (phone.state == TALK && i < 12 ? TONE_DTMF : phone_keep.tone)        // the exchange needs the real tones
    {
    case TONE_DTMF:
        // The upper one 2 dB louder, as the exchanges asked. At least 110 ms, while it is held up to 350.
        if (i < 12) { both(tones[0] = row_[i / 3], .215f, tones[1] = col[i % 3], .27f); }
        else both(tones[0] = 1318.5f, .24f, 0, 0);
        tone_end = phone.clock + 26;
        break;
    case TONE_CLICK: snd(S_TOCK, .6f, i < 12 ? .8f + i * .012f : 1.05f, 0); break;
    case TONE_BEEP: both(tones[0] = i < 12 ? 2093 : 1568, .25f, 0, 0); tone_end = phone.clock + 12; break;
    case TONE_PIANO: snd_take(S_PIANO, 0, .9f, two_12(i < 12 ? scale[i] : 24), 0); break;
    case TONE_DRUM: snd_take(S_DRUM, i < 12 ? i % 4 : 2, .9f, .8f + (i / 4) * .2f, 0); break;
    default: break;
    }
}

static void notice(const char *a, const char *c)
{
    snprintf(phone.line1, sizeof(phone.line1), "%s", a);
    snprintf(phone.line2, sizeof(phone.line2), "%s", c);
    go_(NOTICE);
}
static void dial(void)
{
    char *n = phone.number;
    if (!n[0]) { if (!phone_keep.redial[0]) return; strcpy(n, phone_keep.redial); }
    if (!strcmp(n, "119") || !strcmp(n, "112") || !strcmp(n, "911") || !strcmp(n, "999"))
    {
        notice(TX("긴급 번호는", "Emergency numbers"), TX("걸지 않아요", "are not called"));
        n[0] = 0;
        return;
    }
    if (strcmp(phone_keep.redial, n)) { snprintf(phone_keep.redial, sizeof(phone_keep.redial), "%s", n); toy_changed(); }
    go_(CALLING);
    phone.hold = false;
}
static void home_number(void) { phone.number[0] = HOME_CALL; phone.number[1] = 0; }
static void hang(void) { quiet(); ring_stop(); phone.number[0] = 0; go_(IDLE); }
static void answer(void) { ring_stop(); home_number(); go_(TALK); phone.hold = false; }
static void manner(void)
{
    const bool on = !phone_keep.manner;
    phone_keep.manner = on;
    quiet();
    ring_stop();
    notice(on ? TX("매너 모드", "Silent mode") : TX("매너 모드 해제", "Sound on"), on ? TX("진동으로 바뀝니다", "It will vibrate") : TX("소리가 납니다", "It will ring"));
    if (on) { snd_take(S_BUZZ, 0, 1, 1, 0); buzz_t = 60; }
    else snd(S_BELL, .5f, 1.2f, 0);
    toy_changed();
}
static void music(int what) { if (tune()->valid) tune_key(what); title_of = 0; dirty = true; }
static void next_tone(void) { phone_keep.tone = (phone_keep.tone + 1) % TONES; key_tone(4); toy_changed(); dirty = true; }
static void writing(void) { ring_stop(); sms_start(&phone.sms, phone.sms.mode); go_(WRITE); look_to = LOW; look_wait = 60; }
static void menu_pick(int i)
{
    phone.menu_at = i;
    switch (i)
    {
    case MENU_TONE: next_tone(); break;
    case MENU_RING: if (phone.song) song_stop(); else song_start(ringing_own()); break;
    case MENU_WRITE: writing(); break;
    case MENU_MANNER: manner(); break;
    case MENU_MUSIC: ring_stop(); go_(MUSIC); break;
    default: ring_stop(); phone.caret = phone_keep.notes; go_(MAKE); look_to = LOW; look_wait = 60; break;
    }
}

// ---- The melody of one's own: 1 to 7 do to ti, 0 a rest, 8 shorter, 9 longer, * the other octave, # half a tone up
static void hear_note(int v, float loud)
{
    const int n = v & 31;
    if (n == NOTE_REST) return;
    snd_take(S_PIANO, 0, loud, two_12(n - 13), -.1f);
    snd_take(S_BELL, 0, loud * .45f, two_12(n - 13) * .794f, .15f);
}
static void make_key(char c)
{
    static const uint8_t white[7] = {1, 3, 5, 6, 8, 10, 12};
    phone_keep_t *k = &phone_keep;
    uint8_t *at = phone.caret ? &k->tune[phone.caret - 1] : NULL;
    song_stop();
    if (c >= '0' && c <= '7')                               // a note as long as the one before it, in its octave
    {
        if (k->notes >= NOTES) { snd(S_BUZZ, .5f, 1.3f, 0); return; }
        int length = at ? *at >> 5 & 3 : 2, high = 0;
        for (int i = phone.caret; i-- > 0; ) if (k->tune[i] & 31) { high = (k->tune[i] & 31) > 12 ? 12 : 0; break; }
        memmove(k->tune + phone.caret + 1, k->tune + phone.caret, k->notes - phone.caret);
        at = &k->tune[phone.caret++];
        *at = (uint8_t)((c == '0' ? NOTE_REST : white[c - '1'] + high) | length << 5);
        k->notes++;
    }
    else if (!at) return;
    else
    {
        int n = *at & 31, length = *at >> 5 & 3;
        if (c == '8') length = length ? length - 1 : 0;
        if (c == '9') length = length < 3 ? length + 1 : 3;
        if (c == '*' && n) n = n > 12 ? n - 12 : n + 12;
        if (c == '#' && n) n = n < NOTE_HIGH ? n + 1 : 13;
        *at = (uint8_t)(n | length << 5);
    }
    hear_note(*at, .9f);
    toy_changed();
}
static void make_erase(void)
{
    phone_keep_t *k = &phone_keep;
    song_stop();
    if (!phone.caret) return;
    memmove(k->tune + phone.caret - 1, k->tune + phone.caret, k->notes - phone.caret);
    phone.caret--;
    if (--k->notes == 0) k->own = 0;
    toy_changed();
}

static void nav(int dx, int dy)
{
    if (phone.state == MENU)
    {
        phone.menu_at = (phone.menu_at + dy + MENU_LINES) % MENU_LINES;
        if (dx) menu_pick(phone.menu_at);
    }
    else if (phone.state == WRITE && dx) { type_step(&phone.sms.e, dx); phone.sms.strokes[0] = 0; phone.sms.key = -1; }
    else if (phone.state == MAKE && dx)
    {
        phone.caret = (int)clampf(phone.caret + dx, 0, phone_keep.notes);
        if (phone.caret) hear_note(phone_keep.tune[phone.caret - 1], .7f);
    }
    else if (phone.state == MUSIC && dx) music(dx > 0 ? TUNE_NEXT : TUNE_PREV);
    else if (phone.state == IDLE && dy) { phone.menu_at = 0; go_(MENU); }
    dirty = true;
}

static void work_long(char k)
{
    if (barred()) { phone.locked = false; phone.number[0] = 0; notice(TX("잠금을 풀었어요", "Keys unlocked"), ""); return; }
    if (phone.state == IDLE || phone.state == DIAL)
    {
        if (k == '*') { phone.number[0] = 0; manner(); }
        else if (k == '#') { phone.locked = true; phone.number[0] = 0; notice(TX("글쇠를 잠갔어요", "Keys locked"), ""); }
        else if (k == '1' && strlen(phone.number) <= 1) { home_number(); go_(CALLING); phone.hold = false; }
        else if (k == 'c') { phone.number[0] = 0; go_(IDLE); }
        else if (k == 'm') { if (phone.song) song_stop(); else song_start(ringing_own()); }
    }
    else if (phone.state == WRITE)
    {
        if (k == 'c') sms_start(&phone.sms, phone.sms.mode);
        if (k == '#') { sms_erase(&phone.sms); sms_mode(&phone.sms, phone.sms.mode + 1); }      // the space its press made goes again
    }
    else if (phone.state == MAKE && k == 'c') { phone_keep.notes = phone_keep.own = 0; phone.caret = 0; song_stop(); toy_changed(); }
    dirty = true;
    if (k == 'e') { hang(); phone.off = true; phone.lamp = 0; }
}

static void work(char k)
{
    const bool yes = k == 's' || k == 'k' || k == 'l', no = k == 'e' || k == 'c' || k == 'r', digit = (k >= '0' && k <= '9') || k == '*' || k == '#';
    dirty = true;
    if (barred()) { notice(TX("잠겨 있어요", "The keys are locked"), TX("#을 길게 누르면 풀림", "Hold # to unlock")); return; }
    switch (phone.state)
    {
    case RINGING: if (yes) answer(); else if (no) hang(); return;
    case WRITE:
        if (digit) { if (!sms_key(&phone.sms, k)) snd(S_BUZZ, .5f, 1.3f, 0); }
        else if (k == 'c' || k == 'r') { if (!phone.sms.text[0]) go_(IDLE); else sms_erase(&phone.sms); }
        else if (yes) { if (phone.sms.text[0]) { type_commit(&phone.sms.e); go_(SENDING); } }
        else if (k == 'e') go_(IDLE);
        return;
    case MENU:
        if (k >= '1' && k < '1' + MENU_LINES) menu_pick(k - '1');
        else if (k == 'k' || k == 'l') menu_pick(phone.menu_at);
        else if (no) { ring_stop(); go_(IDLE); }
        return;
    case MAKE:
        if (digit) make_key(k);
        else if (k == 'c' || k == 'r') make_erase();
        else if (k == 'l') { if (phone.song) song_stop(); else if (phone_keep.notes) song_start(true); }
        else if (k == 'k') { if (phone_keep.notes) { phone_keep.own = !phone_keep.own; toy_changed(); snd(S_BELL, .5f, phone_keep.own ? 1 : .75f, 0); } }
        else if (k == 'e') { ring_stop(); go_(IDLE); }
        return;
    case CALLING: case TALK:
        if (no) { hang(); both(480, .12f, 620, .12f); tone_end = phone.clock + 60; }
        return;
    case MUSIC:
        if (k == 'l' || k == 'k') { music(TUNE_PAUSE); return; }
        if (k == 'r') { if (tune()->valid) music(TUNE_NEXT); else go_(IDLE); return; }
        go_(IDLE);
        if (!digit) return;
        break;
    case NOTICE: case SENDING:
        go_(IDLE);
        if (!digit) return;
        break;
    default: break;
    }
    // At rest, or a number half dialled.
    char *n = phone.number;
    const size_t len = strlen(n);
    if (digit) { if (len < 12) { n[len] = k; n[len + 1] = 0; } go_(DIAL); }
    else if (k == 'c' || (k == 'r' && phone.state == DIAL)) { if (len) n[len - 1] = 0; go_(len > 1 ? DIAL : IDLE); }
    else if (k == 's') dial();
    else if (k == 'e') hang();
    else if (k == 'l' || k == 'k') { phone.menu_at = 0; go_(MENU); }
    else if (k == 'r') writing();
    else if (k == 'm') go_(MUSIC);
    else if (k == 't')
    {
        char t[40];
        next_tone();
        snprintf(t, sizeof(t), TX("버튼음: %s", "Keys: %s"), phone_tone_word(phone_keep.tone));
        if (phone.state != DIAL) notice(t, "");             // half a number stays where it is
    }
}

static int find(int x, int y, float *lx, float *ly)
{
    const mt m = toy_mt();
    float px, py, bd = .16f;
    int best = -1;
    if (!is_open() || b.r.m[8] < .3f || !gx_pick(&m, x, y, PHONE_KEYZ + .14f, &px, &py)) return -1;
    const float d = hypotf(px, py + 2.1f);
    if (d < 1.02f) { *lx = px; *ly = py + 2.1f; return d < .46f ? K_OK : K_RING; }
    for (int i = 0; i < K_RING; i++)
    {
        const float dx = fabsf(px - phone_spot[i].x) - phone_spot[i].w, dy = fabsf(py - phone_spot[i].y) - phone_spot[i].h, e = dx > dy ? dx : dy;
        if (e < bd) { bd = e; best = i; *lx = px - phone_spot[i].x; *ly = py - phone_spot[i].y; }
    }
    return best;
}

static void press(int i, float lx, float ly, bool again)
{
    const bool was_off = phone.off;
    under = i;
    press_t = phone.clock;
    long_done = 0;
    lean[0] = clampf(lx, -.6f, .6f);
    lean[1] = clampf(ly, -.6f, .6f);
    if (toy_read) toy_read();                               // from now on its own screen is on the upper sheet
    wake();
    snd(S_DOME, again ? .75f : .95f, i < 12 ? 1 + (i % 3 - 1) * .03f - (i / 3) * .012f : i == K_OK ? .92f : 1.06f, (i < 12 ? i % 3 - 1 : 0) * .12f);
    if (was_off) { long_done = 2; return; }                 // the first touch only wakes it
    if (barred() && face[i] != '#' && i != K_RING) { work(face[i]); return; }
    if (phone.state != MAKE || i >= 12) key_tone(i);        // there the key is the note
    if (i != K_RING) { if (!barred()) work(face[i]); }
    else if (!barred()) { if (fabsf(lx) > fabsf(ly)) nav(lx > 0 ? 1 : -1, 0); else nav(0, ly > 0 ? -1 : 1); }
}

static void release(void)
{
    if (under < 0) return;
    snd(S_DOME_UP, .9f, under < 12 ? 1 : 1.06f, 0);
    if (!thumb_on)
    {
        if (under < 12) { look_to = LOW; look_wait = 110; }
        else if (under >= 15) { look_to = phone.state == WRITE || phone.state == MAKE ? LOW : HIGH; look_wait = 50; }
    }
    under = -1;
    if (tone_end && tone_end < phone.clock + 4) tone_end = phone.clock + 1;
}

// ---------------------------------------------------------------------------
// Stylus

static void pen(int what, int x, int y)
{
    float lx, ly;
    if (what == PEN_ON)
    {
        drag_px = slide = 0;
        drag_x = on_x = x;
        drag_y = on_y = y;
        if (view_ == HAND)
        {
            const int i = find(x, y, &lx, &ly);
            thumb_on = false;
            if (i >= 0) { press(i, lx, ly, false); return; }
        }
        else
        {
            // The far end of the lid is for opening and shutting, the knob on top for pulling.
            const mt m = toy_mt(), q = lid_mt(&m);
            float wx, wy, tx, ty, ey, ez;
            gx_where(&m, 1.55f, .8f + phone.whip, -.62f, &tx, &ty);
            if (hypotf(tx - x, ty - y) < 13) { whip_hand = true; wake(); return; }
            lid_end(lid.a, &ey, &ez);
            gx_where(&m, 0, ey, ez, &wx, &wy);
            if (hypotf(wx - x, wy - y) < 22 || (gx_pick(&q, x, y, -.4f, &lx, &ly) && fabsf(lx) < 2.7f && ly > 4.4f && ly < 9))
            {
                float way[3];
                for (int i = 0; i < LIDS; i++) lid_way(i * (LID_OPEN / (LIDS - 1)), lid_ways[i]);
                lid_way(lid.a, way);
                lid_spot(way, &lid_dx, &lid_dy);
                lid_dx = x - lid_dx;
                lid_dy = y - lid_dy;
                hand_w = 0;
                lid_hand = lid.held = true;
                lid.hand = lid.a;
                return;
            }
        }
        body_down(&b, x, y);
    }
    else if (what == PEN_GO)
    {
        const int dy = y - drag_y, far = abs(x - on_x) + abs(y - on_y);
        if (far > drag_px) drag_px = far;
        drag_x = x;
        drag_y = y;
        if (under >= 0)
        {
            // A thumb that slides on to the next key: a real way, not the edge between two.
            const int i = far >= 12 ? find(x, y, &lx, &ly) : -1;
            if (i >= 0 && i != under && i < K_RING && under < K_RING) { release(); press(i, lx, ly, true); on_x = x; on_y = y; }
            return;
        }
        if (whip_hand) { whip_to = clampf(whip_to - dy * .06f, 0, 3.2f); return; }
        if (lid_hand) return;
        if (view_ == HAND)
        {
            // Up and down moves along the keys, sideways takes the telephone in the fingers.
            if (!slide && drag_px > 7 && abs(y - on_y) >= abs(x - on_x)) { slide = 1; body_up(&b); b.homing = true; }
            if (slide) { look = clampf(look + dy * .031f, LOW, HIGH); look_to = look; look_wait = 0; return; }
            if (drag_px <= 22) return;
            set_view(TURN);
            b.homing = false;
            body_down(&b, x, y);
        }
        body_move(&b, x, y);
    }
    else
    {
        release();
        if (slide) { slide = 0; return; }
        if (whip_hand)
        {
            whip_hand = false;
            if (phone_keep.whip != (whip_to > 1.6f)) { phone_keep.whip = whip_to > 1.6f; toy_changed(); }
            return;
        }
        if (lid_hand) { lid_free(); return; }
        const bool tapped = drag_px < 6;
        body_up(&b);
        if (view_ == HAND) b.homing = true;
        else if (tapped)
        {
            const mt m = toy_mt();
            if (!is_open()) wake();                         // the outer screen lights up
            else if (gx_pick(&m, x, y, PHONE_KEYZ, &lx, &ly) && fabsf(lx) < 2.4f && ly < 0 && ly > -9.4f) { set_view(HAND); snd(S_DOME_UP, .5f, .7f, 0); }
        }
    }
}

// ---------------------------------------------------------------------------
// Buttons

static void lid_push(void)
{
    lid.held = lid_hand = false;
    if (lid.a > LID_OVER) { lid.w = -1500; lid.a = 44; if (view_ == HAND) set_view(TURN); }
    else { lid.w = 900; lid.a = 46; }
    snd(S_HINGE, .8f, 1, 0);
    if (toy_read) toy_read();
}
static void incoming(void)
{
    if (toy_read) toy_read();
    if (phone.state == RINGING) { hang(); return; }
    quiet();
    ring_stop();
    go_(RINGING);
    wake();
    if (!phone_keep.manner) song_start(ringing_own());
}
static void whip_move(void)
{
    whip_to = whip_to > 1.6f ? 0 : 3.2f;
    snd(S_ANTENNA, .8f, whip_to > 1 ? 1 : .9f, .3f);
    phone_keep.whip = whip_to > 1;
    toy_changed();
}

static const int8_t aim[4][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}};
static void thumb_at(int i, float *x, float *y)
{
    if (i >= KEYS_N) { *x = aim[i - KEYS_N][0] * .72f; *y = -2.1f + aim[i - KEYS_N][1] * .72f; }
    else { *x = phone_spot[i].x; *y = phone_spot[i].y; }
}
static void thumb_go(int dx, int dy)                        // to the nearest key that way
{
    float x0, y0, x, y, best = 1e9f;
    int to = thumb;
    thumb_at(thumb, &x0, &y0);
    for (int i = 0; i < SPOTS; i++)
    {
        if (i == K_RING || i == thumb) continue;
        thumb_at(i, &x, &y);
        const float along = (x - x0) * dx + (y - y0) * dy, aside = fabsf((x - x0) * dy) + fabsf((y - y0) * dx), d = along + aside * 1.7f;
        if (along > .2f && d < best) { best = d; to = i; }
    }
    if (to != thumb) snd(S_DOME_UP, .25f, 1.4f, 0);
    thumb = to;
    thumb_at(thumb, &x, &y);
    look_to = clampf(y - .2f, LOW, HIGH);
    look = look_to;
    look_wait = 0;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    static const uint16_t way[4] = {KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
    if (view_ == HAND)
    {
        // Lists and the song take the cross as the round key, everywhere else it leads the thumb.
        const bool list = phone.state == MENU || phone.state == MUSIC;
        for (int i = 0; i < 4; i++)
        {
            if (!(down & way[i])) continue;
            if (list) press(K_RING, aim[i][0] * .7f, aim[i][1] * .7f, false);
            else if (!thumb_on) { thumb_on = true; if (!(down & KEY_X)) thumb_go(aim[i][0], aim[i][1]); }
            else thumb_go(aim[i][0], aim[i][1]);
        }
        if (under == K_RING && (up & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN))) release();
        if (down & KEY_X)
        {
            release();
            const int i = phone.state == RINGING ? 12 : list ? K_OK : thumb;
            thumb_on = !list && phone.state != RINGING;
            if (i >= KEYS_N) press(K_RING, aim[i - KEYS_N][0] * .7f, aim[i - KEYS_N][1] * .7f, false);
            else press(i, 0, 0, false);
        }
        else if (up & KEY_X) release();
    }
    else
    {
        body_tilt(&b, held);
        if (down & KEY_X) incoming();
    }
    if (down & KEY_A) { release(); lid_push(); }
    if (down & KEY_Y)
    {
        release();
        if (!is_open()) wake();
        else set_view(view_ == HAND ? TURN : HAND);
        if (view_ == HAND) thumb_on = true;
    }
}

// ---------------------------------------------------------------------------
// Time

static void sing(void)
{
    if (!phone.song) return;
    song_time++;
    if (own_song)
    {
        // A sixteenth at 132 beats a minute is 27.3 steps. Round again after a pause; heard on its own, once.
        static int until;
        if (song_step < 0) { song_step = 0; until = 1; }
        if (song_time < until) return;
        if (song_step >= phone_keep.notes)
        {
            if (phone.state == RINGING && phone_keep.notes) { song_step = -1; song_time = -200; until = 0; return; }
            song_stop();
            return;
        }
        const int v = phone_keep.tune[song_step++];
        hear_note(v, .8f);
        song_time = 0;
        until = (300 << (v >> 5 & 3)) / 11;
        return;
    }
    const int t = song_time * 11 / 300;
    if (t == song_step) return;
    song_step = t;
    if (t >= PHONE_RING_STEPS)
    {
        if (phone.state != RINGING) { song_stop(); return; }
        song_time = song_step = 0;
    }
    for (unsigned i = 0; i < sizeof(phone_ring) / sizeof(*phone_ring); i++)
        if (phone_ring[i].at == song_step)
        {
            const int tool = phone_ring[i].tool;
            if (tool == 0) snd_take(S_PIANO, 0, .42f, two_12(phone_ring[i].tone), -.2f);
            else if (tool == 1) snd_take(S_BELL, 0, .66f, two_12(phone_ring[i].tone) * .397f, .1f);
            else snd_take(S_DRUM, tool - 2, tool == 4 ? .3f : .55f, 1, 0);
        }
}

static void call_goes_on(void)
{
    const int s = phone.since;
    const bool timed = !strcmp(phone.number, "116");
    const int answered = timed ? 2 * SECOND : 9 * SECOND;
    if (s > 120 && s < answered)                            // a tone for one second in three
    {
        const int t = s % (3 * SECOND);
        if (t == 121) both(440, .16f, 480, .16f);
        if (t == 361) quiet();
    }
    if (s == answered) { quiet(); if (timed) go_(TALK); phone.hold = dirty = true; }
    if (phone_home(phone.number) && s == 7 * SECOND) { quiet(); answer(); return; }
    if (phone.hold && phone.state == CALLING)
    {
        if (s == 13 * SECOND) { snd_tone(0, 1000, .25f); tone_end = phone.clock + 120; }
        if (s > 15 * SECOND) { hang(); notice(TX("통화가 끊겼습니다", "The call has ended"), ""); }
    }
}

static void step(void)
{
    body_step(&b);
    phone.clock++;
    phone.since++;
    if (lid.held || lid.w != 0 || (lid.a > 0 && lid.a < LID_OPEN))
    {
        const lid_hit_t h = lid_step(&lid, DT);
        moving = true;
        // Both stops push the whole telephone. It gives way and comes back to where the hand left it.
        if (h.shut > 60)
        {
            snd(S_LID_SHUT, clampf(h.shut / 1150, .12f, 1), 1.04f - clampf(h.shut / 9000, 0, .1f), 0);
            body_nod(&b, 0, clampf(h.shut / 700, 0, 1.6f));
            if (h.shut > 500 && phone_keep.charm != CHARM_NONE) snd_in(5, S_BEAD, .3f, .9f, .3f);
            if (phone.state != RINGING)
            {
                const bool talking = phone.state == TALK || phone.state == CALLING;
                hang();
                if (talking) snd_in(20, S_BELL, .25f, .8f, 0);
            }
            phone.lamp = 3 * SECOND;
            quiet();
            phone.locked = false;
        }
        if (h.open > 60)
        {
            snd(S_LID_OPEN, clampf(h.open / 1300, .12f, 1), 1, 0);
            body_nod(&b, 0, -clampf(h.open / 1100, 0, 1.2f));
            wake();
            if (phone.state == RINGING) answer();
        }
        if (h.over && lid.held) snd(S_HINGE, .5f, .9f, 0);
        if (!lid.held && lid.a >= LID_OPEN && lid.w > -40) { lid.a = LID_OPEN; lid.w = 0; }     // at rest against its spring
        if (!lid.held && lid.a <= 0 && lid.w <= 0) lid.w = 0;
    }
    if (phone.lamp > 0 && --phone.lamp == 0) dirty = true;
    if (under >= 0)
    {
        if (tone_end && phone.clock - press_t < 84 && tone_end < phone.clock + 2) tone_end = phone.clock + 2;   // the tone lasts while it is held
        if (!long_done && phone.clock - press_t > 216) { long_done = 1; if (under != K_RING && (!barred() || face[under] == '#')) work_long(face[under]); }
    }
    if (look_wait > 0 && under < 0 && --look_wait == 0) look = look_to;
    if (tone_end && phone.clock >= tone_end) quiet();
    sing();
    if (buzz_t > 0)
    {
        buzz_t--;
        shake_ = buzz_t ? sinf(phone.clock * 4.95f) * .030f * (buzz_t > 28 ? 1 : buzz_t / 28.f) : 0;
        if (strapped && (phone.clock & 15) == 0) beads.p[4][0] += BEAD_ONE / 20;
    }
    const int s = phone.since;
    switch (phone.state)
    {
    case RINGING:
        if (phone_keep.manner && s % (2 * SECOND) == 1) buzz_t = 270;       // one second on, one off
        if (s % 60 == 0) dirty = true;
        if (s > 24 * SECOND) { hang(); notice(TX("부재중 전화 1통", "1 missed call"), TX("집", "Home")); }
        break;
    case CALLING: call_goes_on(); if (s % 80 == 0) dirty = true; break;
    case TALK:
        if (s % SECOND == 0) dirty = true;
        if (phone.hold && s % 24 == 0)                      // the speaking clock: a pip every second, a long one on the ten
        {
            int y, m, d, h, min, sec;
            clock_now(&y, &m, &d, &h, &min, &sec);
            if (sec != last_second)
            {
                last_second = sec;
                snd_tone(0, sec % 10 ? 440 : 880, .26f);
                tone_end = phone.clock + (sec % 10 ? 20 : 180);
                dirty = true;
            }
        }
        if (!phone.hold && s == 11 * SECOND) { hang(); notice(TX("통화 시간", "Call time"), "0:11"); }
        break;
    case NOTICE: if (s > 420) go_(IDLE); break;
    case SENDING:
        if (s % 24 == 0) dirty = true;
        if (s == 400) { snd(S_BELL, .6f, 1, 0); snd_in(30, S_BELL, .6f, 1.335f, 0); notice(TX("쪽지를 보냈습니다", "Memo sent"), ""); }
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// A picture

static void console_shut(void)                              // the console folds too: shutting it hangs up, opening it answers
{
    if (phone.state == TALK || phone.state == CALLING) hang();
    under = -1;                                             // whatever was held: no sound of it in the dark
    lid.held = lid_hand = false;
    lid.a = 60;
    lid.w = 500;
    wake();
}

static void screens(void)                                   // what makes the two small screens draw again
{
    static int minute, bars_;
    static bool played;
    int y, m, d, h, min, sec;
    if (phone.clock % 60 < 5)
    {
        clock_now(&y, &m, &d, &h, &min, &sec);
        if (min != minute) { minute = min; dirty = true; }
        if (phone.state == MUSIC && tune()->playing) dirty = true;
    }
    const tune_t *t = tune();
    if (t->playing != played || (t->valid && t->id != title_of)) { played = t->playing; title_of = t->id; dirty = true; }
    const int out = phone.whip > 1.5f, open = is_open();
    if (out != bars_) { bars_ = out; dirty = true; }
    if (open != phone.open) { phone.open = open; dirty = true; }
    if (phone.state == WRITE) sms_tick(&phone.sms);
    if (phone.state == WRITE || phone.state == MAKE)
    {
        const bool on = phone.clock / 120 & 1;
        if (on != phone.blink) { phone.blink = on; dirty = true; }
    }
    if (!dirty && (phone.clock & 31) < 4 && (phone.open || phone.lamp > 0) && !phone.off && lcd_roll()) dirty = true;
    if (!dirty) return;
    dirty = false;
    lcd_draw();
    if (view_ == TURN || cam[3] > 14.4f) { lcd_shrink(); live = true; }
    toy_top();
}

static void strap(const mt *m)
{
    if (phone_keep.charm == CHARM_NONE || (view_ == HAND && cam[3] < 18)) { strapped = false; return; }
    int32_t at[3];
    for (int j = 0; j < 3; j++)
        at[j] = (int32_t)(((int64_t)m->m[j][0] * (int)(-2.34f * 65536) + (int64_t)m->m[j][1] * (int)(-.42f * 65536) + (int64_t)m->m[j][2] * (int)(-.1f * 65536)) >> 12) + m->m[j][3] * 16;
    if (!strapped) { beads_reset(&beads, at, (int32_t)(LINK * BEAD_ONE)); strapped = true; }
    int fast = 0;
    for (int i = 0; i < 2; i++) { const int v = beads_step(&beads, at, (int32_t)(LINK * BEAD_ONE)); if (v > fast) fast = v; }
    if (bead_wait > 0) bead_wait--;
    else if (fast > 24) { snd(S_BEAD, clampf((fast - 16) * .009f, .08f, .8f), 1, -.3f); bead_wait = 4 + (int)(toy_random() * 5); }
}

static void lamps(void)                                     // the light behind the keys: other colours for the same picture
{
    bool on = phone.lamp > 0 && is_open();
    if (phone.state == RINGING && (phone.clock / 60 & 1)) on = false;
    const int now_ = (on ? 1 : 0) | language_en << 1 | (under + 1) << 2;
    if (now_ != lit_as)
    {
        lit_as = now_;
        const uint32_t set = language_en ? 64 : 0;
        for (int i = 0; i < PHONE_KEY_PAL_N; i++)
        {
            const bool down = i == under;                 // the light runs out round the key that is down
            gx_word(phone_key_pal[i], PHONE_CAPS_TPAL + set + (on && !down ? 32 : 0));
            gx_word(phone_key_lit[i], 0x8000 | RGB15(6, 6, 6) | (uint32_t)(on ? down ? RGB15(20, 22, 26) : RGB15(13, 14, 17) : down ? RGB15(5, 5, 6) : 0) << 16);
        }
        gx_word(phone_gap_pal[0], PHONE_CAPS_TPAL + (on ? 32 : 0));
        gx_word(phone_gap_lit[0], (uint32_t)(on ? RGB15(8, 9, 12) : 0) << 16);
        gx_word(phone_far_pal[0], PHONE_FIELD_TPAL + (on ? 32 : 0));
        gx_word(phone_far_lit[0], (uint32_t)(on ? RGB15(11, 12, 15) : 0) << 16);
    }
    gx_word(phone_lcd_ink[0], phone.off ? RGB15(9, 10, 11) : phone.lamp > 0 ? RGB15(31, 31, 31) : RGB15(14, 15, 15));
    gx_word(phone_out_ink[0], phone.lamp > 0 ? RGB15(31, 31, 31) : RGB15(22, 23, 23));
}

static void frame(void)
{
    // Where the eye goes: the keys in the hand, or all of it.
    float to[4] = {0, look, .3f, 13.2f};
    if (view_ == TURN) { eye_at(lid.a, &to[1], &to[3]); to[2] = .5f; }
    for (int i = 0; i < 4; i++)
    {
        const float d = to[i] - cam[i];
        cam[i] = fabsf(d) < .002f ? to[i] : cam[i] + d * (view_ == TURN ? .12f : .16f);
    }
    if (lid_hand)
    {
        const float was = lid.hand;
        lid.hand = lid_aim();
        hand_w += ((lid.hand - was) * 60 - hand_w) * .6f;
    }
    phone.whip += (whip_to - phone.whip) * (whip_hand ? .5f : .25f);
    for (int i = 0; i < KEYS_N; i++)                        // a key is down within a picture and comes back a little slower
    {
        const int want = i == under ? 256 : 0;
        if (depth[i] == want) continue;
        depth[i] += (want - depth[i]) * (want ? 230 : 150) >> 8;
        if (abs(depth[i] - want) < 6) depth[i] = want;
    }
    snd_loop(0, S_VIBRATE, phone.state == RINGING && phone_keep.manner && buzz_t > 30 ? 1 : 0, 1);
    screens();
    if (moving) { moving = false; toy_top(); }
}

static void draw(void)
{
    lamps();
    const mt m = toy_mt();
    strap(&m);
    gx_begin(cam[3], 0, 0);
    mt q, r;
    const bool all = view_ == TURN || cam[3] > 18;
    if (all)
    {
        q = mt_move(b.at[0] + .8f, b.at[1] - 1.6f, -7.5f);
        r = mt_scale(1.25f, .7f + lid.a / LID_OPEN * .75f, 1);
        q = mt_mul(&q, &r);
        gx_part(&q, &phone_part[PHONE_SHADOW]);
    }
    gx_part(&m, &phone_part[PHONE_BASE]);
    if (cam[3] > 15)
    {
        q = mt_move(1.55f, .02f, -.62f);
        q = mt_mul(&m, &q);
        gx_part(&q, &phone_part[PHONE_COLLAR]);
        r = mt_move(0, .30f + phone.whip, 0);
        r = mt_mul(&q, &r);
        gx_part(&r, &phone_part[PHONE_WHIP]);
    }
    if (cam[3] > 20)
    {
        if (lid.a > 12) { q = mt_move(0, 0, PHONE_KEYZ); q = mt_mul(&m, &q); gx_part(&q, &phone_part[PHONE_PAD]); }
    }
    else for (int i = 0; i < KEYS_N; i++)
    {
        const float d = depth[i] / 256.f;
        q = mt_move(phone_spot[i].x, phone_spot[i].y, PHONE_KEYZ - d * .12f);
        if (depth[i])
        {
            const mt u = mt_turn(1, lean[0] / (phone_spot[i].w + .1f) * 7 * d), v = mt_turn(0, -lean[1] / (phone_spot[i].h + .1f) * 7 * d);
            q = mt_mul(&q, &u);
            q = mt_mul(&q, &v);
        }
        q = mt_mul(&m, &q);
        gx_part(&q, &phone_part[phone_spot[i].part]);
    }
    if (thumb_on && view_ == HAND && cam[3] < 16 && phone.state != MENU && phone.state != MUSIC && phone.state != RINGING)
    {
        // A frame round the key under the thumb.
        float x, y;
        thumb_at(thumb, &x, &y);
        const float w = (thumb < KEYS_N ? phone_spot[thumb].w : .24f) + .05f, h = (thumb < KEYS_N ? phone_spot[thumb].h : .24f) + .05f, z = PHONE_KEYZ + (thumb >= K_RING ? .24f : .10f), e = .07f;
        gx_plain(&m, BOTH, RGB15(31, 18, 4), RGB15(20, 11, 2));
        gx_strip(QUAD_STRIP);
        nrm(0, 0, 1);
        for (int i = 0; i < 5; i++)
        {
            const float sx = (i & 3) == 0 || (i & 3) == 3 ? -1 : 1, sy = (i & 3) < 2 ? -1 : 1;
            vtx(x + sx * w, y + sy * h, z);
            vtx(x + sx * (w + e), y + sy * (h + e), z);
        }
        gx_done();
    }
    if (cam[3] > 14.4f) { q = lid_mt(&m); gx_part(&q, &phone_part[PHONE_LID]); }
    if (all && strapped)
    {
        for (int i = 1; i < BEADS_N - 1; i++)
        {
            const int32_t *p = beads.p[i];
            q = mt_one;
            for (int k = 0; k < 3; k++) q.m[k][3] = p[k] >> 4;
            gx_part(&q, &phone_part[PHONE_BEAD0 + i % 5]);
        }
        const int32_t *e = beads.p[BEADS_N - 1], *f = beads.p[BEADS_N - 2];
        const float a = atan2f((float)(e[0] - f[0]), (float)(f[1] - e[1])) * 57.2958f;
        q = mt_one;
        for (int k = 0; k < 3; k++) q.m[k][3] = e[k] >> 4;
        q.m[1][3] += (int)(.3f * 4096);
        r = mt_turn(2, a);
        q = mt_mul(&q, &r);
        r = mt_turn(1, a * 1.5f + 14);
        q = mt_mul(&q, &r);
        gx_part(&q, &phone_part[phone_keep.charm == CHARM_HEART ? PHONE_HEART : PHONE_STAR]);
    }
}

static void vblank(void) { if (live && lcd_live()) live = false; }

// ---------------------------------------------------------------------------
// The upper sheet: the lid with its screen as large as it is, and a few facts

enum { LID_X = 14, LID_Y = 44, LID_WIDE = 152, LID_TALL = 138, GX = 26, GY = 49, FACTS = 172, FACT_W = 70 };

static void lcd_show(bool dim)
{
    gfx_dirty(TOP, GX, GY, LCD_W, LCD_H);
    uint16_t *fb = utext_fb(TOP) + GY * 256 + GX;
    for (int y = 0; y < LCD_H; y++)
    {
        const uint32_t *f = (const uint32_t *)(lcd_pix + y * LCD_ROW);
        uint32_t *o = (uint32_t *)(fb + y * 256);
        for (int x = 0; x < LCD_W / 2; x++) o[x] = dim ? 0x80008000 | (f[x] >> 1 & 0x3DEF3DEF) : f[x];
    }
}

static void fact(int i, const char *what, const char *value)
{
    row(2 + i * 2, FACTS, 46 + i * 34, FACT_W, what, T->sub, LEFT);
    row(3 + i * 2, FACTS, 60 + i * 34, FACT_W, value, T->text, LEFT);
}

static void top(bool all)
{
    static unsigned shown;
    static bool was_dim;
    const bool open = phone.open, dim = phone.lamp <= 0 && !phone.off;
    const uint16_t pink = INK(246, 176, 196), edge = INK(204, 128, 152), pearl = INK(226, 224, 232), dark = INK(40, 42, 50), slot = INK(110, 104, 116);
    if (area(0, LID_X, LID_Y, LID_WIDE, LID_TALL, open | 2, all))
    {
        rect(TOP, LID_X, LID_Y, LID_WIDE, LID_TALL, edge);
        rect(TOP, LID_X + 1, LID_Y, LID_WIDE - 2, LID_TALL, pink);
        if (open)
        {
            rect(TOP, LID_X + 4, LID_Y, LID_WIDE - 8, LID_TALL, pearl);
            rrect(TOP, LID_X + 7, LID_Y, LID_WIDE - 14, LID_TALL, dark);
        }
        else
        {
            for (int r = 0; r < 3; r++) ring2(LID_X + LID_WIDE / 2, 167, 0, 13 - r * 4, r == 0 ? INK(206, 210, 218) : r == 1 ? dark : INK(70, 80, 130));
            rrect(TOP, 34, 74, 112, 70, dark);
            for (int i = 0; i < 5; i++) { const int h = 14 - abs(i - 2) * 4; rect(TOP, 81 + i * 4, 58 - h / 2, 2, h, slot); }
        }
        shown = lcd_count - 1;
    }
    if (lcd_pix && (shown != lcd_count || dim != was_dim || all))
    {
        shown = lcd_count;
        was_dim = dim;
        if (open) lcd_show(dim);
        else
            for (int y = 0; y < OUT_H; y++)
                for (int x = 0; x < OUT_W; x++) rect(TOP, 42 + x * 2, 82 + y * 2, 2, 2, lcd_out[y * LCD_ROW + x]);
    }
    char t[32], u[32];
    snprintf(t, sizeof(t), "%d°", (int)(lid.a + .5f));
    fact(0, TX("덮개", "Lid"), t);
    if (phone_keep.manner) fact(1, TX("버튼음", "Key tone"), TX("진동", "silent"));
    else
    {
        if (tones[1] > 0) snprintf(u, sizeof(u), "%d+%d", (int)tones[0], (int)tones[1]);
        else if (tones[0] > 0) snprintf(u, sizeof(u), "%d Hz", (int)(tones[0] + .5f));
        else snprintf(u, sizeof(u), "%s", phone_tone_word(phone_keep.tone));
        fact(1, tones[1] > 0 ? TX("버튼음 Hz", "Tones, Hz") : TX("버튼음", "Key tone"), u);
    }
    snprintf(t, sizeof(t), TX("%d초", "%d s"), (phone.lamp + SECOND - 1) / SECOND);
    fact(2, TX("불빛", "Light"), phone.lamp > 0 ? t : TX("꺼짐", "off"));
    snprintf(t, sizeof(t), "%d.%d cm", (int)(phone.whip * 10 + .5f) / 10, (int)(phone.whip * 10 + .5f) % 10);
    fact(3, TX("안테나", "Antenna"), t);
}

// ---------------------------------------------------------------------------
// START

static int menu(const char *items[3])
{
    items[0] = whip_to > 1.6f ? TX("안테나 넣기", "Antenna in") : TX("안테나 빼기", "Antenna out");
    items[1] = phone.state == RINGING ? TX("전화 끊기", "Hang up") : TX("전화 오게 하기", "Let it ring");
    items[2] = phone_keep.charm == CHARM_STAR ? TX("고리 장식: 별", "Charm: star") : phone_keep.charm == CHARM_HEART ? TX("고리 장식: 하트", "Charm: heart") : TX("고리 장식: 없음", "Charm: none");
    return 3;
}
static void chosen(int i)
{
    if (i == 0) { if (view_ == HAND) set_view(TURN); whip_move(); }
    else if (i == 1) incoming();
    else
    {
        phone_keep.charm = (phone_keep.charm + 1) % CHARMS;
        strapped = false;
        if (view_ == HAND) set_view(TURN);
        snd(S_BEAD, .8f, 1, -.3f);
        toy_changed();
    }
}

static void taste(void)
{
    snd(S_DOME, 1, 1, 0);
    both(770, .215f, 1336, .27f);
    tone_end = phone.clock + 40;
    snd_in(40, S_DOME_UP, 1, 1, 0);
}
static void forget(void) { memset(&phone_keep, 0, sizeof(phone_keep)); lcd_close(); enter(); }

const toy_t toy_phone = {
    .id = "phone", .make = PHONE_MAKE, .ko = "접는 전화기", .en = "Folding phone",
    .tip_ko = {"글쇠|톡, 또는 꾹", "A · Y|접기 · 멀리 보기", "십자 · X|글쇠 고르기 · 누르기"},
    .tip_en = {"Keys|tap or hold", "A · Y|fold · step back", "Cross · X|choose, press a key"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .dark = console_shut, .top = top, .whole = true,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &phone_keep, .save_size = sizeof(phone_keep)};
