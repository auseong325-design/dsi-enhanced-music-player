// The desk page without a screen: calculator, dates, Todo.txt and Days.txt,
// the bell's ADPCM and the QR encoder. The QR codes are read back by a
// decoder of its own below: it shares no code or table with qr.c.
//   test_desk          all checks
//   test_desk DIR      also writes DIR/*.pbm and *.txt for another decoder
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "studio/desk_core.h"
#include "../studio.twl/qr.h"

static int checks;
#define OK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
#define IS(a, b) do { checks++; const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_)) \
    { fprintf(stderr, "%s:%d: \"%s\", not \"%s\"\n", __FILE__, __LINE__, a_, b_); abort(); } } while (0)

#ifndef DESK_CLOCK
// ---------------------------------------------------------------------------
static calc_t calc;
static const char *keys(const char *k)
{
    static char out[20];
    memset(&calc, 0, sizeof(calc));
    for (; *k; k++) if (*k != ' ') calc_key(&calc, *k);
    calc_text(&calc, out);
    return out;
}

static void calculator(void)
{
    IS(keys(""), "0");
    IS(keys("0.1+0.2="), "0.3");
    IS(keys("0.3-0.1="), "0.2");
    IS(keys("1.1*1.1="), "1.21");
    IS(keys("0.07*100="), "7");
    IS(keys("4.35*100="), "435");
    IS(keys("1.005*1000="), "1005");
    IS(keys("1/3="), "0.33333333333");
    IS(keys("1/3*3="), "1");
    IS(keys("2/3="), "0.66666666667");
    IS(keys("10/3="), "3.33333333333");
    IS(keys("1/7*7-1="), "0");
    IS(keys("2+3*4="), "20");                   // as on a desk calculator
    IS(keys("5+=="), "15");
    IS(keys("2*="), "4");
    IS(keys("5+3==="), "14");
    IS(keys("100-7=="), "86");
    IS(keys("200+10%="), "220");
    IS(keys("200-10%="), "180");
    IS(keys("200*10%="), "20");
    IS(keys("50/200%="), "25");
    IS(keys("7%"), "0.07");
    IS(keys("5/0="), "E");
    OK(calc.error == CALC_ZERO);
    IS(keys("5/0=7+1="), "E");
    IS(keys("5/0=C7+1="), "8");
    IS(keys("0/5="), "0");
    IS(keys("999999999999+1="), "E");
    OK(calc.error == CALC_FULL);
    IS(keys("999999999999*999999999999="), "E");
    IS(keys("999999999999-999999999998="), "1");
    IS(keys("1234567890123"), "123456789012");  // 12 digits
    IS(keys("0.12345678901234"), "0.12345678901");
    IS(keys("0.00000000001/10="), "0");
    IS(keys("0.00000000001*10000000000="), "0.1");
    IS(keys("-5="), "-5");
    IS(keys("5N"), "-5");
    IS(keys("5N*3="), "-15");
    IS(keys("5*3N="), "-15");
    IS(keys("3-5=N"), "2");
    IS(keys("0N"), "-0");
    IS(keys("0N5"), "-5");
    IS(keys("N"), "0");
    IS(keys("007"), "7");
    IS(keys("1..5"), "1.5");
    IS(keys("."), "0.");
    IS(keys(".5+.5="), "1");
    IS(keys("123BB"), "1");
    IS(keys("1BB"), "0");
    IS(keys("12+3C4="), "16");                  // C takes back the number first
    IS(keys("12+3CC4="), "4");
    IS(keys("5P3PR"), "8");
    IS(keys("5P3QR"), "2");
    IS(keys("5PCCR"), "5");
    IS(keys("5PRR9CCR"), "0");
    IS(keys("2*3P4*5PR"), "26");                // M+ finishes the sum
    IS(keys("5P 10-R="), "5");
    IS(keys("8+*2="), "16");                    // the last sign counts
    IS(keys("8+2*"), "10");
    IS(keys("2+3=4"), "4");
    IS(keys("2+3=*4="), "20");
    IS(keys("99999999.99+0.01="), "100000000");
    IS(keys("0.5-0.75="), "-0.25");
    char g[32];
    calc_group("-1234567.125", g, sizeof(g)); IS(g, "-1,234,567.125");
    calc_group("999", g, sizeof(g)); IS(g, "999");
    calc_group("1000", g, sizeof(g)); IS(g, "1,000");
    calc_group("E", g, sizeof(g)); IS(g, "E");
    keys("1250*3=");
    OK(calc.lines == 1);
    IS(calc.tape[0].sum, "1,250 × 3"); IS(calc.tape[0].result, "3750");

    // Against whole numbers: a and b with two places each.
    srand(7);
    for (int i = 0; i < 200000; i++)
    {
        long long a = rand() % 2000000 - 1000000, b = rand() % 2000000 - 1000000, r;
        char op = "+-*"[rand() % 3], line[64], want[40], *p;
        snprintf(line, sizeof(line), "%lld.%02lld%s%c%lld.%02lld%s=", llabs(a) / 100, llabs(a) % 100, a < 0 ? "N" : "", op,
                 llabs(b) / 100, llabs(b) % 100, b < 0 ? "N" : "");
        r = op == '*' ? a * b : (op == '+' ? a + b : a - b) * 100;
        snprintf(want, sizeof(want), "%s%lld.%04lld", r < 0 ? "-" : "", llabs(r) / 10000, llabs(r) % 10000);
        p = want + strlen(want);
        while (p[-1] == '0') *--p = 0;
        if (p[-1] == '.') *--p = 0;
        IS(keys(line), want);
    }
    // a / b x b is a again, for anything that fits.
    for (int i = 0; i < 50000; i++)
    {
        char line[64], want[24];
        int a = 1 + rand() % 999999, b = 1 + rand() % 999999;
        snprintf(line, sizeof(line), "%d/%d*%d=", a, b, b);
        snprintf(want, sizeof(want), "%d", a);
        IS(keys(line), want);
    }
    // Any keys in any order: a readable display within its digits.
    memset(&calc, 0, sizeof(calc));
    for (int i = 0; i < 2000000; i++)
    {
        calc_key(&calc, "0123456789.+-*/=%CBNRPQ"[rand() % 23]);
        char out[20], group[32];
        calc_text(&calc, out);
        int digits = 0, points = 0;
        for (const char *p = out + (*out == '-'); *p; p++)
        {
            OK((*p >= '0' && *p <= '9') || *p == '.' || !strcmp(out, "E"));
            digits += *p >= '0' && *p <= '9';
            points += *p == '.';
        }
        OK(digits <= 12 && points <= 1 && *out);
        calc_group(out, group, sizeof(group));
    }
}

