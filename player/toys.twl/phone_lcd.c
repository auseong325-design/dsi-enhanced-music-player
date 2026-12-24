// The two screens of the folding telephone, drawn dot by dot with the
// player's own letters: 65,000 colours of 2004 and a very small picture.
#include "phone.h"
#include "gen/phone.h"
#include "../arm9/source/app.h"
#include "../arm9/source/utext.h"

enum { ROWS = LCD_H + 16, SMALL = 32, GLASS_W = 64, GLASS_H = 32, SOFT = 114, ALL = LCD_ROW * ROWS + SMALL * SMALL + GLASS_W * GLASS_H };
static const uint16_t WHITE_ = INK(250, 250, 250), DARK = INK(28, 40, 84), BLUE_ = INK(58, 104, 176), PALE = INK(226, 238, 250), ROSE = INK(214, 70, 110), NIGHT = INK(30, 40, 84), GREY = INK(120, 140, 170);
static uint16_t *block, *px, *small, *glass;    // px: the inner screen on the left, the outer one beside it, below them a line to roll titles in
static unsigned roll_at;
static bool rolling;
const uint16_t *lcd_pix, *lcd_out;
unsigned lcd_count;

bool lcd_open(void)
{
    if (!block) block = big_alloc(ALL * 2);
    if (block) memset(block, 0, ALL * 2);
    px = block;
    small = block ? block + LCD_ROW * ROWS : NULL;
    glass = block ? small + SMALL * SMALL : NULL;
    lcd_pix = px;
    lcd_out = px ? px + LCD_W : NULL;
    roll_at = 0;
    return block != NULL;
}

void lcd_close(void)
{
    free(block);
    block = px = small = glass = NULL;
    lcd_pix = lcd_out = NULL;
}

// ---------------------------------------------------------------------------
// Boxes, letters, numerals

static void box_(int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) px[j * LCD_ROW + i] = c;
}

static void say(int x, int y, const char *t, uint16_t c)
{
    const int end = x < LCD_W ? LCD_W : LCD_W + OUT_W;
    utext_draw(UTEXT_OFFSCREEN, FONT_12, x, y, end - x, t, c);
}
static int wide(const char *t) { return utext_width(t); }
static void mid(int x, int y, const char *t, uint16_t c) { const int w = wide(t); say(w > LCD_W && x < LCD_W ? 0 : x - w / 2, y, t, c); }
static void right(int x, int y, const char *t, uint16_t c) { say(x - wide(t), y, t, c); }

typedef struct { const uint16_t *rows; uint8_t w, h, step; } face_t;
static const face_t big = {phone_big, 14, 24, 16}, middle = {phone_mid, 9, 16, 11}, low = {phone_low, 7, 11, 8};
static int numeral_step(const face_t *f, char c) { return c == ':' ? f->step * 5 / 8 : c == '-' ? f->step * 6 / 8 : f->step; }
static int numerals_wide(const face_t *f, const char *t) { int w = 0; for (; *t; t++) w += numeral_step(f, *t); return w - (f->step - f->w); }
static void numerals(const face_t *f, int x, int y, const char *t, uint16_t c)
{
    for (; *t; t++)
    {
        const int k = *t == ':' ? 10 : *t == '-' ? 11 : *t - '0', step = numeral_step(f, *t);
        if (k < 0 || k > 11) continue;
        const uint16_t *r = f->rows + k * f->h;
        const int at = x - (f->step - step) / 2;
        for (int j = 0; j < f->h; j++)
            for (int i = 0, bits = r[j]; bits; i++, bits >>= 1)
                if ((bits & 1) && at + i >= 0 && at + i < LCD_W + OUT_W) px[(y + j) * LCD_ROW + at + i] = c;
        x += step;
    }
}

static const uint8_t note_[8] = {0x7C, 0x44, 0x44, 0x44, 0x77, 0x77, 0x22, 0}, lock_[8] = {0x1C, 0x22, 0x22, 0x7F, 0x77, 0x7F, 0x7F, 0},
    play_[8] = {0x03, 0x0F, 0x3F, 0x7F, 0x3F, 0x0F, 0x03, 0}, pause_[8] = {0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0};
