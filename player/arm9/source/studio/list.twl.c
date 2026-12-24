#include <string.h>
#include <nds.h>
#include "list.h"

static void bounds(list_t *l)
{
    int max = l->count - l->rows;
    if (l->top > max) l->top = max;
    if (l->top < 0) l->top = 0;
}

void list_at(list_t *l, int cursor)
{
    if (cursor >= l->count) cursor = l->count - 1;
    if (cursor < 0) cursor = 0;
    l->cursor = cursor;
    if (cursor < l->top) l->top = cursor;
    if (cursor >= l->top + l->rows) l->top = cursor - l->rows + 1;
    bounds(l);
}

void list_draw(list_t *l, bool all, const char *empty)
{
    bounds(l);
    for (int i = 0; i < l->rows; i++)
    {
        const int at = l->top + i, y = l->y + i * LIST_ROW;
        const bool there = at < l->count, on = there && at == l->cursor;
        uint32_t key = hi(hi(there ? l->key(at) : 0x55, on), hi(there, !l->count && i == 0));
        if (!all && l->drawn[i] == key) continue;
        l->drawn[i] = key;
        fill(BOT, 0, y, 246, LIST_ROW, T->panel);
        if (!there)
        {
            if (!l->count && !i && empty) label(BOT, 10, y + 4, 230, empty, T->sub, LEFT);
            continue;
        }
        if (on) { if (!put(BOT, "row_sel20", 0, y)) rect(BOT, 0, y, 244, LIST_ROW, T->accent_light); }
        else if (i > 0) rect(BOT, 4, y, 236, 1, kit_skinned() ? T->line : T->bg);
        l->row(at, 6, y + 4, 234, on);
    }
    int h = l->rows * LIST_ROW, th = l->count > l->rows ? (h - 4) * l->rows / l->count : 0;
    if (th && th < 12) th = 12;
    int ty = th ? l->y + 2 + (h - 4 - th) * l->top / (l->count - l->rows) : 0;
    if (all || l->thumb != ty * 256 + th)
    {
        l->thumb = ty * 256 + th;
        fill(BOT, 246, l->y, 10, h, T->panel);
        if (th)
        {
            rrect(BOT, 248, ty, 6, th, T->scroll);
            if (kit_skinned()) rect(BOT, 249, ty + 1, 1, th - 2, blend(T->scroll, 0xffff, 110));
        }
    }
}

int list_input(list_t *l, const pad_t *p)
{
    const int h = l->rows * LIST_ROW;
    if (p->tap && p->y >= l->y && p->y < l->y + h)
    {
        l->touch = true;
        l->drag = p->x >= 244;
        l->y0 = p->y;
        l->top0 = l->top;
        return -2;
    }
    if (l->touch && p->touch)
    {
        if (p->x >= 240 && l->drag && l->count > l->rows)
        {
            l->top = (p->y - l->y) * l->count / h - l->rows / 2;
            bounds(l);
            return -2;
        }
        if (p->y - l->y0 > 6 || l->y0 - p->y > 6) l->drag = true;
        if (l->drag) l->top = l->top0 - (p->y - l->y0) / LIST_ROW;
        bounds(l);
        return -2;
    }
    if (l->touch && p->lift)
    {
        l->touch = false;
        int at = l->top0 + (l->y0 - l->y) / LIST_ROW;
        if (l->drag || at >= l->count) return -2;
        if (at == l->cursor) return at;
        l->cursor = at;
        return -2;
    }
    int step = p->rep & KEY_UP ? -1 : p->rep & KEY_DOWN ? 1 : p->rep & KEY_LEFT ? -l->rows : p->rep & KEY_RIGHT ? l->rows : 0;
    if (step && l->count)
    {
        if (l->cursor == 0 && step == -1) list_at(l, l->count - 1);
        else if (l->cursor == l->count - 1 && step == 1) list_at(l, 0);
        else list_at(l, l->cursor + step);
        return -2;
    }
    if ((p->down & KEY_A) && l->count) return l->cursor;
    return -1;
}