// ---------------------------------------------------------------------------
static void dates(void)
{
    int y, m, d;
    OK(desk_day(2000, 1, 1) == 0 && desk_day(2000, 12, 31) == 365 && desk_day(1999, 12, 31) == -1);
    OK(desk_day(2001, 2, 29) == NO_DAY && desk_day(2000, 2, 29) == 59 && desk_day(1900, 2, 29) == NO_DAY);
    OK(desk_day(2026, 13, 1) == NO_DAY && desk_day(2026, 0, 1) == NO_DAY && desk_day(2026, 4, 31) == NO_DAY);
    OK(desk_weekday(desk_day(2026, 12, 23)) == 3 && desk_weekday(desk_day(2000, 1, 1)) == 6);
    // Every day against the C library.
    for (int32_t day = desk_day(1902, 1, 1); day < desk_day(2199, 12, 31); day++)
    {
        time_t t = ((time_t)day + 10957) * 86400;
        struct tm tm;
        gmtime_r(&t, &tm);
        desk_date(day, &y, &m, &d);
        OK(y == tm.tm_year + 1900 && m == tm.tm_mon + 1 && d == tm.tm_mday && desk_weekday(day) == tm.tm_wday);
        OK(desk_day(y, m, d) == day);
    }
    char s[16];
    int32_t today = desk_day(2026, 12, 23);
    desk_until(desk_day(2026, 12, 25), today, s, sizeof(s)); IS(s, "D-2");
    desk_until(today, today, s, sizeof(s)); IS(s, "D-Day");
    desk_until(desk_day(2026, 9, 14), today, s, sizeof(s)); IS(s, "D+100");
    desk_until(desk_day(2028, 3, 1), desk_day(2028, 2, 28), s, sizeof(s)); IS(s, "D-2");
    desk_until(desk_day(2027, 3, 1), desk_day(2027, 2, 28), s, sizeof(s)); IS(s, "D-1");
    // 2027 as announced (without the days that follow the moon).
    static const struct { int m, d; const char *name; } known[] = {{1, 1, "신정"}, {3, 1, "삼일절"}, {5, 1, "노동절"}, {5, 3, "대체공휴일"},
        {5, 5, "어린이날"}, {6, 6, "현충일"}, {7, 17, "제헌절"}, {7, 19, "대체공휴일"}, {8, 15, "광복절"}, {8, 16, "대체공휴일"},
        {10, 3, "개천절"}, {10, 4, "대체공휴일"}, {10, 9, "한글날"}, {10, 11, "대체공휴일"}, {12, 25, "성탄절"}, {12, 27, "대체공휴일"}};
    unsigned k = 0;
    for (int32_t day = desk_day(2027, 1, 1); day <= desk_day(2027, 12, 31); day++)
    {
        desk_date(day, &y, &m, &d);
        const char *name = desk_holiday(y, m, d, false);
        if (!name) continue;
        OK(k < sizeof(known) / sizeof(*known) && known[k].m == m && known[k].d == d);
        IS(name, known[k].name);
        k++;
    }
    OK(k == sizeof(known) / sizeof(*known));
    OK(!desk_holiday(2025, 7, 17, false) && !desk_holiday(2025, 5, 1, false) && desk_holiday(2026, 7, 17, false));
    OK(!desk_holiday(2026, 2, 30, false));
}

// ---------------------------------------------------------------------------
static char text[LIST_BYTES + 1];
static lines_t list;
static void load(const char *s, int kind)
{
    strcpy(text, s);
    lines_open(&list, text, sizeof(text), strlen(s), kind, desk_day(2026, 12, 23));
}
static const char *entry(int i, bool *done, char date[16])
{
    static char out[400];
    line_entry_t e;
    OK(lines_get(&list, i, &e));
    snprintf(out, sizeof(out), "%.*s", e.len, e.text);
    int y, m, d;
    if (e.day == NO_DAY) strcpy(date, "-");
    else { desk_date(e.day, &y, &m, &d); snprintf(date, 16, "%s%d-%d-%d", e.yearly ? "*" : "", y, m, d); }
    *done = e.done;
    return out;
}
#define ROW(i, want_done, want_day, want) do { bool done_; char day_[16]; IS(entry(i, &done_, day_), want); OK(done_ == (want_done)); IS(day_, want_day); } while (0)

