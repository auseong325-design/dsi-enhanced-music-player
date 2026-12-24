// What the player counts by itself (heard_now.h): off until it is turned on,
// 30 seconds of a song, a new name once the history of the old one was
// deleted, and songs that wait while a PC has the cartridge or the card
// refuses. In an empty working directory.
#include <assert.h>
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "catalog.h"
#include "heard_now.h"
#include "pc_sound.h"
#include "studio/shell.h"

uint32_t test_timing;           // nds_mock/nds.h
static bool ready = true, shut;
bool pico_usb_shut(void) { return shut; }
bool pico_usb_speaker(void) { return shut; }
bool language_en;
const char *card(void) { return ""; }
void pump(void) {}
void *big_alloc(size_t n) { return malloc(n); }
bool player_background_ready(void) { return ready; }
int catalog_count(void) { return 0; }
const char *catalog_path(int i) { (void)i; return ""; }
const char *catalog_field(int i, catalog_order_t field) { (void)i; (void)field; return ""; }
bool play_song(const note_t *n) { (void)n; return false; }
void toast(const char *text) { (void)text; }
bool studio_active(void) { return false; }
void clock_now(int *y, int *m, int *d, int *h, int *min, int *s) { *y = 2026; *m = 12; *d = 23; *h = 21; *min = 14; *s = 0; }
uint32_t clock_minutes(void) { return notes_minutes(2026, 12, 23, 21, 14); }
void clip_text(char *out, size_t size, const char *text) { snprintf(out, size, "%s", text); }
bool file_there(const char *path) { (void)path; return false; }

static void play(const char *path, const char *title, int seconds)
{
    static now_playing_t np;
    memset(&np, 0, sizeof(np));
    np.valid = true;
    np.state = PS_PLAYING;
    np.path = path;
    np.len_ms = 200000;
    strcpy(np.info.tags.title, title);
    for (int i = 0; i <= seconds; i++, test_timing += BUS_CLOCK) { np.pos_ms = i * 1000; heard_observe(&np); }
}

static heard_month_t m;
static int month(void) { return heard_load("", &m, 2026, 12, NULL) == HEARD_OK ? m.count : -1; }

int main(void)
{
    assert(!mkdir("_dsimusic", 0777));
    play("sd:/Music/a.mp3", "A", 60);
    assert(!heard_on() && month() == -1);
    assert(heard_set(true) && heard_on());
    const uint32_t old = heard_me();
    play("sd:/Music/a.mp3", "A", 20);
    assert(month() == -1);
    play("sd:/Music/a.mp3", "A", 40);
    assert(month() == 1 && m.row[0].me == old && m.row[0].count == 1 && !strcmp(heard_str(&m, m.row[0].path), "Music/a.mp3"));

    // Its name comes back marked, with rows of another side.
    const heard_song_t s = {.path = "Music/b.mp3", .title = "B", .artist = "", .len = 100};
    heard_add(&m, 7, &s, clock_minutes());
    heard_forget(&m, old);
    test_timing += 5;             // the new name comes from the clocks
    assert(m.count == 1 && heard_save("", &m, NULL));
    ready = false;
    play("sd:/Music/a.mp3", "A", 40);
    play("sd:/Music/c.mp3", "C", 40);
    assert(month() == 1);
    ready = true;
    play("sd:/Music/a.mp3", "A", 40);
    const uint32_t now = heard_me();
    assert(now && now != old && month() == 3 && heard_gone(&m, old) && !heard_gone(&m, now));
    assert(m.row[0].me == 7 && m.row[1].me == now && m.row[1].count == 2 && m.row[2].me == now && m.row[2].count == 1);
    heard_switch_t w;
    assert(heard_switch_load("", &w) && w.on && w.me == now);
    play("sd:/Music/c.mp3", "C", 40);
    assert(heard_me() == now && month() == 3 && m.row[2].count == 2);

    // A whole evening from the PC, and nothing touches the cartridge.
    static char path[64], title[32];
    shut = true;
    for (int i = 0; i < 90; i++)
    {
        snprintf(path, sizeof(path), "pc:/Artist - Song %d", i % 30);
        snprintf(title, sizeof(title), "Song %d", i % 30);
        play(path, title, 31);
    }
    assert(month() == 3 && !heard_flush() && m.count == 3);
    // A card that refuses keeps them waiting, and is not asked every second.
    shut = false;
    assert(!rename("_dsimusic", "away"));
    assert(!heard_flush());
    assert(!rename("away", "_dsimusic"));
    play("sd:/Music/a.mp3", "A", 10);
    assert(month() == 3);
    play("sd:/Music/a.mp3", "A", 100);
    assert(month() == 33);
    int songs = 0;
    for (int i = 0; i < m.count; i++)
        if (!strncmp(heard_str(&m, m.row[i].title), "Song ", 5)) { songs++; assert(m.row[i].count == 3 && !*heard_str(&m, m.row[i].path)); }
    assert(songs == 30 && heard_flush());
    // Turned off, what waits is dropped.
    shut = true;
    play("pc:/Artist - Last", "Last", 31);
    shut = false;
    assert(heard_set(false) && heard_flush() && heard_set(true) && heard_flush() && month() == 33);
    puts("counting: off at first, 30 seconds count, a deleted name is not used again, 90 songs of a PC wait for the cartridge");
    return 0;
}
