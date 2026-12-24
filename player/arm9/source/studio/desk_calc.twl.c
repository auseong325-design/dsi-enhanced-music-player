// The calculator: a strip of paper with the sums above the display.
#include <stdio.h>
#include <string.h>
#include <nds.h>
#include "desk_tools.h"

static calc_t calc;                 // stays while the player runs

static const char keys[25] = "R789/CP456*BQ123-%N0Z.+=";
static const char *const names[24] = {"MR", "7", "8", "9", "÷", "C", "M+", "4", "5", "6", "×", "", "M-", "1", "2", "3", "－", "%",
                                      "+/-", "0", "00", ".", "＋", "＝"};
enum { PAPER_X = 40, PAPER_W = 176, PAPER_BOTTOM = 126, LINE_H = 13 };

static void press(int i)
{
    if ((unsigned)i >= 24) return;
    if (keys[i] != 'Z') { calc_key(&calc, keys[i]); return; }
    calc_key(&calc, '0');
    if (strcmp(calc.typed, "0")) calc_key(&calc, '0');
}

static void draw_paper(void)
{
    if (!part(1, calc.lines + 1)) return;
    const uint16_t paper = RGB(252, 250, 240), ink = RGB(52, 60, 96), edge = RGB(206, 200, 184), red = RGB(200, 40, 48);
    fill(TOP, PAPER_X - 8, 38, PAPER_W + 16, PAPER_BOTTOM - 38, T->bg);
    // It comes out of the machine as sums are done, torn off at the top.
    int rows = calc.lines > 3 ? 3 : calc.lines, y = PAPER_BOTTOM - 12 - rows * 2 * LINE_H;
    if (y < 40) y = 40;
    for (int i = 0; i < PAPER_W; i++)
    {
        const int cut = i % 6 < 3 ? i % 6 : 6 - i % 6;
        rect(TOP, PAPER_X + i, y + cut, 1, PAPER_BOTTOM - y - cut, i == 0 || i == PAPER_W - 1 ? edge : paper);
        rect(TOP, PAPER_X + i, y + cut, 1, 1, edge);
    }
    for (int r = 0; r < rows; r++)
    {
        const int i = (calc.lines - rows + r) % CALC_TAPE, at = PAPER_BOTTOM - 4 - (rows - r) * 2 * LINE_H;
        const bool bad = *calc.tape[i].result == 'E';
        char g[32] = "= ";
        if (bad) snprintf(g, sizeof(g), "%s", TX("셀 수 없음", "No result"));
        else calc_group(calc.tape[i].result, g + 2, sizeof(g) - 2);
        label(TOP, PAPER_X + 8, at, PAPER_W - 16, calc.tape[i].sum, ink, RIGHT);
        label(TOP, PAPER_X + 8, at + LINE_H, PAPER_W - 16, g, bad ? red : ink, RIGHT);
    }
}

static void draw_glass(void)
{
    // Twelve digits with their points and commas, ghosts behind them.
    static const seg_t face = {12, 25, 3, 4};
    enum { X = 16, Y = 126, W = 224, H = 58, RIGHT_END = 230, STEP = 16 };
    char t[20], flags[48];
    calc_text(&calc, t);
    const bool shown_error = calc.error != CALC_OK, memory = calc.memory.d[0] != 0;
    snprintf(flags, sizeof(flags), "%s", calc.error == CALC_ZERO ? TX("0으로 나눌 수 없어요", "Cannot divide by zero") :
             calc.error == CALC_FULL ? TX("열두 자리를 넘었어요", "More than 12 digits") : "");
    if (part(0, 1)) desk_window(X, Y, W, H);
    if (part(2, hi(hs(hs(1, t), flags), calc.op * 2 + memory)))
    {
        rect(TOP, X + 6, Y + 8, W - 12, 13, T->panel);
        if (memory) label(TOP, X + 12, Y + 8, 14, "M", T->text, LEFT);
        if (*flags) label(TOP, X + 28, Y + 8, 150, flags, desk_day_inks()[0], LEFT);
        const char *op = calc.op == '+' ? "＋" : calc.op == '-' ? "－" : calc.op == '*' ? "×" : calc.op == '/' ? "÷" : "";
        label(TOP, X + W - 30, Y + 8, 18, op, T->text, RIGHT);
        rect(TOP, X + 6, Y + 21, W - 12, H - 27, T->panel);
        // From the right: the digit, its point or comma in the gap behind it.
        int cell = 0, len = (int)strlen(t), whole = (int)strcspn(t, ".");
        if (shown_error) { strcpy(t, "E"); len = whole = 1; }
        for (int i = len - 1; i >= 0; i--)
        {
            if (t[i] == '.') continue;
            const int x = RIGHT_END - 12 - cell * STEP;
            const char d[2] = {t[i], 0};
            seg_text(TOP, &face, x, Y + 23, d, T->text, desk_ghost());
            if (t[i + 1] == '.') rect(TOP, x + 13, Y + 45, 3, 3, T->text);
            else if (i < whole - 1 && (whole - 1 - i) % 3 == 0 && t[i] != '-') { rect(TOP, x + 13, Y + 45, 3, 3, T->text); rect(TOP, x + 13, Y + 48, 2, 1, T->text); }
            cell++;
        }
        for (; cell < 13; cell++) seg_text(TOP, &face, RIGHT_END - 12 - cell * STEP, Y + 23, " ", T->text, desk_ghost());
    }
}

static void calc_draw(bool all)
{
    char held[40] = "", number[20];
    if (calc.memory.d[0]) { num_text(&calc.memory, number); strcpy(held, "M "); calc_group(number, held + 2, sizeof(held) - 2); }
    desk_head(TX("계산기", "Calculator"), held);
    draw_paper();
    draw_glass();
    title(TX("계산기", "Calculator"));
    action(TX("종이 뜯기", "Tear off"));
    for (int i = 0; i < 24; i++)
    {
        const int x = 5 + i % 6 * 42, y = 26 + i / 6 * 30, w = 38, h = 27;
        btn(i, x, y, w, h, keys[i] == '=', names[i]);
        if (keys[i] != 'B') continue;
        const bool on = pressed(i) || focus() == i;
        if (part(3, on)) sprite_draw(BOT, &desk_rub, x + (w - 15) / 2, y + (h - 9) / 2, on ? T->btn_on_text : T->btn_text);
    }
}

static void calc_event(int id)
{
    if (id == EV_ACTION) { calc.lines = 0; redraw_all(); }
    else press(id);
}

static bool calc_input(const pad_t *p)
{
    if (p->down & KEY_X) { press(23); return true; }
    if (p->rep & KEY_Y) { press(11); return true; }
    if (focus() < 0 && (p->rep & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))) { set_focus(8); return true; }   // the 5
    return false;
}

static void calc_enter(void) {}
const tool_t tool_calc = {calc_enter, calc_draw, calc_event, calc_input, NULL};