static void lists(void)
{
    // As written on the console, and in the ways people write on a PC.
    load("[ ] 우유\n[x] 이어폰 팁 새로 사기\n[ ] 2026-12-24 도서관 책 반납\n\n# 이번 주\n- [X] 빨래\n* [ ]  2026.12.31. 정산\n[] 편지\n"
         "  [v]\t2026/1/2 치과\n전화하기\n12/24 케이크\n2026년 12월 5일 회의\n1월 3일 떡국\n3.5인치 디스켓 사기\n24/7 편의점\n1/2컵 설탕\n"
         "[ ]\n   \n[ ] 2026-02-30 없는 날\n[ ] 2026-12-24\n끝", LIST_TODO);
    OK(list.count == 18);
    ROW(0, false, "-", "우유");
    ROW(1, true, "-", "이어폰 팁 새로 사기");
    ROW(2, false, "2026-12-24", "도서관 책 반납");
    ROW(3, false, "-", "# 이번 주");
    ROW(4, true, "-", "빨래");
    ROW(5, false, "2026-12-31", "정산");
    ROW(6, false, "-", "편지");
    ROW(7, true, "2026-1-2", "치과");
    ROW(8, false, "-", "전화하기");
    ROW(9, false, "2026-12-24", "케이크");
    ROW(10, false, "2026-12-5", "회의");
    ROW(11, false, "2027-1-3", "떡국");
    ROW(12, false, "-", "3.5인치 디스켓 사기");
    ROW(13, false, "-", "24/7 편의점");
    ROW(14, false, "-", "1/2컵 설탕");
    ROW(15, false, "-", "2026-02-30 없는 날");
    ROW(16, false, "2026-12-24", "");
    ROW(17, false, "-", "끝");

    // A change touches its own line only.
    load("메모\n\n- [ ] 하나\n  둘 \n", LIST_TODO);
    OK(lines_done(&list, 1, true)); IS(text, "메모\n\n- [x] 하나\n  둘 \n");
    OK(lines_done(&list, 2, true)); IS(text, "메모\n\n- [x] 하나\n  [x] 둘 \n");
    OK(lines_done(&list, 2, false)); IS(text, "메모\n\n- [x] 하나\n  [ ] 둘 \n");
    OK(lines_set(&list, 1, "하나 더", desk_day(2027, 1, 5), false)); IS(text, "메모\n\n- [x] 2027-01-05 하나 더\n  [ ] 둘 \n");
    OK(lines_set(&list, 1, "2/3 셋", NO_DAY, false)); IS(text, "메모\n\n- [x] 2027-02-03 셋\n  [ ] 둘 \n");
    OK(!lines_set(&list, 1, "   ", NO_DAY, false));
    OK(lines_add(&list, "넷\n다섯", NO_DAY, false)); IS(text, "메모\n\n- [x] 2027-02-03 셋\n  [ ] 둘 \n[ ] 넷\n");
    OK(lines_remove(&list, 0)); IS(text, "\n- [x] 2027-02-03 셋\n  [ ] 둘 \n[ ] 넷\n");
    OK(lines_remove(&list, 2) && list.count == 2 && !lines_remove(&list, 2));
    load("[] 빈 칸", LIST_TODO);
    OK(lines_done(&list, 0, true)); IS(text, "[x] 빈 칸");
    OK(lines_add(&list, "새 줄", NO_DAY, false)); IS(text, "[x] 빈 칸\n[ ] 새 줄\n");
    OK(lines_remove(&list, 0) && lines_remove(&list, 0)); IS(text, ""); OK(!list.count);

    // Days.txt: dated lines only; without a year they return every year.
    load("기념일\n2026-12-25 크리스마스\n12-24: 엄마 생신\n3월 2일 개학\n2020.5.1 처음 만난 날\n02-29 윤일\n", LIST_DAYS);
    OK(list.count == 5);
    ROW(0, false, "2026-12-25", "크리스마스");
    ROW(1, false, "*2026-12-24", "엄마 생신");
    ROW(2, false, "*2027-3-2", "개학");
    ROW(3, false, "2020-5-1", "처음 만난 날");
    ROW(4, false, "*2027-2-28", "윤일");
    OK(lines_set(&list, 1, "엄마 생신", desk_day(2026, 12, 24), true));
    OK(lines_add(&list, "여행", desk_day(2027, 7, 1), false) && !lines_add(&list, "날짜 없음", NO_DAY, false));
    IS(text, "기념일\n2026-12-25 크리스마스\n12-24 엄마 생신\n3월 2일 개학\n2020.5.1 처음 만난 날\n02-29 윤일\n2027-07-01 여행\n");

    // More lines than the page shows stay in the file.
    int n = 0;
    for (int i = 0; i < 260; i++) n += sprintf(text + n, "[ ] %d\n", i);
    lines_open(&list, text, sizeof(text), n, LIST_TODO, 0);
    OK(list.count == LIST_MAX && !lines_add(&list, "더", NO_DAY, false));
    OK(lines_remove(&list, 0) && list.count == LIST_MAX);
    ROW(199, false, "-", "200");
    OK(strstr(text, "[ ] 259\n"));
    // No room left.
    char *small = malloc(24);
    strcpy(small, "[ ] 가\n");
    lines_open(&list, small, 24, strlen(small), LIST_TODO, 0);
    OK(lines_add(&list, "나다", NO_DAY, false) && !lines_add(&list, "라", NO_DAY, false) && lines_done(&list, 1, true));
    IS(small, "[ ] 가\n[x] 나다\n");
    free(small);
    // Any bytes: nothing is read or written outside, and every edit holds.
    srand(3);
    for (int i = 0; i < 60000; i++)
    {
        static const char *const bits[] = {"[", "]", "x", " ", "\n", "2026", "-", "12", ".", "/", "년", "월", "일", "가", "\xea", "- ", "24", ":", "\t"};
        size_t len = 0, cap = 64 + rand() % 40;
        char *b = malloc(cap);
        while (len < 56) { const char *p = bits[rand() % 19]; memcpy(b + len, p, strlen(p)); len += strlen(p); }
        lines_open(&list, b, cap, len, rand() & 1, 9000);
        for (int k = 0; k < 6; k++)
        {
            int at = rand() % (list.count + 1), before = list.count;
            line_entry_t e;
            bool there = lines_get(&list, at, &e);
            OK(there == (at < list.count));
            if (there) OK(e.len >= 0 && e.text >= b && e.text + e.len <= b + list.len);
            switch (rand() % 4)
            {
            case 0: if (there && list.kind == LIST_TODO && lines_done(&list, at, true)) { OK(lines_get(&list, at, &e)); OK(e.done); } break;
            case 1: if (lines_set(&list, at, "12월 24일 새 글", NO_DAY, false)) { OK(lines_get(&list, at, &e)); OK(e.day != NO_DAY && list.count == before); } break;
            case 2: if (lines_add(&list, "나", 100, false)) OK(list.count >= before); break;
            case 3: if (lines_remove(&list, at)) OK(list.count == before - 1); break;
            }
            OK(list.len < cap && !b[list.len]);
        }
        free(b);
    }
}

