// The desk without a screen: dates, the lines of Todo.txt and Days.txt, the
// calculator and the bell. No console headers, so the PC tests run this file.
#ifndef DESK_CORE_H
#define DESK_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- Dates, as days since 2000-01-01. Good for 1900 to 2199.
enum { NO_DAY = INT32_MIN };
int32_t desk_day(int y, int m, int d);          // NO_DAY for a date that does not exist
void desk_date(int32_t day, int *y, int *m, int *d);
int desk_weekday(int32_t day);                  // 0 = Sunday
int desk_month_days(int y, int m);
// Korean public holidays that follow the solar calendar, and the day off in
// their place after a weekend. NULL = none. New year, Chuseok and Buddha's
// birthday follow the moon and are not known here.
const char *desk_holiday(int y, int m, int d, bool english);

// ---- A list kept as the text itself: a line is only touched when its own
// entry changes. Whatever else somebody writes into the file stays.
enum { LIST_MAX = 200, LIST_BYTES = 65000 };
enum { LIST_TODO, LIST_DAYS };
typedef struct {
    char *text;
    size_t len, cap;
    int kind, count;
    uint16_t at[LIST_MAX];      // where the line of each entry starts
    int32_t today;              // for dates without a year
} lines_t;
typedef struct {
    const char *text;           // not terminated
    int len;
    int32_t day;                // NO_DAY = none; a yearly day: the next one
    bool done, yearly;
} line_entry_t;
// buffer: cap bytes for the text and its zero, filled with len bytes.
void lines_open(lines_t *l, char *buffer, size_t cap, size_t len, int kind, int32_t today);
bool lines_get(const lines_t *l, int i, line_entry_t *out);
bool lines_done(lines_t *l, int i, bool done);
// A date at the start of text wins over day. False: empty, or no room.
bool lines_set(lines_t *l, int i, const char *text, int32_t day, bool yearly);
bool lines_add(lines_t *l, const char *text, int32_t day, bool yearly);
bool lines_remove(lines_t *l, int i);
// "D-2", "D-Day", "D+100"
void desk_until(int32_t day, int32_t today, char *out, size_t size);

// ---- Calculator. Decimal digits, 20 inside and 12 shown.
enum { NUM_DIGITS = 20, CALC_DIGITS = 12, CALC_TAPE = 24 };
typedef struct { bool neg; int16_t exp; uint8_t d[NUM_DIGITS]; } num_t;     // 0.d0d1d2.. x 10^exp
enum { CALC_OK, CALC_ZERO, CALC_FULL };     // divided by zero, too large
typedef struct {
    num_t x, left, memory, again;
    char typed[CALC_DIGITS + 4];
    char op, again_op, last;    // last: the key before
    bool typing, given;         // given: a right side was entered
    uint8_t error;
    uint16_t lines;             // entries written since the start
    struct { char sum[52], result[20]; } tape[CALC_TAPE];
} calc_t;
// 0-9 . + - * / = %   C clear   B one digit back   N sign   R memory (twice:
// empty it)   P M+   Q M-
void calc_key(calc_t *c, char key);
// Plain: "-0.5", without separators. "E" after an error.
void calc_text(const calc_t *c, char out[20]);
void num_text(const num_t *n, char out[20]);    // "E" if it does not fit
// Commas between the thousands.
void calc_group(const char *plain, char *out, size_t size);

// ---- A timer's bell: two short beeps in the sound chip's ADPCM.
enum { BELL_BYTES = 2000 };
void bell_make(uint8_t out[BELL_BYTES]);

#endif