static void stamp_(const uint8_t *rows, int x, int y, uint16_t c)
{
    for (int j = 0; j < 8; j++) for (int i = 0; i < 7; i++) if (rows[j] >> i & 1) px[(y + j) * LCD_ROW + x + i] = c;
}
static void round_(int cx, int cy, int r1, int r0, uint16_t c)
{
    for (int y = -r1; y <= r1; y++)
        for (int x = -r1; x <= r1; x++)
        {
            const int d = x * x + y * y;
            if (d <= r1 * r1 + r1 && (r0 == 0 || d >= r0 * r0) && cy + y < SOFT && cx + x >= 0 && cx + x < LCD_W) px[(cy + y) * LCD_ROW + cx + x] = c;
        }
}

// A line of w dots. What is longer goes round, as titles did on such screens.
static void roll(int x, int y, int w, const char *t, uint16_t ink, uint16_t paper, bool centre)
{
    enum { GAP = 26, TALL = 13 };
    box_(x, y, w, TALL, paper);
    const int n = wide(t);
    if (n <= w) { utext_draw(UTEXT_OFFSCREEN, FONT_12, centre ? x + (w - n) / 2 : x, y, w + 1, t, ink); return; }
    rolling = true;
    const int off = (int)(roll_at * 4 % (unsigned)(n + GAP));
    uint16_t *line = px + LCD_H * LCD_ROW;
    for (int j = 0; j < 16; j++) memset(line + j * LCD_ROW, 0, w * 2);
    utext_draw(UTEXT_OFFSCREEN, FONT_12, -off, LCD_H + 1, n + 1, t, ink);
    if (n + GAP - off < w) utext_draw(UTEXT_OFFSCREEN, FONT_12, n + GAP - off, LCD_H + 1, n + 1, t, ink);
    for (int j = 0; j < TALL; j++)
        for (int i = 0; i < w; i++)
        {
            const uint16_t c = line[(j + 1) * LCD_ROW + i];
            if (c & 0x8000) px[(y + j) * LCD_ROW + x + i] = c;
        }
}

// ---------------------------------------------------------------------------
// The inner screen