// ---------------------------------------------------------------------------
static void bell(const char *dir)
{
    static uint8_t clip[BELL_BYTES];
    static const int8_t up[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    bell_make(clip);
    OK(!clip[0] && !clip[1] && !clip[2] && !clip[3] && BELL_BYTES % 4 == 0 && BELL_BYTES / 4 <= 512);
    // Step sizes of the format: made from their rule, 7 x 1.1^n, near enough.
    double step[89];
    step[0] = 7;
    for (int i = 1; i < 89; i++) step[i] = step[i - 1] * 1.1;
    double v = 0, loud = 0, quiet = 0;
    int index = 0;
    for (int i = 0; i < (BELL_BYTES - 4) * 2; i++)
    {
        int code = clip[4 + i / 2] >> (i & 1 ? 4 : 0) & 15;
        double d = step[index] * (0.125 + (code >> 2 & 1) + (code >> 1 & 1) * 0.5 + (code & 1) * 0.25);
        v += code & 8 ? -d : d;
        index += up[code & 7];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        if (i > 100 && i < 900 && fabs(v) > loud) loud = fabs(v);
        if (i > 1700 && i < 2250 && fabs(v) > quiet) quiet = fabs(v);
    }
    printf("bell: %d bytes, peak %.0f, pause %.0f, end %.0f\n", BELL_BYTES, loud, quiet, v);
    if (dir)
    {
        char path[300];
        snprintf(path, sizeof(path), "%s/bell.bin", dir);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(clip, 1, sizeof(clip), f); fclose(f); }
    }
    OK(loud > 15000 && loud < 33000 && quiet < loud / 8);
}

// ---------------------------------------------------------------------------
// The other direction: reads a QR code from its modules alone. Tables here
// come from the standard's data capacity: check words for the whole symbol.
static uint8_t code[QR_BYTES];
static int side;
static uint8_t gf_exp[512], gf_log[256];

static bool on(int x, int y) { return code[y * side + x]; }

static bool reserved(int version, int x, int y)
{
    if (x == 6 || y == 6) return true;
    if ((x < 9 && y < 9) || (x >= side - 8 && y < 9) || (x < 9 && y >= side - 8)) return true;
    if (version >= 7 && ((x >= side - 11 && y < 6) || (y >= side - 11 && x < 6))) return true;
    if (version == 1) return false;
    // Alignment patterns are found in the picture: a dark dot in a light
    // ring in a dark ring, on the line of the ones next to the edge.
    int n = version / 7 + 2, last = side - 7, gap = n == 2 ? 0 : (last - 6 + (n - 1) - 1) / (n - 1);
    if (gap & 1) gap++;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
        {
            int cx = i ? last - (n - 1 - i) * gap : 6, cy = j ? last - (n - 1 - j) * gap : 6;
            if ((!i && !j) || (!i && j == n - 1) || (i == n - 1 && !j)) continue;
            if (abs(x - cx) <= 2 && abs(y - cy) <= 2)
            {
                int r = abs(x - cx) > abs(y - cy) ? abs(x - cx) : abs(y - cy);
                OK(on(x, y) == (r != 1));
                return true;
            }
        }
    return false;
}

