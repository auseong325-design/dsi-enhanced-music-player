// The keyboard of the drawer: the 45 keys of the search page, a 12-key pad
// for the thumb with strokes for vowels and repeated presses for consonants,
// and a board of text faces. What a key means goes back to the page; the
// page applies it to its text with keys_apply() or the editor.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "../keycaps.h"

enum { LETTERS, SIGNS, FACES, DIGITS };
enum { AREA = 52, PAD_W = 62, PAD_H = 34, FACE_COLS = 5, FACE_ROWS = 4 };

static struct {
    int language, board;            // KBD_KO or KBD_EN; LETTERS..DIGITS
    bool shifted, phone, touching, dead;
    int focus, hold;                // key under the stylus or the D-pad
    uint32_t since, repeat_at;
    // Phone pad
    int last, turn;                 // the consonant key being repeated
    uint32_t last_at;
    char stroke[8];                 // vowel strokes: i . _
    bool long_done;
} k = {.focus = 10, .hold = -1, .last = -1};
static struct { int language, board, focus; bool shifted, phone; const char *enter; } shown;
static char out[8];

static const char *const faces[] = {
    "^^", "ㅠㅠ", "ㅋㅋ", "ㅎㅎ", "♡",
    "^_^", "T_T", "-_-;", "@_@", "♥",
    "*^^*", ">_<", "=_=", "~♬", "♪",
    "(^o^)", "\\(^^)/", "(;_;)", "★", "☆",
    ":)", ":(", "!!", "→", "※",
};

bool keys_phone(void) { return k.phone; }

void keys_reset(bool phone)
{
    k.phone = phone;
    k.board = LETTERS;
    k.shifted = false;
    k.touching = k.dead = false;
    k.hold = k.last = -1;
    k.stroke[0] = 0;
    k.focus = phone ? 4 : 10;
    if (language_en && !shown.enter) k.language = KBD_EN;
}

// ---------------------------------------------------------------------------
// Faces: five by four, and a row of commands. Also used by the phone pad.

enum { F_BACK = 25, F_SPACE, F_DEL, F_ENTER, F_COUNT };

static keycap_box_t face_box(int id)
{
    if (id < 25) return (keycap_box_t){3 + 50 * (id % 5), 53 + 22 * (id / 5), 50, 22};
    static const uint8_t x[] = {3, 58, 148, 200, 253};
    return (keycap_box_t){x[id - 25], 164, x[id - 24] - x[id - 25], 27};
}

static void face_key(int id, const char *enter)
{
    keycap_box_t b = face_box(id);
    bool mark = id == k.focus || id == F_ENTER;
    uint16_t cap = kit_cap(id, b.x + 1, b.y + 1, b.w - 2, b.h - 2, mark, id >= 25);
    const char *t = id < 25 ? faces[id] : id == F_BACK ? TX("글자", "ABC") : id == F_SPACE ? TX("띄어쓰기", "Space") :
                    id == F_DEL ? TX("지움", "Del") : enter;
    label(BOT, b.x + 2, b.y + b.h / 2 - 6, b.w - 4, t, mark ? kit_ink(cap) : T->text, CENTER);
}

// ---------------------------------------------------------------------------
// Phone pad: four columns by four rows.

enum { P_DEL = 3, P_NEXT = 7, P_ENTER = 11, P_MODE = 12, P_SPACE = 15, P_COUNT };

static keycap_box_t pad_box(int id)
{
    int c = id % 4;
    return (keycap_box_t){3 + PAD_W * c, 53 + PAD_H * (id / 4), c == 3 ? 64 : PAD_W, PAD_H};
}

// Pad cell to digit: 1 2 3 / 4 5 6 / 7 8 9 / mode 0 .
static int pad_digit(int id) { return id == 13 ? 0 : id == 14 ? 10 : id / 4 * 3 + id % 4 + 1; }

