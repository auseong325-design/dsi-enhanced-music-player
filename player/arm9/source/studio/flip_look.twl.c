// What the flipbook page shows: the paper below, the small pictures above and
// the tools.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "flip_ui.h"
#include "icons.h"

enum { SHOW_WEIGHT = 22, THUMB_WEIGHT = 34 };   // keep thin lines dark
enum { P_CELL = 1, P_INK = 10, P_KIND = 14, P_SIZE = 20, P_TOOL = 24, P_SPEED = 25 };

int flip_side(int x, int w) { return sp.left ? 256 - x - w : x; }

static uint16_t edge(void) { return blend(T->line, T->text, 90); }

int look_floor(void)
{
    if (fu->hidden && !fu->book.lifted) return 192;
    return fu->tray && fu->view == VIEW_DRAW ? TRAY : BAR;
}

void look_paper(int x0, int y0, int x1, int y1)
{
    const bool film = fu->view == VIEW_PLAY;
    const int look = flip_look(book(), film ? fu->film : flip_at(book())), floor = look_floor();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 256) x1 = 256;
    if (y1 > floor) y1 = floor;
    if (x0 >= x1 || y0 >= y1) return;
    flip_colors_t c;
    flip_colors(look, &c);
    c.ghost[0] = flip_ghost_color(look, FLIP_BEFORE);
    c.ghost[1] = flip_ghost_color(look, sp.onion == 3 ? FLIP_AFTER : FLIP_LONG_BEFORE);
    gfx_dirty(BOT, x0, y0, x1 - x0, y1 - y0);
    flip_show(utext_fb(BOT), film ? &fu->shown : book()->now, !film && sp.onion ? fu->ghost[0] : NULL,
              !film && sp.onion > 1 ? fu->ghost[1] : NULL, &c, x0, y0, x1, y1);
}

void look_ghosts(void)
{
    const int at = flip_at(book()), page[2] = {at - 1, sp.onion == 3 ? at + 1 : at - 2};
    for (int i = 0; i < 2; i++)
    {
        if (sp.onion <= i || page[i] < 0 || page[i] >= flip_count(book())) { memset(fu->ghost[i], 0, sizeof(fu->ghost[i])); continue; }
        flip_read(book(), page[i], &fu->page);
        flip_ghost(&fu->page, fu->ghost[i]);
    }
}

void look_show(const flip_bits_t *p, int look, int x0, int y0, int x1, int y1)
{
    const int a = x0 * SHOW_W / 256, b = y0 * SHOW_H / 192, c = (x1 * SHOW_W + 255) / 256, d = (y1 * SHOW_H + 191) / 192;
    if (a >= c || b >= d) return;
    gfx_dirty(TOP, SHOW_X + a, SHOW_Y + b, c - a, d - b);
    flip_small(p, look, SHOW_W, SHOW_H, SHOW_WEIGHT, utext_fb(TOP) + SHOW_Y * 256 + SHOW_X, 256, a, b, c, d);
}

void look_frame(void)
{
    const int x = SHOW_X - 1, y = SHOW_Y - 1, w = SHOW_W + 2, h = SHOW_H + 2;
    rect(TOP, x, y, w, 1, T->accent);
    rect(TOP, x, y + h - 1, w, 1, T->accent);
    rect(TOP, x, y, 1, h, T->accent);
    rect(TOP, x + w - 1, y, 1, h, T->accent);
}

// ---------------------------------------------------------------------------
// Small pictures, made once. A drawing keeps its number until it changes, so
// equal pages share one.