static int read_back(char *out, int *level_out)
{
    const int version = (side - 17) / 4;
    static const struct { int total, l_check, l_blocks, m_check, m_blocks; } t[] = {{0},
        {26, 7, 1, 10, 1}, {44, 10, 1, 16, 1}, {70, 15, 1, 26, 1}, {100, 20, 1, 36, 2}, {134, 26, 1, 48, 2}, {172, 36, 2, 64, 4},
        {196, 40, 2, 72, 4}, {242, 48, 2, 88, 4}, {292, 60, 2, 110, 5}, {346, 72, 4, 130, 5}, {404, 80, 4, 150, 5}, {466, 96, 4, 176, 8},
        {532, 104, 4, 198, 9}, {581, 120, 4, 216, 9}, {655, 132, 6, 240, 10}, {733, 144, 6, 280, 10}, {815, 168, 6, 308, 11}};
    for (int i = 0; i < 7; i++)
        for (int j = 0; j < 7; j++)
        {
            bool want = i == 0 || j == 0 || i == 6 || j == 6 || (i > 1 && i < 5 && j > 1 && j < 5);
            OK(on(i, j) == want && on(side - 1 - i, j) == want && on(i, side - 1 - j) == want);
        }
    for (int i = 0; i < 8; i++) OK(!on(7, i) && !on(i, 7) && !on(side - 8, i) && !on(i, side - 8));
    for (int i = 8; i < side - 8; i++) OK(on(i, 6) == !(i & 1) && on(6, i) == !(i & 1));
    OK(on(8, side - 8));
    if (version >= 7)
    {
        int a = 0, b = 0;
        for (int i = 17; i >= 0; i--) { a = a * 2 + on(side - 11 + i % 3, i / 3); b = b * 2 + on(i / 3, side - 11 + i % 3); }
        OK(a == b && a >> 12 == version);
        for (int i = 17; i >= 12; i--) if (a >> i & 1) a ^= 0x1f25 << (i - 12);
        OK(!a);
    }
    // The format, both copies, high bit first.
    static const int fx[15] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8}, fy[15] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
    int f = 0, g = 0;
    for (int i = 0; i < 15; i++) f = f * 2 + on(fx[i], fy[i]);
    for (int i = 0; i < 7; i++) g = g * 2 + on(8, side - 1 - i);
    for (int i = 0; i < 8; i++) g = g * 2 + on(side - 8 + i, 8);
    OK(f == g);
    f ^= 0x5412;
    const int level = f >> 13, mask = f >> 10 & 7;
    for (int i = 14; i >= 10; i--) if (f >> i & 1) f ^= 0x537 << (i - 10);
    OK(!f && (level == 1 || level == 0));
    *level_out = level;
    // Words along the double columns.
    static uint8_t raw[900];
    memset(raw, 0, sizeof(raw));
    int bits = 0;
    bool up = true;
    for (int x = side - 1; x > 0; x -= 2, up = !up)
    {
        if (x == 6) x--;
        for (int k = 0; k < side; k++)
            for (int xx = x; xx > x - 2; xx--)
            {
                int y = up ? side - 1 - k : k, i = y, j = xx;
                if (reserved(version, xx, y)) continue;
                const bool flip = mask == 0 ? (i + j) % 2 == 0 : mask == 1 ? i % 2 == 0 : mask == 2 ? j % 3 == 0 : mask == 3 ? (i + j) % 3 == 0 :
                    mask == 4 ? (i / 2 + j / 3) % 2 == 0 : mask == 5 ? i * j % 2 + i * j % 3 == 0 : mask == 6 ? (i * j % 2 + i * j % 3) % 2 == 0 :
                    ((i + j) % 2 + i * j % 3) % 2 == 0;
                if (on(xx, y) ^ flip) raw[bits / 8] |= 0x80 >> bits % 8;
                bits++;
            }
    }
    OK(bits / 8 == t[version].total);
    // Blocks, each checked: all its syndromes are zero.
    const int check = level ? t[version].l_check : t[version].m_check, blocks = level ? t[version].l_blocks : t[version].m_blocks;
    const int data = t[version].total - check, small = data / blocks, ec = check / blocks, long_from = blocks - data % blocks;
    static uint8_t joined[900];
    int o = 0;
    for (int b = 0; b < blocks; b++)
    {
        uint8_t block[160];
        int n = 0;
        for (int i = 0; i < small; i++) block[n++] = raw[i * blocks + b];
        if (b >= long_from) block[n++] = raw[small * blocks + b - long_from];
        memcpy(joined + o, block, n);
        o += n;
        for (int i = 0; i < ec; i++) block[n++] = raw[data + i * blocks + b];
        for (int s = 0; s < ec; s++)
        {
            int v = 0;
            for (int i = 0; i < n; i++) v = (v ? gf_exp[gf_log[v] + s] : 0) ^ block[i];
            OK(!v);
        }
    }
    #define BITS(at, n) ({ int v_ = 0; for (int q = 0; q < (n); q++) v_ = v_ * 2 + (joined[((at) + q) / 8] >> (7 - ((at) + q) % 8) & 1); v_; })
    OK(BITS(0, 4) == 4);
    const int wide = version < 10 ? 8 : 16, len = BITS(4, wide);
    for (int i = 0; i < len; i++) out[i] = BITS(4 + wide + i * 8, 8);
    out[len] = 0;
    return len;
}

static void write_code(const char *dir, const char *name, const char *said)
{
    char path[300];
    snprintf(path, sizeof(path), "%s/%s.pbm", dir, name);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "P1\n%d %d\n", side + 8, side + 8);
    for (int y = -4; y < side + 4; y++)
    {
        for (int x = -4; x < side + 4; x++) fputs(x >= 0 && y >= 0 && x < side && y < side && on(x, y) ? "1 " : "0 ", f);
        fputc('\n', f);
    }
    fclose(f);
    snprintf(path, sizeof(path), "%s/%s.txt", dir, name);
    f = fopen(path, "wb");
    if (f) { fputs(said, f); fclose(f); }
}