static const char *const cons[10][4] = {
    {"ㅇ", "ㅁ"}, {0}, {0}, {0}, {"ㄱ", "ㅋ", "ㄲ"}, {"ㄴ", "ㄹ"}, {"ㄷ", "ㅌ", "ㄸ"},
    {"ㅂ", "ㅍ", "ㅃ"}, {"ㅅ", "ㅎ", "ㅆ"}, {"ㅈ", "ㅊ", "ㅉ"}
};
static const char latin[10][6] = {"0@/", "1-_'", "abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};
static const char stops[] = ".,?!";

static void pad_legend(int id, char *big, char *small, size_t n)
{
    int d = pad_digit(id);
    small[0] = 0;
    if (k.board == DIGITS) snprintf(big, n, "%c", d == 10 ? '.' : '0' + d);
    else if (d == 10) snprintf(big, n, "%s", ". , ? !");
    else
    {
        if (k.language == KBD_EN)
        {
            snprintf(big, n, "%.5s", latin[d]);
            if (k.shifted) for (char *p = big; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        }
        else if (d >= 1 && d <= 3) strcpy(big, d == 1 ? "ㅣ" : d == 2 ? "·" : "ㅡ");
        else snprintf(big, n, "%s%s", cons[d][0], cons[d][1]);
        snprintf(small, n, "%d", d);
    }
}

static void pad_key(int id, const char *enter)
{
    keycap_box_t b = pad_box(id);
    bool side = id % 4 == 3 || id == P_MODE, mark = id == k.focus || id == P_ENTER || (id == P_MODE && k.shifted);
    uint16_t cap = kit_cap(id, b.x + 1, b.y + 1, b.w - 2, b.h - 2, mark, side);
    uint16_t ink = mark ? kit_ink(cap) : T->text;
    int cy = b.y + b.h / 2;
    if (side)
    {
        const char *t = id == P_DEL ? TX("지움", "Del") : id == P_NEXT ? "→" : id == P_ENTER ? enter :
                        id == P_SPACE ? TX("띄어쓰기", "Space") :
                        k.board == DIGITS ? TX("한글", "abc") : k.language == KBD_EN ? "123" : "ABC";
        label(BOT, b.x + 2, cy - 6, b.w - 4, t, ink, CENTER);
        return;
    }
    char big[16], small[16];
    pad_legend(id, big, small, sizeof(big));
    label16(BOT, b.x + 2, cy - 8, b.w - 4, big, ink, CENTER);
    if (*small) label(BOT, b.x + 6, b.y + 4, 10, small, blend(cap, ink, 130), LEFT);
}

// ---------------------------------------------------------------------------

static int count(void) { return k.board == FACES ? F_COUNT : k.phone ? P_COUNT : CAP_COUNT; }
static keycap_box_t box(int id) { return k.board == FACES ? face_box(id) : k.phone ? pad_box(id) : keycap_box(id); }

static void one(int id, const char *enter)
{
    if ((unsigned)id >= (unsigned)count()) return;
    if (k.board == FACES) { face_key(id, enter); return; }
    if (k.phone) { pad_key(id, enter); return; }
    kit_key(id, k.board == SIGNS ? KBD_SYMBOL : k.language, k.shifted, k.focus, enter);
    if (id == CAP_SYMBOL && k.board == SIGNS)
    {
        // From the signs the same key goes on to the faces.
        keycap_box_t b = keycap_box(id);
        uint16_t cap = kit_cap(id, b.x + 1, b.y + 1, b.w - 2, b.h - 2, k.focus == id, true);
        label(BOT, b.x + 2, b.y + b.h / 2 - 6, b.w - 4, "^^", k.focus == id ? kit_ink(cap) : T->text, CENTER);
    }
}

void keys_draw(bool all, const char *enter)
{
    bool full = all || shown.language != k.language || shown.board != k.board || shown.shifted != k.shifted ||
                shown.phone != k.phone || shown.enter != enter;
    if (full)
    {
        rect(BOT, 0, AREA, 256, 192 - AREA, T->bg);
        for (int i = 0; i < count(); i++) one(i, enter);
    }
    else if (shown.focus != k.focus)
    {
        one(shown.focus, enter);
        one(k.focus, enter);
    }
    shown.language = k.language;
    shown.board = k.board;
    shown.shifted = k.shifted;
    shown.phone = k.phone;
    shown.focus = k.focus;
    shown.enter = enter;
}

// ---------------------------------------------------------------------------
// Presses

static int say(const char **text, const char *t)
{
    snprintf(out, sizeof(out), "%s", t);
    *text = out;
    return KEYS_TEXT;
}

static void rest(void) { k.last = -1; k.stroke[0] = 0; }

static void next_board(void)
{
    k.board = k.board == LETTERS ? SIGNS : k.board == SIGNS ? FACES : LETTERS;
    k.focus = k.board == FACES ? 0 : CAP_SYMBOL;
    k.shifted = false;
}

static int press_face(int id, const char **text)
{
    static char long_face[16];
    switch (id)
    {
    case F_BACK: k.board = LETTERS; k.focus = k.phone ? P_MODE : CAP_SYMBOL; return KEYS_NONE;
    case F_SPACE: return say(text, " ");
    case F_DEL: return KEYS_ERASE;
    case F_ENTER: return KEYS_ENTER;
    default:
        snprintf(long_face, sizeof(long_face), "%s", faces[id]);
        *text = long_face;
        return KEYS_TEXT;
    }
}

static int press_full(int id, const char **text)
{
    switch (id)
    {
    case CAP_SHIFT: k.shifted = !k.shifted; return KEYS_NONE;
    case CAP_LANGUAGE:
        k.language = k.board == LETTERS && k.language == KBD_KO ? KBD_EN : KBD_KO;
        k.board = LETTERS;
        k.shifted = false;
        return KEYS_NONE;
    case CAP_SYMBOL: next_board(); return KEYS_NONE;
    case CAP_DEL: return KEYS_ERASE;
    case CAP_LEFT: return KEYS_LEFT;
    case CAP_RIGHT: return KEYS_RIGHT;
    case CAP_OK: return KEYS_ENTER;
    }
    int r = say(text, keycap_glyph(k.board == SIGNS ? KBD_SYMBOL : k.language, k.shifted, id));
    k.shifted = false;
    return *out ? r : KEYS_NONE;
}

// Strokes to a vowel. i = ㅣ, . = the dot, _ = ㅡ
static const char *vowel(const char *s)
{
    static const char *const table[][2] = {
        {"i", "ㅣ"}, {"_", "ㅡ"}, {"i.", "ㅏ"}, {"i..", "ㅑ"}, {".i", "ㅓ"}, {"..i", "ㅕ"}, {"._", "ㅗ"}, {".._", "ㅛ"},
        {"_.", "ㅜ"}, {"_..", "ㅠ"}, {"_i", "ㅢ"}, {"i.i", "ㅐ"}, {"i..i", "ㅒ"}, {".ii", "ㅔ"}, {"..ii", "ㅖ"},
        {"._i", "ㅚ"}, {"._i.", "ㅘ"}, {"._i.i", "ㅙ"}, {"_.i", "ㅟ"}, {"_..i", "ㅝ"}, {"_..ii", "ㅞ"},
        {".", "·"}, {"..", "··"}
    };
    for (unsigned i = 0; i < sizeof(table) / sizeof(*table); i++)
        if (!strcmp(table[i][0], s)) return table[i][1];
    return NULL;
}

static int press_pad(int id, const char **text)
{
    switch (id)
    {
    case P_DEL: rest(); return KEYS_ERASE;
    case P_ENTER: rest(); return KEYS_ENTER;
    case P_SPACE:
        // The first press only ends the syllable a repeated key could change.
        if (k.last >= 0 && ms() - k.last_at < 700) { rest(); return KEYS_CLOSE; }
        rest();
        return say(text, " ");
    case P_NEXT:
        if (k.last >= 0 || k.stroke[0]) { rest(); return KEYS_CLOSE; }
        return KEYS_RIGHT;
    case P_MODE:
        rest();
        if (k.board == DIGITS) { k.board = LETTERS; k.language = KBD_KO; }
        else if (k.language == KBD_KO) k.language = KBD_EN;
        else k.board = DIGITS;
        k.shifted = false;
        return KEYS_NONE;
    }
    const int d = pad_digit(id);
    if (k.board == DIGITS)
    {
        char t[2] = {d == 10 ? '.' : (char)('0' + d), 0};
        return say(text, t);
    }
    if (k.language == KBD_KO && d >= 1 && d <= 3)
    {
        size_t n = strlen(k.stroke);
        char next[8];
        memcpy(next, k.stroke, n);
        next[n] = d == 1 ? 'i' : d == 2 ? '.' : '_';
        next[n + 1] = 0;
        const char *v = n < 6 ? vowel(next) : NULL;
        bool more = n && v;
        if (!v) { next[0] = next[n]; next[1] = 0; v = vowel(next); }
        strcpy(k.stroke, next);
        k.last = -1;
        say(text, v);
        return more ? KEYS_AGAIN : KEYS_TEXT;
    }
    // Repeated presses walk through the letters of the key.
    char letters[6][4] = {{0}};
    int n = 0;
    if (d == 10) for (; stops[n]; n++) letters[n][0] = stops[n];
    else if (k.language == KBD_KO) for (; n < 4 && cons[d][n]; n++) strcpy(letters[n], cons[d][n]);
    else for (; latin[d][n]; n++) letters[n][0] = k.shifted && latin[d][n] >= 'a' ? latin[d][n] - 32 : latin[d][n];
    bool again = k.last == id && ms() - k.last_at < 700;
    k.turn = again ? (k.turn + 1) % n : 0;
    k.last = id;
    k.last_at = ms();
    k.stroke[0] = 0;
    say(text, letters[k.turn]);
    return again ? KEYS_AGAIN : KEYS_TEXT;
}

static int press(int id, const char **text)
{
    if ((unsigned)id >= (unsigned)count()) return KEYS_NONE;
    return k.board == FACES ? press_face(id, text) : k.phone ? press_pad(id, text) : press_full(id, text);
}

static int hit(int x, int y)
{
    for (int i = 0; i < count(); i++)
    {
        keycap_box_t b = box(i);
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i;
    }
    return -1;
}

static bool repeats(int id)
{
    return k.board == FACES ? id == F_DEL || id == F_SPACE : k.phone ? id == P_DEL || id == P_SPACE :
           id == CAP_DEL || id == CAP_LEFT || id == CAP_RIGHT || id == CAP_SPACE;
}

static void move(int dx, int dy)
{
    keycap_box_t from = box(k.focus);
    int cx = from.x * 2 + from.w, cy = from.y * 2 + from.h, best = -1, score = 1 << 30;
    for (int i = 0; i < count(); i++)
    {
        keycap_box_t b = box(i);
        int x = b.x * 2 + b.w - cx, y = b.y * 2 + b.h - cy;
        int along = x * dx + y * dy, aside = x * dy + y * dx;
        if (aside < 0) aside = -aside;
        if (along < 12 || (dx && aside > 20)) continue;
        int s = along * (dy ? 4 : 1) + aside;
        if (s < score) { score = s; best = i; }
    }
    if (best >= 0) k.focus = best;
}

int keys_input(const pad_t *p, const char **text)
{
    if (k.focus >= count()) k.focus = 0;
    const uint32_t t = ms();
    if (p->tap)
    {
        k.hold = hit(p->x, p->y);
        k.touching = k.hold >= 0;
        k.dead = k.long_done = false;
        k.since = k.repeat_at = t;
        if (!k.touching) return KEYS_NONE;
        k.focus = k.hold;
        // The thumb pad answers at once, like a phone. On the small keys a
        // slip can be corrected before the stylus lifts.
        return k.phone && k.board != FACES ? press(k.hold, text) : KEYS_NONE;
    }
    if (k.touching && p->touch)
    {
        int at = hit(p->x, p->y);
        if (!k.phone && at >= 0 && at != k.hold) { k.hold = k.focus = at; k.since = t; }
        if (at < 0) return KEYS_NONE;
        if (repeats(k.hold) && t - k.since > 400 && t - k.repeat_at > 60)
        {
            k.repeat_at = t;
            k.dead = true;
            return press(k.hold, text);
        }
        if (k.phone && k.board == LETTERS && !k.long_done && t - k.since > 550 && k.hold % 4 < 3 && k.hold != P_MODE)
        {
            // Held down: the digit instead of the letter.
            k.long_done = true;
            int d = pad_digit(k.hold);
            rest();
            char digit[2] = {d == 10 ? '.' : (char)('0' + d), 0};
            say(text, digit);
            return KEYS_AGAIN;
        }
        if (k.phone && !k.long_done && k.hold == P_MODE && t - k.since > 550)
        {
            k.long_done = true;
            k.board = FACES;
            k.focus = 0;
            k.touching = false;
        }
        return KEYS_NONE;
    }
    if (k.touching && p->lift)
    {
        k.touching = false;
        if ((k.phone && k.board != FACES) || k.dead || hit(p->x, p->y) != k.hold) return KEYS_NONE;
        return press(k.hold, text);
    }
    if (p->rep & KEY_LEFT) move(-1, 0);
    else if (p->rep & KEY_RIGHT) move(1, 0);
    else if (p->rep & KEY_UP) move(0, -1);
    else if (p->rep & KEY_DOWN) move(0, 1);
    else if (p->down & KEY_A) return press(k.focus, text);
    else if (p->rep & KEY_Y) { rest(); return KEYS_ERASE; }
    else if (p->down & KEY_X)
    {
        rest();
        if (k.board != LETTERS) { k.board = LETTERS; return KEYS_NONE; }
        k.language = k.language == KBD_KO ? KBD_EN : KBD_KO;
        k.shifted = false;
    }
    else if (p->up & KEY_L) { rest(); return KEYS_LEFT; }
    else if (p->up & KEY_R) { rest(); return KEYS_RIGHT; }
    return KEYS_NONE;
}

// ---------------------------------------------------------------------------
// Text

// The text just before the last key, so that the next press of the same key
// can replace what it wrote, whatever it did to the open syllable.
static struct { const char *owner; int at, n, end; char old[6]; bool open; } last;

bool keys_apply(type_edit_t *e, int what, const char *text)
{
    switch (what)
    {
    case KEYS_AGAIN:
        if (last.owner == e->text && last.end == e->caret)
        {
            size_t len = strlen(e->text);
            int cut = e->caret - last.at;
            if (len - cut + last.n < e->cap)
            {
                memmove(e->text + last.at + last.n, e->text + e->caret, len - e->caret + 1);
                memcpy(e->text + last.at, last.old, last.n);
                e->caret = last.at + last.n;
                e->composing = last.open;
            }
        }
        // fall through
    case KEYS_TEXT:
    {
        // Two characters are the most a jamo can change.
        int at = e->caret;
        for (int i = 0; i < 2 && at > 0; i++)
            do at--; while (at > 0 && ((uint8_t)e->text[at] & 0xc0) == 0x80);
        last.n = e->caret - at;
        if (last.n > (int)sizeof(last.old)) { at = e->caret; last.n = 0; }
        last.owner = e->text;
        last.at = at;
        last.open = e->composing;
        memcpy(last.old, e->text + at, last.n);
        bool ok = type_put(e, text);
        last.end = e->caret;
        return ok;
    }
    case KEYS_ERASE: return type_erase(e);
    case KEYS_LEFT: return type_step(e, -1);
    case KEYS_RIGHT: return type_step(e, 1);
    case KEYS_CLOSE: { bool was = e->composing; type_commit(e); return was; }
    }
    return false;
}

// One line of text above the keys, as the search page shows it.
int check_mark(const char *t)      // 0 = none, 1 = open, 2 = done
{
    return t[0] == '[' && t[2] == ']' && t[3] == ' ' ? t[1] == ' ' ? 1 : t[1] == 'x' ? 2 : 0 : 0;
}

void draw_check(int s, int x, int y, int mark, uint16_t ink, uint16_t paper)
{
    rect(s, x, y, 9, 9, ink);
    rect(s, x + 1, y + 1, 7, 7, paper);
    if (mark == 2) rect(s, x + 2, y + 2, 5, 5, ink);
}

// The part of the line that is shown: it ends at the caret, or a little
// after it, and starts at a whole character.
static struct { char part[384]; const char *first; int left, room, width, skip, base; } view;

static void look(const char *text, int *caret, int *len)
{
    const int x = 30, w = 212;
    *len = (int)strcspn(text, "\n");
    if (*caret > *len) *caret = *len;
    view.skip = *len >= 4 && *caret >= 4 && check_mark(text) ? 4 : 0;
    view.left = x + (view.skip ? 14 : 0);
    view.room = x + w - view.left;
    int from = *caret - 200 > view.skip ? *caret - 200 : view.skip;
    while (from < *caret && ((uint8_t)text[from] & 0xc0) == 0x80) from++;
    memcpy(view.part, text + from, *caret - from);
    view.part[*caret - from] = 0;
    const char *s = view.part;
    while (*s && utext_width_font(FONT_16, s) > view.room - 5)
        do s++; while (((uint8_t)*s & 0xc0) == 0x80);
    view.first = s;
    view.base = from + (int)(s - view.part);
    view.width = utext_width_font(FONT_16, s);
}

int keys_line_at(const char *text, int caret, int x)
{
    int len, best, gap;
    look(text, &caret, &len);
    best = caret;
    gap = abs(x - view.left - view.width);
    char part[200];
    for (int i = view.base; i <= len && i < view.base + 180; i++)
    {
        if (((uint8_t)text[i] & 0xc0) == 0x80) continue;
        int from = i <= caret ? view.base : caret;
        memcpy(part, text + from, i - from);
        part[i - from] = 0;
        int d = abs(x - view.left - utext_width_font(FONT_16, part) - (i > caret ? view.width + 4 : 0));
        if (d < gap) { gap = d; best = i; }
    }
    return best;
}

void keys_line(const char *text, int caret, bool composing, const char *hint)
{
    rect(BOT, 0, STRIP, 256, AREA - STRIP, T->bg);
    rrect(BOT, 4, 25, 248, 25, blend(T->line, T->text, 94));
    rrect(BOT, 5, 26, 246, 23, T->panel);
    for (int i = 0; i < 10; i++) rect(BOT, 12 + i, 40 - i, 3, 3, T->accent);
    rect(BOT, 11, 43, 12, 1, T->sub);
    int len;
    look(text, &caret, &len);
    const int left = view.left, width = view.width;
    const char *s = view.first;
    if (view.skip) draw_check(BOT, 30, 33, check_mark(text), T->text, T->panel);
    if (view.base > view.skip)
        for (int i = 0; i < 3; i++) rect(BOT, left - 5 + i, 37 - i, 1, 1 + 2 * i, T->sub);
    label16(BOT, left, 29, width + 1, s, T->text, LEFT);
    if (!len && hint) label(BOT, left + 6, 32, view.room - 6, hint, T->sub, LEFT);
    if (composing && *s)
    {
        const char *end = s + strlen(s) - 1;
        while (end > s && ((uint8_t)*end & 0xc0) == 0x80) end--;
        int under = utext_width_font(FONT_16, end);
        rect(BOT, left + width - under, 46, under, 1, T->accent);
    }
    if (caret < len)
    {
        int n = len - caret < 200 ? len - caret : 200;
        while (n > 0 && ((uint8_t)text[caret + n] & 0xc0) == 0x80) n--;
        char rest[204];
        memcpy(rest, text + caret, n);
        rest[n] = 0;
        label16(BOT, left + width + 4, 29, view.room - width - 4, rest, T->text, LEFT);
    }
    rect(BOT, left + width + 1, 29, 2, 16, T->accent);
}