static const uint16_t *thumb(int page)
{
    const flip_t *b = book();
    const int look = flip_look(b, page);
    const uint32_t serial = flip_serial(b, page);
    thumb_t *t = &fu->thumb[0];
    if (!serial)
    {
        t = &fu->live;
        if (t->serial == fu->edits && t->look == look) return t->px;
    }
    else
        for (int i = 0; i < THUMBS; i++)
        {
            thumb_t *k = &fu->thumb[i];
            if (k->serial == serial && k->look == look) { k->used = ++fu->clock; return k->px; }
            if (k->used < t->used) t = k;
        }
    if (fu->budget <= 0) { fu->waiting = true; return NULL; }
    fu->budget--;
    const flip_bits_t *p = b->now;
    if (page != flip_at(b)) { flip_read(b, page, &fu->page); p = &fu->page; }
    flip_small(p, look, TINY_W, TINY_H, THUMB_WEIGHT, t->px, TINY_W, 0, 0, TINY_W, TINY_H);
    t->serial = serial ? serial : fu->edits;
    t->look = look;
    t->used = ++fu->clock;
    return t->px;
}

static void outline(int s, int x, int y, int w, int h, uint16_t c)
{
    rect(s, x, y, w, 1, c); rect(s, x, y + h - 1, w, 1, c);
    rect(s, x, y, 1, h, c); rect(s, x + w - 1, y, 1, h, c);
}

void look_cell(int s, int slot, int x, int y, int page, bool on, bool faint)
{
    const int w = TINY_W + 2, h = TINY_H + 2;
    const bool there = page >= 0 && page < flip_count(book());
    if (!there)
    {
        if (!part(slot, 3 + faint)) return;
        fill(s, x - 1, y - 1, w + 2, h + 2, T->bg);
        if (faint) outline(s, x, y, w, h, blend(T->bg, T->line, 160));
        return;
    }
    const uint16_t *px = thumb(page);
    uint32_t serial = flip_serial(book(), page);
    if (!serial) serial = fu->edits | 1u << 31;
    const int look = flip_look(book(), page);
    if (!part(slot, hi(hi(hi(hi(1, serial), px != NULL), look), on))) return;
    if (!on) fill(s, x - 1, y - 1, w + 2, h + 2, T->bg);
    else rect(s, x - 1, y - 1, w + 2, h + 2, T->accent);
    if (!on) rect(s, x, y, w, h, edge());
    if (px) pixels_draw(s, px, TINY_W, TINY_W, TINY_H, x + 1, y + 1);
    else rect(s, x + 1, y + 1, TINY_W, TINY_H, flip_paper(look));
}

void look_strip(void)
{
    const bool film = fu->view == VIEW_PLAY;
    const int at = film ? fu->film : flip_at(book()), first = film ? at - at % STRIP_N : at - STRIP_N / 2;
    for (int i = 0; i < STRIP_N; i++) look_cell(TOP, P_CELL + i, 7 + i * 49, 151, first + i, first + i == at, true);
}

// ---------------------------------------------------------------------------
// Tools

static void disc(int x, int y, int d, int tone, uint16_t c, bool ring)
{
    // x, y: the upper left corner of the square around it.
    for (int j = 0; j < d; j++)
        for (int i = 0; i < d; i++)
        {
            const int a = 2 * i + 1 - d, b = 2 * j + 1 - d, r = a * a + b * b;
            if (r > d * d || (ring && r < (d - 3) * (d - 3))) continue;
            if (tone == FLIP_HALF && (i ^ j) & 1) continue;
            if (tone == FLIP_LIGHT && (j & 1 || (i + (j & 2) / 2 * 2) & 3)) continue;
            rect(BOT, x + i, y + j, 1, 1, c);
        }
}

static bool lit(int id, bool on) { return on ^ (pressed(id) || focus() == id); }
static uint16_t ink_on(bool on) { return on ? T->btn_on_text : T->btn_text; }

static void kind_button(int id, int slot, int x, int y, int w, int h, bool on, int kind)
{
    static const uint8_t icon[K_COUNT] = {IC_T_PEN, 0, 0, IC_T_ERASER, IC_T_FILL, IC_T_SELECT};
    btn_icon(id, x, y, w, h, on, NULL, icon[kind]);
    on = lit(id, on);
    if (icon[kind] || !part(slot, hi(hi(on, id), x))) return;
    disc(x + (w - 13) / 2, y + (h - 13) / 2, 13, kind == K_HALF ? FLIP_HALF : FLIP_LIGHT, ink_on(on), false);
}

