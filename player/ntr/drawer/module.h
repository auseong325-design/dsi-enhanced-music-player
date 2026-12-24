// Between the player and the two files of the drawer (drawer.mk): plain data
// and the functions the files begin with. drawer.bin: all pages, in memory
// while the drawer is open. note.bin: finds the notes that are stuck to songs
// and draws one of them, in memory only for that.
#ifndef NTR_DRAWER_MODULE_H
#define NTR_DRAWER_MODULE_H
#include <stdbool.h>
#include <stdint.h>

// What a closed drawer leaves with the player.
typedef struct {
    uint64_t room[40];          // the state of timer, stopwatch and alarm (clock.c)
    bool kept, due;             // room is filled; something ends left_ms after the drawer closed
    bool alarm;
    uint8_t days;               // bit 0 = Sunday, 0 = once
    uint16_t minute;            // of the day
    uint32_t left_ms;
} host_away_t;

// Notes on songs, the newest first.
typedef struct {
    uint32_t song, tag, at;     // notes.h
    uint16_t name;              // offset in names
    uint8_t color;
} drawer_pin_t;
typedef struct {
    int count;
    uint8_t show;               // 0 = open for a while, 1 = in the corner, 2 = hidden
    const char *names;          // "2026-12/1223-2114.txt", in the same piece of memory
    drawer_pin_t pin[];
} drawer_pins_t;
enum { DRAWER_PINS = 512 };

enum { DRAWER_DRAW = 1, DRAWER_BUSY = 2, DRAWER_DONE = 4 };
enum { DRAWER_PAGE_HOME = 0, DRAWER_PAGE_STICKY = 2, DRAWER_PAGE_DESK = 11 };       // studio.h
typedef struct {
    bool (*open)(int page, const char *arg);
    // Timers go on where clock_leave() left them. True: something rings, the desk is open.
    bool (*come)(const host_away_t *away, uint32_t away_ms, bool alarm_due);
    bool (*close)(bool anyway);         // false: a page could not be saved and stays
    void (*input)(uint32_t down, uint32_t held, uint32_t up, uint32_t rep);
    int (*tick)(void);                  // DRAWER_*
    void (*draw)(int rows[4]);          // first and last row of the upper, then of the lower screen
    void (*rest)(void);
    void (*say)(const char *text);
    void (*leave)(host_away_t *away);   // after close()
    drawer_pins_t *(*pins)(void);       // from malloc, NULL: not known
} drawer_ops_t;

enum { NOTE_TILES = 124, NOTE_PIECES = 5 };
typedef struct {
    bool (*scan)(void);                 // one more month; false: all are read
    drawer_pins_t *(*pins)(void);
    void (*alarm)(host_away_t *away);
    // Tiles of 256 colours: the note in five pieces, then the small one (32 x 32).
    bool (*draw)(const char *name, int color, uint16_t *tiles, uint16_t *colors);
    void (*done)(void);
} note_ops_t;
#endif