static void qr(const char *dir)
{
    int v = 1;
    for (int i = 0; i < 255; i++) { gf_exp[i] = gf_exp[i + 255] = v; gf_log[v] = i; v = v * 2 ^ (v & 128 ? 0x11d : 0); }
    static char said[1000], back[1000];
    int level, size;
    // Every length from one letter to the last that fits.
    int first[QR_VERSIONS + 1] = {0};
    for (int n = 1; n <= QR_TEXT; n++)
    {
        for (int i = 0; i < n; i++) said[i] = ' ' + (i * 7 + n) % 95;
        said[n] = 0;
        memset(code, 7, sizeof(code));
        OK(qr_make(said, n, code, &size));
        side = size;
        for (int i = 0; i < side * side; i++) OK(code[i] < 2);
        for (int i = side * side; i < QR_BYTES; i++) OK(code[i] == 7);
        OK(read_back(back, &level) == n);
        IS(back, said);
        int version = (side - 17) / 4;
        if (!first[version]) first[version] = n;
        if (dir && (n == 1 || first[version] == n || n == QR_TEXT)) { char name[32]; snprintf(name, sizeof(name), "ascii-%03d", n); write_code(dir, name, said); }
    }
    // Capacity of byte mode at level L from the standard's table.
    static const int most[] = {0, 17, 32, 53, 78, 106, 134, 154, 192, 230, 271, 321, 367, 425, 458, 520, 586, 644};
    for (int i = 2; i <= QR_VERSIONS; i++) OK(first[i] == most[i - 1] + 1);
    OK(!qr_make(said, QR_TEXT + 1, code, &size) && !qr_make(said, 0, code, &size) && !qr_make(NULL, 5, code, &size));
    // Korean: 10 to 200 letters with spaces, and 200 syllables without.
    static const char song[] = "노래를 들으며 쓴 메모를 휴대폰으로 보낸다. 여름 끝의 버스에서 창문을 열면 바람이 먼저 탄다. ";
    static const char tight[] = "가나다라마바사아자차카타파하거너더러머버서어저처커터퍼허고노도로모보소오조초코토포호";
    for (int letters = 10; letters <= 200; letters += 10)
        for (int kind = 0; kind < 2; kind++)
        {
            const char *from = kind ? tight : song, *p = from;
            size_t n = 0;
            for (int i = 0; i < letters; i++)
            {
                if (!*p) p = from;
                int k = (uint8_t)*p < 0x80 ? 1 : 3;
                memcpy(said + n, p, k);
                n += k; p += k;
            }
            said[n] = 0;
            OK(qr_make(said, n, code, &size));
            side = size;
            OK(read_back(back, &level) == (int)n);
            IS(back, said);
            if (dir) { char name[32]; snprintf(name, sizeof(name), "ko-%s-%03d", kind ? "tight" : "song", letters); write_code(dir, name, said); }
            if (letters == 200) printf("qr: 200 letters %s: %zu bytes, %d modules, level %s\n", kind ? "tight" : "with spaces", n, side, level ? "L" : "M");
        }
}

int main(int argc, char **argv)
{
    calculator();
    dates();
    lists();
    bell(argc > 1 ? argv[1] : NULL);
    qr(argc > 1 ? argv[1] : NULL);
    printf("desk PASS: %d checks\n", checks);
    return 0;
}
#else
// ---------------------------------------------------------------------------
// The same file built with -DDESK_CLOCK: timer, stopwatch and alarm against a
// player, a processor counter and a time of day made of three variables.
#include "../arm9/source/studio/desk_time.twl.c"

static uint64_t run_ms = 1;             // real time since the start
static uint32_t stalled;                // processor time the counter missed
static time_t day0;                     // the time of day at run_ms = 0, 0 = not set
static int volume = 0, gain_now, bells, saves, toasts, queue_len, playing, played = -1, mode = MODE_BROWSER, shown, drawer, out;
static bool ready = true, fits = true;
static char queue[4][64];
static alarm_t on_card;
static bool card_has;

uint32_t test_timing;
static void counter(void) { test_timing = (uint32_t)((unsigned __int128)(run_ms - stalled) * BUS_CLOCK / 1000); }
time_t __wrap_time(time_t *t) { time_t v = day0 ? day0 + run_ms / 1000 : (time_t)-1; if (t) *t = v; return v; }
void clock_now(int *y, int *mo, int *d, int *h, int *mi, int *s)
{
    time_t t = day0 ? day0 + run_ms / 1000 : 946684800;
    struct tm *tm = gmtime(&t);
    *y = tm->tm_year + 1900; *mo = tm->tm_mon + 1; *d = tm->tm_mday; *h = tm->tm_hour; *mi = tm->tm_min; *s = tm->tm_sec;
}
uint32_t clock_minutes(void) { return day0 ? (uint32_t)((day0 + run_ms / 1000 - 946684800) / 60) : 0; }
uint32_t ms(void) { return (uint32_t)run_ms; }
void audio_set_gain(uint16_t g) { gain_now = g; }
void app_model(app_model_t *m, bool all) { memset(m, 0, sizeof(*m)); m->vol_db = volume; }
void app_do(action_t a, int arg)
{
    if (a == ACT_PLAY_PAUSE) playing = playing ? 0 : queue_len > 0;
    if (a == ACT_VOLUME_SET) { volume = arg; gain_now = gain(arg); }
}
app_mode_t app_mode(void) { return mode; }
bool player_playing(void) { return playing; }
bool player_loading(void) { return false; }
bool player_background_ready(void) { return ready; }
int player_queue_len(void) { return queue_len; }
bool player_queue_song(int i, song_t *s, char path[512])
{
    if (i >= queue_len) return false;
    sprintf(path, "sd:/%s", queue[i]);
    return true;
}
void player_play_queue(int i) { played = i; playing = 1; }
bool play_song(const note_t *n)
{
    if (!strstr(n->song, "here")) return false;
    strcpy(queue[queue_len], n->song);
    player_play_queue(queue_len++);
    return true;
}
const char *card(void) { return "sd:/"; }
bool store_save(const char *path, const void *data, size_t n) { if (!fits) return false; on_card = *(const alarm_t *)data; card_has = true; saves++; return true; }
size_t store_load(const char *path, void *data, size_t cap, bool old) { if (!card_has) return 0; *(alarm_t *)data = on_card; return cap; }
bool studio_active(void) { return drawer; }
bool desk_shown(void) { return shown; }
void leave_drawer(void) { out++; drawer = shown = 0; }
void toast(const char *t) { toasts++; }
void ui_test_effect(const uint8_t *data, unsigned words, unsigned vol) { bells++; }
bool language_en;
// Pictures are not looked at here.
#define NOTHING(r, f, a) r f a { return (r)0; }
const app_model_t *now(void) { static app_model_t m; return &m; }
const theme_t *kit_theme(void) { static theme_t t; return &t; }
const uint16_t *desk_day_inks(void) { static uint16_t c[2]; return c; }
const sprite_t desk_bell;
void note_begin(note_t *n, int kind) { memset(n, 0, sizeof(*n)); strcpy(n->song, "Music/here.mp3"); }
NOTHING(void, app_tap, (void)) NOTHING(void, title, (const char *t)) NOTHING(void, action, (const char *t))
NOTHING(void, btn, (int id, int x, int y, int w, int h, bool on, const char *t)) NOTHING(int, focus, (void)) NOTHING(bool, pressed, (int id))
NOTHING(void, set_focus, (int id)) NOTHING(void, redraw_all, (void)) NOTHING(bool, part, (int s, uint32_t k)) NOTHING(void, tool_go, (int t))
NOTHING(void, label, (int s, int x, int y, int w, const char *t, uint16_t c, int a)) NOTHING(void, panel, (int s, int x, int y, int w, int h))
NOTHING(void, label16, (int s, int x, int y, int w, const char *t, uint16_t c, int a)) NOTHING(uint16_t, heading_ink, (void))
NOTHING(void, fill, (int s, int x, int y, int w, int h, uint16_t c)) NOTHING(void, rect, (int s, int x, int y, int w, int h, uint16_t c))
NOTHING(void, rrect, (int s, int x, int y, int w, int h, uint16_t c)) NOTHING(uint32_t, hs, (uint32_t h, const char *s))
NOTHING(uint32_t, hi, (uint32_t h, uint32_t v)) NOTHING(void, icon_draw, (int s, int i, int x, int y, uint16_t c))
NOTHING(void, sprite_draw, (int s, const sprite_t *p, int x, int y, uint16_t c)) NOTHING(void, desk_head, (const char *l, const char *r))
NOTHING(void, desk_window, (int x, int y, int w, int h)) NOTHING(uint16_t, desk_ghost, (void)) NOTHING(int, seg_width, (const seg_t *f, const char *t))
NOTHING(void, seg_update, (const seg_t *f, int x, int y, const char *t, uint16_t ink, char was[12], bool all))
NOTHING(void, clip_text, (char *o, size_t n, const char *t))