static void triangle(int id, int slot, int x, int y, int w, int h, int dir)
{
    btn(id, x, y, w, h, false, NULL);
    const bool on = lit(id, false);
    if (part(slot, hi(on, x))) kit_triangle(BOT, x + (w - 7) / 2, y + (h - 9) / 2, 7, 9, dir, ink_on(on));
}

static void tray(void)
{
    const int y = TRAY + 3, h = 22;
    for (int i = 0; i < K_COUNT; i++) kind_button(B_KIND + i, P_KIND + i, flip_side(3 + i * 24, 23), y, 23, h, fu->kind == i, i);
    if (fu->kind == K_SELECT)
    {
        btn(B_PASTE, flip_side(152, 43), y, 43, h, false, TX("붙이기", "Paste"));
        btn(B_WHOLE, flip_side(196, 29), y, 29, h, false, TX("전체", "All"));
    }
    else
        for (int i = 0; i < 3; i++)
        {
            static const uint8_t dot[K_COUNT][3] = {{1, 2, 4}, {5, 9, 13}, {5, 9, 13}, {5, 9, 14}, {13, 13, 13}};
            const int id = B_SIZE + fu->kind * 3 + i, x = flip_side(152 + i * 24, 23), d = dot[fu->kind][i];
            btn(id, x, y, 23, h, fu->size[fu->kind] == i, NULL);
            const bool on = lit(id, fu->size[fu->kind] == i);
            if (!part(P_SIZE + i, hi(on, id))) continue;
            const int tone = fu->kind == K_FILL ? i : fu->kind == K_HALF ? FLIP_HALF : fu->kind == K_LIGHT ? FLIP_LIGHT : FLIP_SOLID;
            disc(x + (23 - d) / 2, y + (h - d) / 2, d, tone, ink_on(on), fu->kind == K_ERASER);
        }
    btn_icon(B_REDO, flip_side(228, 25), y, 25, h, false, NULL, IC_T_REDO);
}

static void inks(void)
{
    const int look = flip_look(book(), flip_at(book()));
    for (int i = 0; i < FLIP_INKS; i++)
    {
        const int x = flip_side(216, 38) + i * 13, y = 167;
        const bool on = flip_ink(look, fu->layer) == i;
        const bool can = on || flip_ink(look, fu->layer ^ 1) == i || fu->one_ink;
        const bool at = pressed(B_INK + i) || focus() == B_INK + i;
        zone(B_INK + i, x, y - 2, 13, 27);
        if (!part(P_INK + i, hi(hi(hi(hi(look, on), can), at), i))) continue;
        const uint16_t c = flip_ink_color(look, i);
        fill(BOT, x, y, 12, 23, T->bg);
        rect(BOT, x, y, 12, 23, on || at ? T->text : edge());
        if (on) rect(BOT, x + 1, y + 1, 10, 21, T->panel);
        rect(BOT, x + (on ? 2 : 1), y + (on ? 2 : 1), on ? 8 : 10, on ? 19 : 21, can ? c : blend(c, T->bg, 190));
    }
}

