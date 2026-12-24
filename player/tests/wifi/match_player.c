// The player and the drawer around match_card.twl.c for client.c: the real
// records of the card, a song that never ends and a clock.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "catalog.h"
#include "player.h"
#include "studio/shell.h"

bool language_en;
const char *card(void) { return "card/"; }
void pump(void) {}
void *big_alloc(size_t n) { return malloc(n); }
uint32_t cpuGetTiming(void) { return (uint32_t)clock(); }
bool player_background_ready(void) { return true; }
int catalog_count(void) { return 0; }
const char *catalog_path(int i) { (void)i; return ""; }
const char *catalog_field(int i, catalog_order_t field) { (void)i; (void)field; return ""; }
bool play_song(const note_t *n) { (void)n; return false; }
void toast(const char *text) { (void)text; }
bool studio_active(void) { return false; }
bool pc_transferring(void) { return false; }

void clock_now(int *y, int *m, int *d, int *h, int *min, int *s)
{
    time_t now = time(NULL);
    struct tm t = *localtime(&now);
    *y = t.tm_year + 1900; *m = t.tm_mon + 1; *d = t.tm_mday; *h = t.tm_hour; *min = t.tm_min; *s = t.tm_sec;
}
uint32_t clock_minutes(void)
{
    int y, mo, d, h, mi, s;
    clock_now(&y, &mo, &d, &h, &mi, &s);
    return notes_minutes(y, mo, d, h, mi);
}
void clip_text(char *out, size_t size, const char *text) { snprintf(out, size, "%s", text); }
bool file_there(const char *path)
{
    char full[600];
    struct stat st;
    snprintf(full, sizeof(full), "%s%s", card(), path);
    return !stat(full, &st) && S_ISREG(st.st_mode);
}
void player_now(now_playing_t *np)
{
    memset(np, 0, sizeof(*np));
    np->valid = true;
    np->state = PS_PLAYING;
    np->path = "sd:/music/Now/now.mp3";
    np->pos_ms = 83000;
    np->len_ms = 248500;
    strcpy(np->info.tags.title, "바다의 노래");
    strcpy(np->info.tags.artist, "DSi 테스트");
}
