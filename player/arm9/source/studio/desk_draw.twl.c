// The desk's own pictures: digits of an LCD, sticky notes on the calendar,
// the small pictures of the tools, and the QR code.
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "desk_tools.h"
#include "../../../studio.twl/qr.h"

const sprite_t desk_icons[TOOLS] = {
    [TOOL_DAYS] = {17, 17,
        "...KK.......KK..."
        "...KK.......KK..."
        "KKKKKKKKKKKKKKKKK"
        "KRRRRRRRRRRRRRRRK"
        "KRRRRRRRRRRRRRRRK"
        "KRRRRRRRRRRRRRRRK"
        "KWWWWWWWWWWWWWWWK"
        "KWWRWWDWWDWWDWWWK"
        "KWWWWWWWWWWWWWWWK"
        "KWWRWWDWWDWWDWWWK"
        "KWWWWWWWWWWWWWWWK"
        "KWWRWWDWBBBWDWWWK"
        "KWWWWWWWBBBWWWWWK"
        "KWWRWWDWBBBWDWWWK"
        "KWWWWWWWWWWWWWWWK"
        "KAAAAAAAAAAAAAAAK"
        "KKKKKKKKKKKKKKKKK"},
    [TOOL_TIMER] = {15, 17,
        "KKKKKKKKKKKKKKK"
        "KTTTTTTTTTTTTTK"
        "KKKKKKKKKKKKKKK"
        "..KSSWWWWWSSK.."
        "..KSWWWWWWWSK.."
        "..KSYYYYYYYSK.."
        "...KSYYYYYSK..."
        "....KSYYYSK...."
        ".....KSYSK....."
        "....KSWYWSK...."
        "...KSWWYWWSK..."
        "..KSWWWYWWWSK.."
        "..KSWWYYYWWSK.."
        "..KSYYYYYYYSK.."
        "KKKKKKKKKKKKKKK"
        "KTTTTTTTTTTTTTK"
        "KKKKKKKKKKKKKKK"},
    [TOOL_WATCH] = {15, 17,
        ".....KKKKK....."
        ".....KRRRK....."
        "......KKK...KK."
        "....KKKKKKK.KDK"
        "..KKAAAAAAAKKK."
        ".KAAWWWKWWWAAK."
        ".KAWWWWKWWWWAK."
        "KAWWWWWKWWWWWAK"
        "KAWWWWWKWWWWWAK"
        "KAWWWWWRRRRWWAK"
        "KAWWWWWWWWWWWAK"
        "KAWWWWWWWWWWWAK"
        ".KAWWWWWWWWWAK."
        ".KAAWWWWWWWAAK."
        "..KKAAAAAAAKK.."
        "....KKKKKKK...."
        "..............."},
    [TOOL_CALC] = {15, 17,
        "KKKKKKKKKKKKKKK"
        "KDDDDDDDDDDDDDK"
        "KDLLLLLLLLLLLDK"
        "KDLLLLLLLKLKLDK"
        "KDLLLLLLLKLKLDK"
        "KDDDDDDDDDDDDDK"
        "KDWWDWWDWWDOODK"
        "KDWWDWWDWWDOODK"
        "KDDDDDDDDDDDDDK"
        "KDWWDWWDWWDOODK"
        "KDWWDWWDWWDOODK"
        "KDDDDDDDDDDDDDK"
        "KDWWDWWDWWDRRDK"
        "KDWWDWWDWWDRRDK"
        "KDDDDDDDDDDDDDK"
        "KKKKKKKKKKKKKKK"
        "..............."},
    [TOOL_ALARM] = {17, 17,
        "..KKK.......KKK.."
        ".KYYYK.KKK.KYYYK."
        "KYYYKKKRRRKKKYYYK"
        "KYYKRRRRRRRRRKYYK"
        ".KKRRWWWWWWWRRKK."
        "..KRWWWWKWWWWRK.."
        ".KRWWWWWKWWWWWRK."
        ".KRWWWWWKWWWWWRK."
        ".KRWWWWWKWWWWWRK."
        ".KRWWWWWKKKKWWRK."
        ".KRWWWWWWWWWWWRK."
        "..KRWWWWWWWWWRK.."
        "..KRRWWWWWWWRRK.."
        "...KKRRRRRRRKK..."
        "..KNKKKKKKKKKNK.."
        ".KNK.........KNK."
        ".KK...........KK."}
};
const sprite_t desk_bell = {11, 12,
    ".....K....."
    "....KKK...."
    "...KKKKK..."
    "..KKKKKKK.."
    "..KKKKKKK.."
    "..KKKKKKK.."
    "..KKKKKKK.."
    ".KKKKKKKKK."
    "KKKKKKKKKKK"
    "..........."
    "....KKK...."
    ".....K....."};
const sprite_t desk_check = {15, 13,
    ".............RR"
    "............RRR"
    "...........RRR."
    "..........RRR.."
    ".RR......RRR..."
    "RRRR....RRR...."
    ".RRRR..RRR....."
    "..RRRRRRR......"
    "...RRRRRR......"
    "....RRRR......."
    ".....RR........"
    "..............."
    "..............."};
