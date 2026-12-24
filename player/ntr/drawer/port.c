// The parts of the player's look for the drawer's pages (arm9/source/ui_kit.h
// and utext.h), drawn the way ntr/skin.c draws them: the same buttons, keys
// and selected rows in the colours of the chosen theme.
#include "ds.h"
#include <stdio.h>
#include <string.h>
#include "../ui.h"
#include "../../arm9/source/ui_kit.h"
#include "../../arm9/source/keycaps.h"
#include "host.h"
#include "port.h"

// In the order of finish_t in ntr/skin.c.
enum { BODY, SHINE, RIM, INK, PAPER, RULE, FOCUS, KEY, LCD_, DIM, LIT, WHITE, MID, HOT };
static const uint16_t *f;
#define SNOW RGB(255, 255, 255)
#define COAL RGB(7, 13, 24)

static theme_t theme;
bool language_en;

static uint16_t mix(uint16_t a, uint16_t b, unsigned n)     // n of 32
{
    uint32_t rb = ((a & 0x7c1f) * (32 - n) + (b & 0x7c1f) * n) >> 5;
    uint32_t g = ((a & 0x03e0) * (32 - n) + (b & 0x03e0) * n) >> 5;
    return 0x8000 | (rb & 0x7c1f) | (g & 0x03e0);
}

uint16_t kit_ink(uint16_t face)
{
    return (face & 31) * 3 + (face >> 5 & 31) * 6 + (face >> 10 & 31) > 178 ? COAL : SNOW;
}

void port_theme(void)
{
    f = host_colors();
    language_en = host_english();
    const uint16_t on = kit_ink(f[FOCUS]);
    theme = (theme_t){
        .bg = f[BODY], .panel = f[PAPER], .accent = f[FOCUS], .accent_light = f[KEY], .accent_dark = f[FOCUS],
        .text = f[INK], .sub = mix(f[INK], f[RIM], 12), .line = f[RULE], .button = f[BODY], .on_accent = on,
        .bar_text = f[WHITE], .btn_text = f[INK], .btn_on_text = on, .tab_text = f[INK], .tab_on_text = on,
        .sel_text = on, .scroll = f[KEY], .shadow = 0, .lock_text = f[INK]
    };
}

const theme_t *kit_theme(void) { return &theme; }
bool kit_skinned(void) { return false; }

// ---------------------------------------------------------------------------
// Text

static uint16_t *bound[3];
static bool clipped = true;

uint16_t *utext_own(int s) { return host_screen(s); }
uint16_t *utext_fb(int s) { return bound[s] ? bound[s] : host_screen(s); }
void utext_redirect(int s, uint16_t *px) { bound[s] = px; }
void utext_offscreen(uint16_t *px) { bound[UTEXT_OFFSCREEN] = px; }

void utext_clip(int x0, int y0, int x1, int y1)
{
    if (!clipped && !x0 && !y0 && x1 == 256 && y1 == 192) return;
    clipped = x0 || y0 || x1 != 256 || y1 != 192;
    ui_text_clip(x0, y0, x1, y1);
}

// One font of 12 pixels. What the DSi writes larger keeps its line.
int utext_draw(int s, int font, int x, int y, int w, const char *t, uint16_t c)
{
    if (!t || !*t) return 0;
    return ui_text_draw(utext_fb(s), x, y + (font == FONT_16 ? 2 : 0), w, t, c);
}

int utext_width(const char *t) { return ui_text_width(t); }
int utext_width_font(int font, const char *t) { return ui_text_width(t); }
int utext_height(int font) { return font == FONT_16 ? 16 : 12; }
int utext_rise(int font) { return 0; }
int utext_fit(int font, const char *t, int w) { return ui_text_fit(t, w); }

void kit_text(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, bool shadow)
{
    gfx_text(s, font, x, y, w, t, c, align, 0);
}

// ---------------------------------------------------------------------------
// Buttons and rows

static void face(int s, int x, int y, int w, int h, uint16_t c, int shine, int light)
{
    rrect(s, x, y, w, h, f[RIM]);
    rrect(s, x + 1, y + 1, w - 2, h - 2, c);
    if (w < 9 || h < 9) return;
    rect(s, x + 3, y + 2, w - 6, shine, mix(c, SNOW, light));
    rect(s, x + 3, y + h - 2, w - 6, 1, mix(c, COAL, 5));
}

void kit_box(int s, const char *base, int x, int y, int w, int h, bool on)
{
    face(s, x, y, w, h, on ? f[FOCUS] : f[BODY], h > 36 ? 12 : h / 3, on ? 6 : 9);
}