static int year, month, day, hour, minute, second;
static int hour12(void) { return hour % 12 ? hour % 12 : 12; }
static const char *half_day(void) { return hour < 12 ? TX("오전", "AM") : TX("오후", "PM"); }
static const char *week_day(void)
{
    static const char *const ko[7] = {"일", "월", "화", "수", "목", "금", "토"}, *const en[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const uint8_t add[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    const int m = month < 1 || month > 12 ? 1 : month, y = m < 3 ? year - 1 : year, k = (int)((unsigned)(y + y / 4 - y / 100 + y / 400 + add[m - 1] + day) % 7);
    return language_en ? en[k] : ko[k];
}

static void bars(int x, int y, int n, uint16_t ink, uint16_t pale)
{
    for (int i = 0; i < 4; i++) box_(x + i * 3, y + 6 - i * 2, 2, 3 + i * 2, i < n ? ink : pale);
}
static int charge(void) { const int b = now()->battery; return b < 0 ? 3 : (b + 3) / 4; }

static void night(int y0, int y1)
{
    const uint8_t *w = pack.data + PHONE_WALL_AT, *f = w + 512 + y0 * LCD_W;
    const uint16_t *pal = (const uint16_t *)w;
    for (int y = y0; y < y1; y++, f += LCD_W)
        for (int x = 0; x < LCD_W; x++) px[y * LCD_ROW + x] = pal[f[x]];
}

static void status(void)
{
    const bool home = phone.state == IDLE;
    const uint16_t strip = home ? NIGHT : BLUE_;
    box_(0, 0, LCD_W, 14, strip);
    bars(3, 2, phone.whip > 1.5f ? 4 : 3, WHITE_, home ? INK(76, 90, 140) : INK(110, 150, 206));
    int x = 22;
    if (tune()->playing) { stamp_(note_, x, 3, INK(255, 226, 150)); x += 12; }
    if (phone_keep.manner) { say(x, 1, TX("진동", "Vib"), INK(255, 226, 150)); x += 28; }
    if (phone.locked) stamp_(lock_, x, 3, WHITE_);
    // Its battery is the console's.
    box_(106, 3, 17, 8, WHITE_);
    box_(107, 4, 15, 6, strip);
    box_(123, 5, 2, 4, WHITE_);
    const int n = charge();
    for (int i = 0; i < n; i++) box_(108 + (3 - i) * 3 + (3 - i > 0), 5, 3, 4, n == 1 ? INK(255, 120, 110) : WHITE_);
}

static void soft(const char *l, const char *r)
{
    box_(0, SOFT, LCD_W, 14, phone.state == IDLE ? NIGHT : BLUE_);
    say(5, SOFT + 1, l, WHITE_);
    right(123, SOFT + 1, r, WHITE_);
}

static void hyphen(const char *d, char *o)                    // as numbers are written in Korea
{
    const int n = (int)strlen(d), a = d[0] != '0' ? 0 : d[1] == '2' ? 2 : 3, rest = n - a;
    if ((n <= 4 && a != 2) || a >= n) { strcpy(o, d); return; }
    const int m = rest <= 4 ? rest : rest <= 7 ? 3 : 4;
    int p = 0;
    if (a) { memcpy(o, d, a); p = a; o[p++] = '-'; }
    memcpy(o + p, d + a, m);
    p += m;
    if (rest > m) { o[p++] = '-'; strcpy(o + p, d + a + m); }
    else o[p] = 0;
}
static bool plain(const char *t) { for (; *t; t++) if ((*t < '0' || *t > '9') && *t != '-') return false; return true; }
static const char *person(const char *n) { return phone_home(n) ? TX("집", "Home") : n; }

static void draw_idle(void)
{
    char t[64];
    night(14, SOFT);
    snprintf(t, sizeof(t), "%d:%02d", hour12(), minute);
    const int x = 64 - numerals_wide(&big, t) / 2;
    for (int i = 0; i < 2; i++) numerals(&big, x + 1 + i, 23 + i, t, INK(20, 28, 64));
    numerals(&big, x, 22, t, WHITE_);
    if (language_en) snprintf(t, sizeof(t), "%s  %s %d/%d", half_day(), week_day(), month, day);
    else snprintf(t, sizeof(t), "%s %d월 %d일 (%s)", half_day(), month, day, week_day());
    mid(65, 53, t, INK(20, 28, 64));
    mid(64, 52, t, WHITE_);
    const tune_t *s = tune();
    if (phone.song) { box_(14, 68, 100, 15, NIGHT); mid(64, 69, TX("♪ 벨소리", "♪ Ringtone"), WHITE_); }
    else if (s->playing)
    {
        box_(8, 68, 112, 15, NIGHT);
        stamp_(note_, 11, 72, INK(255, 226, 150));
        roll(22, 69, 94, s->title, WHITE_, NIGHT, false);
    }
    soft(TX("메뉴", "Menu"), TX("쪽지", "Memo"));
}

static void draw_dial(void)
{
    const char *n = phone.number;
    char t[32];
    const bool hand = n[0] == '0' && n[1] == '1';
    say(6, 19, strlen(n) < 3 ? TX("번호", "Number") : hand ? TX("휴대 전화", "Mobile") : n[0] == '0' ? n[1] == '2' ? TX("서울", "Seoul") : TX("지역 번호", "Long distance") :
        !strcmp(n, "116") ? TX("시각 안내", "Speaking clock") : TX("번호", "Number"), BLUE_);
    hyphen(n, t);
    if (!plain(t)) right(122, 60, t, DARK);                 // with a star or a hash
    else if (numerals_wide(&middle, t) <= 122) numerals(&middle, 124 - numerals_wide(&middle, t), 60, t, DARK);
    else
    {
        char *cut = strrchr(t, '-');
        numerals(&middle, 124 - numerals_wide(&middle, cut), 74, cut, DARK);
        *cut = 0;
        numerals(&middle, 124 - numerals_wide(&middle, t), 50, t, DARK);
    }
    soft(TX("메뉴", "Menu"), TX("지움", "Clear"));
}

static void draw_call(void)
{
    char t[32];
    if (phone_home(phone.number)) strcpy(t, person(phone.number));
    else hyphen(phone.number, t);
    mid(64, 22, t, DARK);
    if (!phone.hold)
    {
        mid(64, 46, TX("거는 중", "Calling"), BLUE_);
        for (int i = 0; i < 1 + phone.since / 80 % 4; i++) box_(46 + i * 10, 70, 6, 6, BLUE_);
    }
    else
    {
        static const char *const ko[4] = {"전화를 받지 않아", "소리샘으로 연결되며", "'삐' 소리 후 통화료가", "부과됩니다"}, *const en[4] = {"No answer.", "Leave a message", "after the tone.", "Charges apply."};
        for (int i = 0; i < 4; i++) mid(64, 44 + i * 16, language_en ? en[i] : ko[i], DARK);
    }
    soft("", TX("끊기", "End"));
}

static void draw_talk(void)
{
    char t[48];
    if (phone.hold)                                         // 116: the speaking clock
    {
        mid(64, 18, TX("116 시각 안내", "116 Speaking clock"), DARK);
        snprintf(t, sizeof(t), TX("%s %d시", "%s %d o'clock"), half_day(), hour12());
        mid(64, 36, t, DARK);
        snprintf(t, sizeof(t), "%02d:%02d", minute, second);
        numerals(&middle, 64 - numerals_wide(&middle, t) / 2, 57, t, BLUE_);
        mid(64, 84, TX("뚜- 소리에 맞추세요", "Set it by the pips"), DARK);
    }
    else
    {
        static const char *const ko[4] = {"여보세요?", "어디쯤이야?", "들어올 때 두부 한 모", "사 와. 밥 차려 놨어."}, *const en[4] = {"Hello?", "Where are you?", "Bring some tofu.", "Dinner is ready."};
        const int s = phone.since / 240;
        mid(64, 17, TX("집", "Home"), DARK);
        snprintf(t, sizeof(t), "0:%02d", s);
        mid(64, 31, t, BLUE_);
        for (int i = 0; i < 4; i++) if (s >= 1 + i * 2) say(8, 49 + i * 16, language_en ? en[i] : ko[i], DARK);
    }
    soft("", TX("끊기", "End"));
}

static void draw_ringing(void)
{
    mid(64, 18, TX("전화가 왔어요", "Incoming call"), ROSE);
    const char *who = TX("집", "Home");
    utext_draw(UTEXT_OFFSCREEN, FONT_16, 64 - utext_width_font(FONT_16, who) / 2, 38, 64, who, DARK);
    const int r = 6 + phone.clock / 20 % 4 * 4;
    for (int i = 0; i < 2; i++) round_(64, 84, r + i * 8, r + i * 8 - 1, ROSE);
    round_(64, 84, 3, 0, ROSE);
    soft(TX("받기", "Answer"), TX("끊기", "Reject"));
}

static void draw_menu(void)
{
    char t[MENU_LINES][40];
    snprintf(t[MENU_TONE], 40, TX("1 버튼음: %s", "1 Keys: %s"), phone_tone_word(phone_keep.tone));
    snprintf(t[MENU_RING], 40, "2 %s", phone.song ? TX("벨소리 멈추기", "Stop the ringtone") : TX("벨소리 듣기", "Play the ringtone"));
    snprintf(t[MENU_WRITE], 40, "3 %s", TX("쪽지 쓰기", "Write a memo"));
    snprintf(t[MENU_MANNER], 40, "4 %s", phone_keep.manner ? TX("매너 모드 끄기", "Sound on") : TX("매너 모드 켜기", "Silent mode"));
    snprintf(t[MENU_MUSIC], 40, "5 %s", TX("노래", "Music"));
    snprintf(t[MENU_MAKE], 40, "6 %s", TX("벨소리 만들기", "Make a ringtone"));
    for (int i = 0; i < MENU_LINES; i++)
    {
        const bool on = i == phone.menu_at;
        if (on) box_(3, 16 + i * 16, 122, 16, BLUE_);
        say(9, 18 + i * 16, t[i], on ? WHITE_ : DARK);
    }
    soft(TX("선택", "Select"), TX("이전", "Back"));
}

static void draw_write(void)
{
    const sms_t *m = &phone.sms;
    char t[32];
    static const char *const mode[SMS_MODES] = {"한글", "ABC", "123"};
    say(6, 16, mode[m->mode], BLUE_);
    snprintf(t, sizeof(t), "%d/%d", sms_bytes(m), SMS_BYTES);
    right(122, 16, t, DARK);
    box_(3, 30, 122, 82, WHITE_);
    const int at = m->e.caret + (sms_dots(m) ? 3 : 0);     // both signs for dots have three bytes
    int x = 7, y = 33, cx = x, cy = y;
    for (const char *p = m->text;;)
    {
        if (p - m->text == at) { cx = x; cy = y; }
        if (!*p) break;
        char c[8] = {0};
        const int n = (*p & 0x80) == 0 ? 1 : (*p & 0xE0) == 0xC0 ? 2 : 3;
        for (int i = 0; i < n && p[i]; i++) c[i] = p[i];
        const int w = wide(c);
        if (x + w > 121) { x = 7; y += 15; if (cx + 1 > 121) { cx = x; cy = y; } }
        if (y + 14 <= 112) say(x, y, c, DARK);
        x += w;
        p += strlen(c);
    }
    if (phone.blink && cy + 13 <= 112) box_(cx, cy, 1, 13, ROSE);
    soft(TX("보내기", "Send"), TX("지움", "Clear"));
}

static void draw_sending(void)
{
    mid(64, 28, TX("보내는 중", "Sending"), DARK);
    int x = 20 + phone.since / 6;
    if (x > 90) x = 90;
    box_(x, 60, 22, 15, BLUE_);
    box_(x + 1, 61, 20, 13, WHITE_);
    for (int i = 0; i < 10; i++) { const int y = 61 + i * 7 / 10; px[y * LCD_ROW + x + 1 + i] = px[y * LCD_ROW + x + 20 - i] = BLUE_; }
    for (int i = 0; i < 3; i++) box_(x - 6 - i * 5, 63 + i * 4, 4, 1, BLUE_);
}

static void draw_music(void)
{
    enum { ART = 48 };
    static uint32_t art_of;                                 // the picture is asked for once a song, and again while there is none
    static bool art_there;
    static uint16_t art[ART * ART];
    const tune_t *s = tune();
    char t[32], u[16];
    if (!s->valid)
    {
        mid(64, 52, TX("노래가 없어요", "No song yet"), DARK);
        soft("", TX("이전", "Back"));
        return;
    }
    if (art_of != s->id || !art_there) { art_there = tune_cover(art, ART); art_of = s->id; }
    box_(5, 19, ART + 2, ART + 2, GREY);
    if (art_there) for (int y = 0; y < ART; y++) memcpy(px + (20 + y) * LCD_ROW + 6, art + y * ART, ART * 2);
    else
    {
        box_(6, 20, ART, ART, INK(196, 216, 238));
        for (int j = 0; j < 8; j++) for (int i = 0; i < 7; i++) if (note_[j] >> i & 1) box_(20 + i * 3, 33 + j * 3, 3, 3, BLUE_);
    }
    roll(60, 20, 64, s->title, DARK, PALE, false);
    roll(60, 36, 64, s->remote && !*s->artist ? TX("PC에서", "From the PC") : s->artist, BLUE_, PALE, false);
    stamp_(s->playing ? play_ : pause_, 60, 56, BLUE_);
    const unsigned now_ = s->ms / 1000, all = s->len / 1000;
    snprintf(u, sizeof(u), "%u:%02u", all / 60, all % 60);
    snprintf(t, sizeof(t), "%u:%02u", now_ / 60, now_ % 60);
    box_(6, 78, 116, 5, GREY);
    box_(7, 79, 114, 3, WHITE_);
    if (all) box_(7, 79, (int)(now_ >= all ? 114 : now_ * 114 / all), 3, ROSE);
    say(6, 87, t, DARK);
    if (all) right(122, 87, u, DARK);
    soft(s->playing ? TX("멈춤", "Pause") : TX("재생", "Play"), TX("다음", "Next"));
}

// Notes on five lines, as the menus of those years drew them.
static void draw_make(void)
{
    enum { STEP = 13, SHOWN = 8, FLOOR = 82 };              // FLOOR: middle c
    static const uint8_t line_of[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    static const bool sharp[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    char t[48];
    const phone_keep_t *k = &phone_keep;
    say(6, 16, TX("벨소리 만들기", "Ringtone"), BLUE_);
    snprintf(t, sizeof(t), "%d/%d", k->notes, NOTES);
    right(122, 16, t, DARK);
    box_(3, 30, 122, 66, WHITE_);
    for (int i = 0; i < 5; i++) box_(5, FLOOR - 6 - i * 6, 118, 1, INK(180, 192, 210));
    const int from = phone.caret > SHOWN ? phone.caret - SHOWN : 0;
    for (int i = from; i < k->notes && i < from + SHOWN + 1; i++)
    {
        const int x = 12 + (i - from) * STEP, n = k->tune[i] & 31, len = k->tune[i] >> 5 & 3;
        const uint16_t c = i == phone.caret - 1 ? ROSE : DARK;
        if (n == NOTE_REST)
        {
            if (len >= 2) box_(x, 64 - (len == 3 ? 3 : 0), 7, 3, c);
            else { for (int j = 0; j < 8; j++) box_(x + 4 - j / 2, 62 + j, 1, 1, c); for (int j = 0; j <= 1 - len; j++) box_(x + 1 - j, 63 + j * 3, 3, 2, c); }
            continue;
        }
        const int step = (n - 1) / 12 * 7 + line_of[(n - 1) % 12], y = FLOOR - step * 3;
        if (step == 0) box_(x - 2, y, 10, 1, INK(140, 152, 180));
        if (step == 12 || step == 13) box_(x - 2, FLOOR - 36, 10, 1, INK(140, 152, 180));
        box_(x + 1, y - 2, 4, 5, c);
        box_(x, y - 1, 6, 3, c);
        if (len == 3) box_(x + 1, y - 1, 4, 3, WHITE_);
        const bool up = step < 6;
        const int sx = up ? x + 5 : x, end = up ? y - 12 : y + 12;
        box_(sx, up ? end : y, 1, 12, c);
        for (int j = 0; j < 2 - len; j++) for (int i2 = 0; i2 < 4; i2++) box_(sx + 1 + i2, up ? end + j * 4 + i2 : end - 1 - j * 4 - i2, 1, 2, c);
        if (sharp[(n - 1) % 12]) { box_(x - 5, y - 1, 4, 1, c); box_(x - 5, y + 1, 4, 1, c); box_(x - 4, y - 3, 1, 7, c); box_(x - 3, y - 3, 1, 7, c); }
    }
    if (phone.blink) box_(12 + (phone.caret - from) * STEP - 4, 33, 1, 60, ROSE);
    // The note in words, and whether it is what rings.
    static const char *const ko[12] = {"도", "도#", "레", "레#", "미", "파", "파#", "솔", "솔#", "라", "라#", "시"}, *const en[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (phone.caret)
    {
        const int v = k->tune[phone.caret - 1], n = v & 31;
        snprintf(t, sizeof(t), "%s 1/%d", n == NOTE_REST ? TX("쉼표", "Rest") : language_en ? en[(n - 1) % 12] : ko[(n - 1) % 12], 16 >> (v >> 5 & 3));
        say(6, 99, t, DARK);
    }
    else say(6, 99, TX("1~7 도레미", "1-7 notes"), GREY);
    if (k->notes) right(122, 99, k->own ? TX("벨로 씀", "Rings") : TX("확인: 벨로", "OK: use it"), k->own ? ROSE : GREY);
    soft(phone.song ? TX("멈추기", "Stop") : TX("듣기", "Play"), TX("지움", "Clear"));
}

// ---------------------------------------------------------------------------
// The outer screen: two colours and a lamp, but it knows the song

static void draw_out(void)
{
    const bool lit = phone.lamp > 0 && !phone.off;
    const uint16_t paper = lit ? INK(150, 200, 250) : INK(96, 112, 118), ink = lit ? INK(16, 30, 80) : INK(28, 34, 40);
    const int X = LCD_W;
    char t[24];
    box_(X, 0, OUT_W, OUT_H, paper);
    if (phone.state == RINGING)
    {
        if (phone.clock / 60 & 1) box_(X, 0, OUT_W, OUT_H, ink);
        const uint16_t c = phone.clock / 60 & 1 ? paper : ink;
        mid(X + 24, 2, TX("집", "Home"), c);
        mid(X + 24, 14, TX("전화", "calls"), c);
        return;
    }
    const tune_t *s = tune();
    snprintf(t, sizeof(t), "%d:%02d", hour12(), minute);
    const int w = numerals_wide(&low, t), room = s->playing ? 38 : OUT_W;
    numerals(&low, X + (room - w) / 2 + (s->playing ? 1 : 0), 2, t, ink);
    if (s->playing) { stamp_(note_, X + 40, 4, ink); roll(X + 1, 14, OUT_W - 2, s->title, ink, paper, true); }
    else
    {
        snprintf(t, sizeof(t), "%d/%d %s", month, day, week_day());
        if (wide(t) > OUT_W - 3) *strchr(t, ' ') = 0;
        mid(X + 24, 14, t, ink);
    }
}

// ---------------------------------------------------------------------------

void lcd_draw(void)
{
    if (!px) return;
    utext_offscreen(px);
    rolling = false;
    clock_now(&year, &month, &day, &hour, &minute, &second);
    if (phone.off || !phone.open) box_(0, 0, LCD_W, LCD_H, INK(26, 30, 34));
    else
    {
        if (phone.state != IDLE) box_(0, 14, LCD_W, LCD_H - 14, phone.state == RINGING && (phone.clock / 60 & 1) ? INK(255, 232, 240) : PALE);
        status();
        switch (phone.state)
        {
        case IDLE: draw_idle(); break;
        case DIAL: draw_dial(); break;
        case CALLING: draw_call(); break;
        case TALK: draw_talk(); break;
        case RINGING: draw_ringing(); break;
        case MENU: draw_menu(); break;
        case WRITE: draw_write(); break;
        case SENDING: draw_sending(); break;
        case MUSIC: draw_music(); break;
        case MAKE: draw_make(); break;
        default: mid(64, 46, phone.line1, DARK); mid(64, 64, phone.line2, BLUE_); break;
        }
    }
    draw_out();
    lcd_count++;
}

bool lcd_roll(void)
{
    if (!rolling || !px) return false;
    roll_at++;
    return true;
}

void lcd_shrink(void)
{
    if (!px) return;
    for (int y = 0; y < OUT_H; y++) memcpy(glass + y * GLASS_W, px + y * LCD_ROW + LCD_W, OUT_W * 2);
    // Every dot of the small picture is the mean of sixteen, taken in pairs.
    for (int y = 0; y < SMALL; y++)
    {
        const uint32_t *a = (const uint32_t *)(px + y * 4 * LCD_ROW);
        for (int x = 0; x < SMALL; x++, a += 2)
        {
            uint32_t g = 0, rb = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 2; i++)
                {
                    const uint32_t two = a[j * (LCD_ROW / 2) + i];
                    g += (two & 0x3E0) + (two >> 16 & 0x3E0);
                    rb += (two & 0x7C1F) + (two >> 16 & 0x7C1F);
                }
            small[y * SMALL + x] = (uint16_t)(0x8000 | (g >> 4 & 0x3E0) | (rb >> 4 & 0x7C1F));
        }
    }
}

bool lcd_live(void)
{
    return !px || (gx_live(PHONE_LCD_AT, small, SMALL * SMALL * 2) && gx_live(PHONE_OUT_AT, glass, GLASS_W * GLASS_H * 2));
}