const sprite_t desk_rub = {15, 9,       // one digit back
    "....KKKKKKKKKKK"
    "...KK.........K"
    "..KK..K...K...K"
    ".KK....K.K....K"
    "KK......K.....K"
    ".KK....K.K....K"
    "..KK..K...K...K"
    "...KK.........K"
    "....KKKKKKKKKKK"};

const sprite_t desk_pencil = {10, 10,
    ".......KK."
    "......K..K"
    ".....K.KK."
    "....K..K.."
    "...K..K..."
    "..K..K...."
    ".KK.K....."
    ".K.K......"
    "KKK......."
    "KK........"};

// The shell draws its heading itself; the desk's month sheet has none, and
// the page asks for one or the other in turn.
void desk_head(const char *left, const char *right)
{
    const char *said = saying();
    if (said) right = said;
    if (!part(45, hs(hs(6, left), right))) return;
    fill(TOP, 0, 16, 256, 22, T->bg);
    int w = utext_width(right);
    if (w > 170) w = 170;
    kit_text(TOP, FONT_12, 10, 20, 232 - w, left, heading_ink(), LEFT, true);
    kit_text(TOP, FONT_12, 246 - w, 20, w, right, heading_ink(), RIGHT, true);
}

static bool dark(uint16_t c) { return (c & 31) * 3 + (c >> 5 & 31) * 6 + (c >> 10 & 31) < 150; }

const uint16_t *desk_day_inks(void)
{
    static const uint16_t on_light[2] = {RGB(214, 40, 52), RGB(24, 84, 200)}, on_dark[2] = {RGB(255, 128, 128), RGB(136, 190, 255)};
    return dark(T->panel) ? on_dark : on_light;
}

// ---------------------------------------------------------------------------
// The display

uint16_t desk_ghost(void) { return blend(T->panel, T->text, 18); }

void desk_window(int x, int y, int w, int h)
{
    // A raised rim, then glass that lies a little deeper.
    rrect(TOP, x, y, w, h, blend(T->line, T->text, 60));
    rrect(TOP, x + 1, y + 1, w - 2, h - 2, blend(T->panel, T->bg, 130));
    rect(TOP, x + 5, y + 5, w - 10, h - 10, blend(T->line, T->text, 60));
    rect(TOP, x + 6, y + 6, w - 12, h - 12, T->panel);
    rect(TOP, x + 6, y + 6, w - 12, 1, blend(T->panel, T->text, 40));
}

//   a
// f   b
//   g
// e   c
//   d
static int segments(char c)
{
    static const uint8_t digit[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x27, 0x7f, 0x6f};
    return c >= '0' && c <= '9' ? digit[c - '0'] : c == '-' ? 0x40 : c == 'E' ? 0x79 : 0;
}

static void lying(int s, int x, int y, int len, int t, uint16_t c, int cut)
{
    // cut: 0 = pointed on both sides, 1 = flat above, 2 = flat below.
    for (int j = 0; j < t; j++)
    {
        int in = cut == 1 ? j : cut == 2 ? t - 1 - j : abs(2 * j - (t - 1)) / 2;
        rect(s, x + in, y + j, len - 2 * in, 1, c);
    }
}

static void standing(int s, int x, int y, int len, int t, uint16_t c, bool right)
{
    // The outer edge is full length, the inner one shorter at both ends.
    for (int i = 0; i < t; i++)
    {
        int in = right ? t - 1 - i : i;
        rect(s, x + i, y + in, 1, len - 2 * in, c);
    }
}

static void digit(int s, const seg_t *f, int x, int y, int on, uint16_t ink, uint16_t ghost)
{
    const int w = f->w, t = f->t, half = (f->h - 1) / 2, h = 2 * half + 1, e = t > 4 ? 2 : 1;
    #define INK(bit) (on >> bit & 1 ? ink : ghost)
    #define SHOW(bit) if (on >> bit & 1 || ghost)
    SHOW(0) lying(s, x + e, y, w - 2 * e, t, INK(0), 1);
    SHOW(3) lying(s, x + e, y + h - t, w - 2 * e, t, INK(3), 2);
    SHOW(6) lying(s, x + e + t / 2, y + half - (t - 1) / 2, w - 2 * e - 2 * (t / 2), t, INK(6), 0);
    SHOW(5) standing(s, x, y + e, half - e, t, INK(5), false);
    SHOW(1) standing(s, x + w - t, y + e, half - e, t, INK(1), true);
    SHOW(4) standing(s, x, y + half + 1, half - e, t, INK(4), false);
    SHOW(2) standing(s, x + w - t, y + half + 1, half - e, t, INK(2), true);
    #undef INK
    #undef SHOW
}

static int step(const seg_t *f, char c) { return (c == ':' || c == '.' ? f->t : f->w) + f->gap; }

int seg_width(const seg_t *f, const char *t)
{
    int w = -f->gap;
    for (; *t; t++) w += step(f, *t);
    return w;
}