void look_bar(bool all)
{
    const int y = 167, h = 23;
    char t[24];
    if (fu->hidden && !fu->book.lifted)
    {
        // Over the paper, which may just have been drawn again.
        if (!fu->handle || fu->view != VIEW_DRAW) return;
        const int x = flip_side(234, 20);
        zone(B_HANDLE, x, 170, 20, 20);
        kit_button(BOT, x, 170, 20, 20, pressed(B_HANDLE), NULL);
        icon_draw(BOT, IC_MENU, x + 4, 175, ink_on(pressed(B_HANDLE)));
        gfx_dirty(BOT, x, 170, 20, 20);
        return;
    }
    if (all)
    {
        const int top = look_floor();
        fill(BOT, 0, top, 256, 192 - top, T->bg);
        rect(BOT, 0, top, 256, 1, edge());
    }
    if (fu->view == VIEW_PLAY)
    {
        const int speed = book()->head->speed;
        btn(B_PLAY, flip_side(3, 50), y, 50, h, true, TX("멈춤", "Stop"));
        btn(B_SLOW, flip_side(63, 120), y, 27, h, false, "-");
        btn(B_FAST, flip_side(63, 120) + 93, y, 27, h, false, "+");
        if (part(P_SPEED, hi(speed, 1)))
        {
            const int x = flip_side(63, 120) + 28;
            if (speed % 10) snprintf(t, sizeof(t), TX("%d.%d장/초", "%d.%d/s"), speed / 10, speed % 10);
            else snprintf(t, sizeof(t), TX("%d장/초", "%d/s"), speed / 10);
            fill(BOT, x, y, 64, h, T->bg);
            label(BOT, x, y + 5, 64, t, T->text, CENTER);
        }
        btn(B_LOOP, flip_side(193, 60), y, 60, h, book()->head->loop, TX("반복", "Loop"));
        return;
    }
    if (fu->book.lifted)
    {
        btn(B_COPY, flip_side(3, 58), y, 58, h, false, TX("복사", "Copy"));
        btn(B_CUT, flip_side(64, 58), y, 58, h, false, TX("오리기", "Cut"));
        btn(B_WIPE, flip_side(125, 58), y, 58, h, false, TX("지우기", "Erase"));
        btn(B_PUT, flip_side(186, 67), y, 67, h, true, TX("놓기", "Place"));
        return;
    }
    static const char *const ko[] = {"비침", "비침 1", "비침 2", "앞뒤"}, *const en[] = {"Trace", "Trace 1", "Trace 2", "Both"};
    const int turn = flip_side(3, 37);      // back stays on the left for both hands
    triangle(B_PREV, P_TOOL + 2, turn, y, 18, h, -1);
    triangle(B_NEXT, P_TOOL + 3, turn + 19, y, 18, h, 1);
    btn(B_PLAY, flip_side(42, 33), y, 33, h, true, TX("재생", "Play"));
    btn(B_ADD, flip_side(76, 27), y, 27, h, false, TX("+장", "Add"));
    btn(B_ONION, flip_side(104, 43), y, 43, h, false, language_en ? en[sp.onion] : ko[sp.onion]);
    kind_button(B_TOOL + fu->kind, P_TOOL, flip_side(148, 23), y, 23, h, fu->tray, fu->kind);
    btn_icon(B_UNDO, flip_side(172, 21), y, 21, h, false, NULL, IC_T_UNDO);
    btn_icon(B_MENU, flip_side(194, 19), y, 19, h, false, NULL, IC_MENU);
    inks();
    if (fu->tray) tray();
}

// ---------------------------------------------------------------------------

// Straight to the LCD: nothing else is drawn meanwhile.
enum { NOTE_X = 68, NOTE_Y = 76, NOTE_W = 120 };

void look_opening(void)
{
    panel(BOT, NOTE_X, NOTE_Y, NOTE_W, 32);
    label(BOT, NOTE_X + 6, NOTE_Y + 10, NOTE_W - 12, TX("여는 중", "Opening"), T->text, CENTER);
}

void look_saving(int done, int all)
{
    static int last;
    if (all < 12) return;
    const int now = done * (NOTE_W - 24) / all;
    if (!done)
    {
        panel(BOT, NOTE_X, NOTE_Y, NOTE_W, 40);
        label(BOT, NOTE_X + 6, NOTE_Y + 8, NOTE_W - 12, TX("저장하는 중", "Saving"), T->text, CENTER);
        rect(BOT, NOTE_X + 12, NOTE_Y + 28, NOTE_W - 24, 3, T->line);
        last = 0;
    }
    if (now > last) rect(BOT, NOTE_X + 12 + last, NOTE_Y + 28, now - last, 3, T->accent);
    last = now;
}