void kit_button(int s, int x, int y, int w, int h, bool on, const char *label)
{
    kit_box(s, NULL, x, y, w, h, on);
    if (label) gfx_text(s, FONT_12, x + 2, y + (h - 12) / 2, w - 4, label, on ? theme.btn_on_text : f[INK], CENTER, 0);
}

void port_row(int s, int x, int y, int w, int h)
{
    rect(s, x, y, w, h, f[FOCUS]);
    rect(s, x, y + 1, w, 1, mix(f[KEY], SNOW, 10));
    rect(s, x, y + 2, w, 7, f[KEY]);
    rect(s, x, y + h - 1, w, 1, mix(f[FOCUS], COAL, 7));
}

void kit_triangle(int s, int x, int y, int w, int h, int dir, uint16_t c)
{
    const int half = h / 2;
    for (int r = 0; r < h; r++)
    {
        int len = half ? (r <= half ? r : h - 1 - r) * w / half : w;
        if (len < 1) len = 1;
        rect(s, dir > 0 ? x : x + w - len, y + r, len, 1, c);
    }
}

// The note of the DS's file list.
void kit_stamp(int s, int x, int y, uint16_t c)
{
    static const uint16_t note[13] = {
        0x0006, 0x003e, 0x03fe, 0x03f2, 0x0202, 0x0202, 0x0202, 0x023e, 0x027e, 0x1e7c, 0x3e00, 0x3e00, 0x1c00};
    for (int r = 0; r < 13; r++)
        for (int i = 0; i < 15; i++) if (note[r] >> (14 - i) & 1) rect(s, x - 1 + i, y - 1 + r, 1, 1, c);
}

// ---------------------------------------------------------------------------
// The bar at the top and the pictures behind the screens

void kit_status(const app_model_t *m)
{
    if (!changed(TOP, 0, host_status_key())) return;
    host_status(utext_fb(TOP));
    gfx_dirty(TOP, 0, 0, 256, 16);
}

bool kit_chrome(int s, const char *name)
{
    const uint16_t *px = s == TOP ? host_backdrop() : NULL;
    if (gfx_chrome(s) == px) return false;
    gfx_set_chrome(s, px);
    return true;
}

// ---------------------------------------------------------------------------
// The keyboard, with the caps of the DS's search page (ntr/displays.h)

uint16_t kit_cap(int id, int x, int y, int w, int h, bool mark, bool control)
{
    const uint16_t c = mark ? f[FOCUS] : control ? mix(f[BODY], f[RIM], 6) : f[BODY];
    face(BOT, x, y, w, h, c, h / 3, 7);
    return c;
}

void kit_key(int id, int page, bool shifted, int focus, const char *enter)
{
    const keycap_box_t b = keycap_box(id);
    const int x = b.x + 1, y = b.y + 1, w = b.w - 2, h = b.h - 2, cx = x + w / 2, cy = y + h / 2;
    const bool here = focus == id, mark = here || id == CAP_OK || (id == CAP_SHIFT && shifted);
    const uint16_t cap = kit_cap(id, x, y, w, h, mark, id == CAP_SHIFT || id >= CAP_DEL), ink = mark ? kit_ink(cap) : f[INK];
    if (here && id == CAP_OK) rect(BOT, cx - 6, y + h - 4, 13, 1, ink);
    switch (id)
    {
    case CAP_SHIFT:
        for (int i = 0; i < 7; i++) rect(BOT, cx - i, cy - 6 + i, 2 * i + 1, 1, ink);
        rect(BOT, cx - 3, cy, 7, 5, ink);
        return;
    case CAP_DEL:
        for (int i = 0; i < 6; i++) rect(BOT, cx - 9 + i, cy - i, 1, 1 + 2 * i, ink);
        rect(BOT, cx - 4, cy - 5, 13, 11, ink);
        for (int i = -3; i <= 3; i++)
        {
            rect(BOT, cx + 2 + i, cy + i, 1, 1, cap);
            rect(BOT, cx + 2 - i, cy + i, 1, 1, cap);
        }
        return;
    case CAP_LEFT: kit_triangle(BOT, cx - 3, cy - 5, 6, 11, -1, ink); return;
    case CAP_RIGHT: kit_triangle(BOT, cx - 3, cy - 5, 6, 11, 1, ink); return;
    default: break;
    }
    const char *t = id == CAP_LANGUAGE ? page == KBD_KO ? "ABC" : TX("한글", "KO") :
                    id == CAP_SYMBOL ? page == KBD_SYMBOL ? TX("복귀", "abc") : "#+=" :
                    id == CAP_SPACE ? TX("띄어쓰기", "Space") : id == CAP_OK ? enter ? enter : TX("확인", "OK") :
                    keycap_glyph(page, shifted, id);
    gfx_text(BOT, FONT_12, x + 1, cy - 6, w - 2, t, ink, CENTER, 0);
}