static int asked;                       // times desk_tick() wanted the desk on screen
static void pass(uint32_t t)            // the main loop for t ms, desk_tick() once a second
{
    for (const uint64_t end = run_ms + t; run_ms < end; )
    {
        run_ms += 17;
        counter();
        if (shown) desk_beat();
        if (run_ms / 1000 != (run_ms - 17) / 1000 && desk_tick()) { asked++; drawer = shown = 1; }
    }
}
static void clock_at(int d, int h, int mi, int s)     // December 2026
{
    struct tm t = {.tm_year = 126, .tm_mon = 11, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s};
    day0 = timegm(&t) - run_ms / 1000;
}

int main(void)
{
    for (int db = -45; db < 3; db++) OK(gain(db) == (db < -40 ? 0 : db > 0 ? 32768 : lrintf(32768.0f * powf(10.0f, db / 20.0f))));

    // The stopwatch over a day: no drift against the real time, clock not set.
    watch_event(W_START);
    const uint64_t from = run_ms;
    pass(24 * 3600000);
    OK(llabs((long long)(run_ms - from) - watch_now(desk_ms())) <= 1);
    watch_event(W_LAP); watch_event(W_START);
    const uint32_t stood = watch_now(desk_ms());
    pass(5000);
    OK(watch_now(desk_ms()) == stood && watch.laps == 1 && watch.lap[0] <= stood);
    watch_event(W_LAP);
    OK(!watch.laps && !watch_now(desk_ms()));

    // A timer goes on with the drawer closed and rings within a second.
    timer_set(180);
    timer_event(T_START);
    uint64_t start = run_ms;
    pass(60000);
    OK(timer.on && llabs((long long)timer_left(desk_ms()) - 120000) < 20);
    timer_event(T_START); pass(30000);
    OK(!timer.on && llabs((long long)timer_left(desk_ms()) - 120000) < 20);
    timer_event(T_START);
    pass(119000);
    OK(!asked && !bells && desk_beat() == false);
    pass(2100);
    OK(asked == 1 && bells >= 1 && ringing.kind == TIMER_END && ringing.came && !timer.on && timer.left == 180000 && run_ms - start < 213000);
    ring_event(B_THIRD);
    OK(!desk_ringing() && out == 1);
    // Nobody there: quiet after a minute, one bell a second.
    timer_set(1); timer_event(T_START); bells = 0;
    pass(90000);
    OK(!desk_ringing() && bells > 55 && bells < 70);
    // Another page of the drawer: a word and eight seconds.
    drawer = 1; shown = 0; asked = toasts = bells = 0;
    timer_event(T_START); pass(30000);
    OK(!asked && toasts == 1 && bells >= 7 && bells <= 10 && !desk_ringing());
    drawer = 0; mode = MODE_MOVIE; bells = 0; toasts = 0;
    timer_event(T_START); pass(30000);
    OK(!asked && !toasts && bells >= 7 && bells <= 10);
    mode = MODE_BROWSER;
    timer_set(3600); timer_event(T_START); timer_count(T_MIN); timer_count(T_SEC + 1);
    OK(llabs((long long)timer_left(desk_ms()) - 3541000) < 20);
    timer_set(0); timer_event(T_START); OK(!timer.on);
    timer_set(TIMER_MOST + 5); OK(timer.set == TIMER_MOST);

    // Alarm: without a clock it never rings.
    wake.on = true; asked = bells = 0;
    pass(100000);
    OK(!asked);
    // Weekdays at 7:30; 23 December 2026 is a Wednesday.
    clock_at(23, 7, 28, 0); pass(1000);
    OK(alarm_wait() == 2);
    pass(110000); OK(!asked);
    pass(12000); OK(asked == 1 && ringing.kind == ALARM && !ringing.music && bells);
    ring_event(B_FIRST);                                        // five more minutes
    OK(!desk_ringing() && out && nap_until);
    asked = 0; pass(299000); OK(!asked);
    pass(2500); OK(asked == 1 && ringing.kind == ALARM);
    ring_event(B_THIRD); asked = 0;
    pass(3600000); OK(!asked);
    OK(alarm_wait() == 24 * 60 - 66 || alarm_wait() == 24 * 60 - 65);
    clock_at(26, 7, 29, 50); pass(30000); OK(!asked);           // Saturday
    clock_at(27, 7, 29, 50); pass(30000); OK(!asked);           // Sunday
    clock_at(28, 7, 29, 50); pass(30000); OK(asked == 1);       // Monday
    // Left alone it rests and comes back three times, then gives up.
    asked = 0; pass(40 * 60000); OK(asked == 3 && !desk_ringing());
    // The program stood still across the minute.
    clock_at(29, 7, 27, 0); pass(2000); asked = 0;
    run_ms += 6 * 60000; pass(2000); OK(asked == 1); ring_stop();
    // The clock was set by hours: nothing old rings.
    clock_at(30, 6, 0, 0); pass(2000); asked = 0;
    clock_at(30, 9, 0, 0); pass(120000); OK(!asked);
    // Changing it to this very minute means tomorrow.
    clock_at(30, 12, 0, 5); pass(2000);
    wake.hour = 12; wake.minute = 0; alarm_changed(); pass(30000); OK(!asked);
    OK(alarm_wait() == 1440);
    // Once only.
    wake.days = 0; wake.minute = 2; alarm_changed();
    pass(120000); OK(asked == 1 && !wake.on);
    ring_stop(); pass(3000); OK(saves && !on_card.on && !alarm_dirty);
    wake.on = true; wake.days = 127;

    // With music: fades in over 30 s, never louder than the volume allows,
    // and never silent because the volume was down.
    static const int volumes[] = {0, -6, -20, -41};
    for (int k = 0; k < 4; k++)
    {
        const int most = volumes[k] < SOFT ? SOFT : volumes[k];
        volume = volumes[k]; queue_len = 1; strcpy(queue[0], "Music/a.mp3"); playing = 0;
        wake.sound = RING_QUEUE; wake.hour = 13; wake.minute = 0; alarm_changed();
        clock_at(23, 12, 59, 50); pass(9000); asked = bells = 0;
        pass(4000);
        OK(asked == 1 && playing && ringing.music && !bells && gain_now >= gain(-40) && gain_now < gain(-30));
        int last = gain_now;
        for (int i = 0; i < 40; i++) { pass(1000); OK(gain_now >= last && gain_now <= gain(most)); last = gain_now; }
        OK(gain_now == gain(most));
        if (k == 3) { ring_event(B_SECOND); OK(playing && volume == SOFT && gain_now == gain(SOFT)); }
        else if (k == 2) { volume = -19; gain_now = gain(-19); pass(1500); OK(!desk_ringing() && playing && gain_now == gain(-19)); }
        else { ring_event(B_THIRD); OK(!playing && gain_now == gain(volume) && volume == volumes[k]); }
        OK(!desk_ringing());
    }
    // A chosen song: from the queue if it is there, else put into it, else the queue, else the bell.
    volume = 0; wake.sound = RING_SONG;
    #define MORNING() (clock_at(23, 12, 59, 50), alarm_changed(), pass(9000), bells = asked = 0, playing = 0, played = -1, pass(4000))
    strcpy(wake.song, "Music/here.mp3"); queue_len = 1;
    MORNING(); OK(playing && queue_len == 2 && played == 1); ring_stop();
    MORNING(); OK(playing && queue_len == 2 && played == 1); ring_stop();
    strcpy(wake.song, "Music/gone.mp3");
    MORNING(); OK(playing && queue_len == 2 && played == -1 && ringing.music); ring_stop();
    queue_len = 0;
    MORNING(); OK(!playing && bells && !ringing.music && gain_now == gain(0)); ring_stop();
    // Stopping the music with the player's own keys ends the ringing.
    queue_len = 1; wake.sound = RING_QUEUE;
    MORNING(); pass(8000); playing = 0; pass(2000); OK(!desk_ringing() && !nap_until);

    // The counter stood still for ten minutes (it turns over every 128 s):
    // the time of day puts it right.
    clock_at(23, 15, 0, 0); pass(3000);
    timer_set(1200); timer_event(T_START); pass(60000);
    run_ms += 600000; stalled += 600000; pass(5000);
    OK(llabs((long long)timer_left(desk_ms()) - 535000) < 2500);
    timer_set(5);

    // A full card: it stays unsaved and is tried again. Damaged settings are not used.
    fits = false; alarm_changed(); OK(!alarm_store() && alarm_dirty);
    fits = true; OK(alarm_store() && !alarm_dirty);
    alarm_read = false; on_card.hour = 77; wake.hour = 9; alarm_load(); OK(wake.hour == 9);
    alarm_read = false; on_card.hour = 6; on_card.version = 1; alarm_load(); OK(wake.hour == 6);
    printf("desk clock PASS: %u checks\n", checks);
    return 0;
}
#endif
