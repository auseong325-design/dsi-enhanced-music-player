// All pages of the flipbook at once: choosing one or several, copying them,
// throwing them away and putting them elsewhere.
#include <stdio.h>
#include <stdlib.h>
#include <nds.h>
#include "flip_ui.h"

enum { COLS = 5, ROWS = 3, GRID = 26, STEP_X = 50, STEP_Y = 39, CELLS = 30, P_ROLL = 28 };
static int top, grab_y, grab_top;
static bool grabbed, moved;

static int rows(void) { return (flip_count(book()) + COLS - 1) / COLS; }

static void hold(void)
{
    if (top > rows() - ROWS) top = rows() - ROWS;
    if (top < 0) top = 0;
}

static void follow(void)
{
    const int row = flip_at(book()) / COLS;
    if (row < top) top = row;
    if (row >= top + ROWS) top = row - ROWS + 1;
    hold();
}

static int first(void) { const int at = flip_at(book()); return fu->anchor < at ? fu->anchor : at; }
static int chosen(void) { return abs(fu->anchor - flip_at(book())) + 1; }

void sheet_open(void)
{
    fu->range = grabbed = false;
    fu->anchor = flip_at(book());
    top = fu->anchor / COLS - 1;
    follow();
}

void sheet_draw(bool all)
{
    char t[40];
    (void)all;
    hold();
    const int from = first(), n = chosen();
    if (n > 1) snprintf(t, sizeof(t), TX("%d장 고름", "%d pages"), n);
    else snprintf(t, sizeof(t), "%s", TX("장 모아 보기", "All pages"));
    title(t);
    action(fu->range ? TX("한 장만", "One") : TX("여러 장", "Range"));
    for (int i = 0; i < COLS * ROWS; i++)
    {
        const int page = top * COLS + i;
        look_cell(BOT, CELLS + i, 5 + i % COLS * STEP_X, GRID + i / COLS * STEP_Y, page, page >= from && page < from + n, false);
    }
    const int all_rows = rows() > ROWS ? rows() : ROWS, h = ROWS * STEP_Y - 4;
    if (part(P_ROLL, hi(top, all_rows)))
    {
        fill(BOT, 253, GRID, 3, h, T->bg);
        if (all_rows > ROWS) rect(BOT, 254, GRID + h * top / all_rows, 2, h * ROWS / all_rows, T->accent);
    }
    btn(B_S_COPY, 4, 144, 61, 22, false, TX("복사", "Copy"));
    btn(B_S_PASTE, 67, 144, 61, 22, false, TX("붙이기", "Paste"));
    btn(B_S_TWICE, 130, 144, 61, 22, false, TX("똑같이", "Double"));
    btn(B_S_DROP, 193, 144, 59, 22, false, TX("지우기", "Delete"));
    btn(B_S_BACK, 4, 168, 61, 22, false, TX("◀ 옮기기", "◀ Move"));
    btn(B_S_ON, 67, 168, 61, 22, false, TX("옮기기 ▶", "Move ▶"));
    btn(B_S_EMPTY, 130, 168, 61, 22, false, TX("빈 장", "Empty"));
    btn(B_S_DRAW, 193, 168, 59, 22, true, TX("그리기", "Draw"));
}

static void go_to(int page, bool stretch)
{
    if (page < 0) page = 0;
    if (page >= flip_count(book())) page = flip_count(book()) - 1;
    if (page != flip_at(book()))
    {
        if (!flip_go(book(), page)) { flip_full(); return; }
        flip_turned();
    }
    if (!stretch) fu->anchor = page;
    follow();
}