static void one(int s, const seg_t *f, int x, int y, char c, uint16_t ink, uint16_t ghost)
{
    const int t = f->t;
    if (c == ':' || c == ';')       // ; = a colon that is off
    {
        uint16_t k = c == ':' ? ink : ghost;
        rect(s, x, y + f->h * 3 / 10 - t / 2, t, t, k);
        rect(s, x, y + f->h * 7 / 10 - t / 2, t, t, k);
    }
    else if (c == '.') rect(s, x, y + f->h - t - (f->h & 1 ? 0 : 1), t, t, ink);
    else digit(s, f, x, y, segments(c), ink, ghost);
}

void seg_text(int s, const seg_t *f, int x, int y, const char *t, uint16_t ink, uint16_t ghost)
{
    for (; *t; x += step(f, *t == ';' ? ':' : *t), t++) one(s, f, x, y, *t, ink, ghost);
}

void seg_update(const seg_t *f, int x, int y, const char *t, uint16_t ink, char was[12], bool all)
{
    for (int i = 0; t[i] && i < 11; x += step(f, t[i] == ';' ? ':' : t[i]), i++)
    {
        if (!all && was[i] == t[i]) continue;
        was[i] = t[i];
        one(TOP, f, x, y, t[i], ink, desk_ghost());
    }
}

// ---------------------------------------------------------------------------
// Sticky notes

void desk_note(int x, int y, int color, const char *text, const char *big)
{
    enum { W = 70, H = 48, FOLD = 9 };
    const uint16_t c = note_colors[color % 5], low = shade(c, -4), ink = RGB(56, 44, 36);
    rect(TOP, x + 3, y + H, W - FOLD - 2, 1, blend(T->panel, RGB(0, 0, 0), 60));
    rect(TOP, x + W, y + 3, 1, H - FOLD - 2, blend(T->panel, RGB(0, 0, 0), 60));
    rect(TOP, x, y, W, H - FOLD, c);
    rect(TOP, x, y + H - FOLD, W - FOLD, FOLD, c);
    rect(TOP, x, y, W, 6, shade(c, -2));
    rect(TOP, x, y + H - 1, W - FOLD, 1, low);
    rect(TOP, x + W - 1, y, 1, H - FOLD, low);
    for (int i = 0; i < FOLD; i++) rect(TOP, x + W - FOLD, y + H - FOLD + i, FOLD - i, 1, i ? shade(c, 14) : low);
    for (int i = 0; i < FOLD; i++) rect(TOP, x + W - 1 - i, y + H - FOLD + i, 1, 1, shade(c, -9));
    icon_draw(TOP, IC_PIN, x + W / 2 - 5, y - 6, 0);
    // One line above large figures, or two and a small one.
    char line[96];
    const bool large = big && utext_width(text) <= W - 9;
    const int rows = large ? 1 : 2, pitch = large || !big ? 14 : 13;
    int at = y + (large ? 9 : big ? 7 : 11);
    for (int i = 0; i < rows && *text; i++, at += pitch)
    {
        clip_text(line, sizeof(line), text);
        int n = strlen(line), fit = i == rows - 1 ? n : utext_fit(FONT_12, line, W - 10);
        if (fit < 1) fit = n;
        if (fit < n)            // between words if there are any
            for (int k = fit; k > 2; k--) if (line[k] == ' ') { fit = k; break; }
        line[fit] = 0;
        label(TOP, x + 5, at, W - 9, line, ink, LEFT);
        text += fit;
        while (*text == ' ') text++;
    }
    if (large) label16(TOP, x + 5, y + 26, W - 14, big, RGB(200, 32, 56), LEFT);
    else if (big) label(TOP, x + 5, y + 34, W - 14, big, RGB(200, 32, 56), LEFT);
}

// ---------------------------------------------------------------------------
// QR

bool desk_qr(const char *text)
{
    static uint8_t *code;
    static uint32_t key;
    static int size;
    if (!text)
    {
        free(code);
        code = NULL;
        return true;
    }
    const uint32_t k = hs(7, text);
    if (!code)
    {
        if (!(code = malloc(QR_BYTES))) return false;
        size = 0;
    }
    bool paint = false;
    if (!size || k != key)
    {
        key = k;
        qr_pause = pump;
        if (!qr_make(text, strlen(text), code, &size)) { size = 0; return false; }
        paint = true;
    }
    // The shell writes the status bar after the page. Let it do so first; two
    // marks in the white, one shade off, tell whether anything was painted
    // over the code since.
    enum { MARK = 0xfffe };
    if (now()) kit_status(now());
    uint16_t *fb = utext_fb(TOP);
    if (!paint && fb[0] == MARK && fb[20 * 256] == MARK) return true;
    const int px = 192 / (size + 8), x0 = (256 - size * px) / 2, y0 = (192 - size * px) / 2;
    rect(TOP, 0, 0, 256, 192, 0xffff);
    for (int y = 0; y < size; y++)
        for (int x = 0, n; x < size; x += n)
        {
            const uint8_t *row = code + y * size, on = row[x];
            for (n = 1; x + n < size && row[x + n] == on; n++) {}
            if (on) rect(TOP, x0 + x * px, y0 + y * px, n * px, px, 0x8000);
        }
    fb[0] = fb[20 * 256] = MARK;
    return true;
}
