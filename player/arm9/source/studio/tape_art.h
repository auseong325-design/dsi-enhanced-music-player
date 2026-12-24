// The mixtape as a thing: a cassette, a written disc, their spines.
#ifndef STUDIO_TAPE_ART_H
#define STUDIO_TAPE_ART_H
#include <stdbool.h>
#include <stdint.h>

enum { CASSETTE_W = 216, CASSETTE_H = 127 };

typedef struct {
    int kind, color, side;
    const char *title, *date;
    unsigned wound;             // 0..256: how much of this side has run
    unsigned turn;              // of the reels, 0..95
} tape_look_t;

// Upper left corner. all = false: only the reels.
void tape_draw(int s, int x, int y, const tape_look_t *k, bool all);
// Writing with a felt pen, a little uneven: 16 px letters, 12 if they do not
// fit. Returns the width.
int pen_room(const char *text, int w);
int pen_text(int s, int x, int y, int w, const char *text, uint16_t ink, uint16_t paper);
// The back of its case on a shelf, 18 px high.
void tape_spine(int s, int x, int y, int w, const tape_look_t *k);
// A song's colour on the bar and in the list.
uint16_t tape_song_color(int i);
#endif