void sheet_event(int id)
{
    flip_t *b = book();
    const int from = first(), n = chosen(), before = fu->anchor < flip_at(b);
    char t[40];
    if (id == EV_ACTION)
    {
        fu->range = !fu->range;
        if (!fu->range) fu->anchor = flip_at(b);
        return;
    }
    if (id == B_S_DRAW) { flip_view_set(VIEW_DRAW); return; }
    if (id == B_S_COPY)
    {
        if (!flip_copy(b, from, n)) { flip_full(); return; }
        snprintf(t, sizeof(t), TX("%d장 복사함", "Copied: %d"), n);
        toast(t);
        return;
    }
    bool ok = true;
    if (id == B_S_PASTE)
    {
        if (!b->clips) { toast(TX("복사한 장이 없어요", "Nothing copied")); return; }
        const int k = flip_paste(b, from + n);
        if ((ok = k > 0)) { fu->anchor = from + n + k - 1; fu->range |= k > 1; }
    }
    else if (id == B_S_TWICE)
    {
        if ((ok = flip_repeat(b, from, n))) fu->anchor = from + 2 * n - 1;
    }
    else if (id == B_S_DROP)
    {
        if ((ok = flip_delete(b, from, n)))
        {
            snprintf(t, sizeof(t), TX("%d장 지움", "Deleted: %d"), n);
            toast(t);
            fu->anchor = flip_at(b);
            fu->range = false;
        }
    }
    else if (id == B_S_EMPTY)
    {
        if ((ok = flip_insert(b, from + n, false))) { fu->anchor = from + n; fu->range = false; }
    }
    else if (id == B_S_BACK || id == B_S_ON)
    {
        const int to = id == B_S_ON ? from + 1 : from - 1;
        if (to < 0 || to + n > flip_count(b)) return;
        if ((ok = flip_move(b, from, n, to))) fu->anchor = n == 1 ? to : before ? to : to + n - 1;
    }
    else return;
    if (!ok) { flip_full(); return; }
    flip_changed();
    flip_turned();
    follow();
}

static void answered(int i)
{
    static const uint8_t what[] = {B_S_COPY, B_S_PASTE, B_S_TWICE, B_S_DROP, B_S_BACK, B_S_ON, B_S_EMPTY};
    if (i >= 0 && i < 7) sheet_event(what[i]);
    else if (i == 7) sheet_event(EV_ACTION);
}

void sheet_menu(void)
{
    static const char *items[8];
    items[0] = TX("복사", "Copy"); items[1] = TX("붙이기", "Paste");
    items[2] = TX("똑같은 장 추가", "Double"); items[3] = TX("지우기", "Delete");
    items[4] = TX("앞으로 옮기기", "Move back"); items[5] = TX("뒤로 옮기기", "Move on");
    items[6] = TX("빈 장 추가", "Add empty"); items[7] = fu->range ? TX("한 장만 고르기", "Choose one") : TX("여러 장 고르기", "Choose several");
    ask(TX("장", "Pages"), items, 8, answered);
}

bool sheet_input(const pad_t *p)
{
    const uint32_t free_key = sp.left ? KEY_R : KEY_L;
    if ((p->down & KEY_B) || (p->tap && p->y < STRIP && p->x < 55)) { flip_view_set(VIEW_DRAW); return true; }
    if (p->tap && p->y >= STRIP && p->y < GRID + ROWS * STEP_Y)
    {
        grabbed = true;
        moved = false;
        grab_y = p->y;
        grab_top = top;
        return true;
    }
    if (grabbed && p->touch)
    {
        const int d = grab_y - p->y;
        if (abs(d) > 9) moved = true;
        if (moved) { top = grab_top + (d + (d > 0 ? STEP_Y / 2 : -STEP_Y / 2)) / STEP_Y; hold(); }
        return true;
    }
    if (grabbed)
    {
        grabbed = false;
        const int c = (p->x - 3) / STEP_X, r = (p->y - GRID + 2) / STEP_Y, page = (top + r) * COLS + c;
        if (moved || !p->lift || c >= COLS || r >= ROWS || page >= flip_count(book())) return true;
        if (!fu->range && page == flip_at(book())) flip_view_set(VIEW_DRAW);
        else go_to(page, fu->range);
        return true;
    }
    const int dx = ((p->rep & KEY_RIGHT) != 0) - ((p->rep & KEY_LEFT) != 0), dy = ((p->rep & KEY_DOWN) != 0) - ((p->rep & KEY_UP) != 0);
    if (dx || dy)
    {
        if (p->held & free_key) fu->range = true;
        go_to(flip_at(book()) + dx + dy * COLS, fu->range);
        return true;
    }
    if (p->down & KEY_A) { flip_view_set(VIEW_DRAW); return true; }
    if (p->down & KEY_X) { sheet_event(B_S_COPY); return true; }
    if (p->down & KEY_Y) { sheet_event(B_S_PASTE); return true; }
    return false;
}
