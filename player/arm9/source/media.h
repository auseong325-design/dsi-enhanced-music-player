// What the UIs show about music, loaded in the background: the playing
// track's cover art and lyrics, and a preview (tags and art) of the file
// browser entry under the cursor. Slow work (SD reads, JPEG/PNG decoding) runs
// only while the audio buffer is healthy, in pieces of a few milliseconds
// between two frames, and gives way to new input.
#ifndef MEDIA_H__
#define MEDIA_H__

#include <stdbool.h>
#include <stdint.h>

#include "app.h"
#include "decoder.h"
#include "lyrics.h"

#define MEDIA_ART_MAX 128

// Now playing
extern uint16_t media_np_art[MEDIA_ART_MAX * MEDIA_ART_MAX];
extern bool media_np_ok;                // media_np_art holds the track's art
extern char media_np_key[512];          // Track the art belongs to
// Preview of the browser entry under the cursor
extern uint16_t media_pv_art[MEDIA_ART_MAX * MEDIA_ART_MAX];
extern bool media_pv_ok;
extern int media_pv_index;              // Entry the preview belongs to
extern bool media_pv_loaded;            // media_pv_info is valid
extern track_info_t media_pv_info;
// Lyrics of the playing track
extern lyrics_t media_lyr;
extern bool media_lyr_ok, media_lyr_pending;
extern char media_lyr_key[512];

void media_init(void);
// Art size (box x box, at most MEDIA_ART_MAX) and the colour around art
// that is not square. Forgets the decoded art.
void media_set_art(int box, uint16_t bg);
void media_art_changed(void);           // look for all pictures again
int media_art_box(void);
uint16_t media_art_background(void);
// Once per UI redraw with hold: notes what has changed, before the drawing.
// Without hold it reads on for one piece: after the drawing, and only while
// nothing is touched or moves.
// True while a picture needs more of them.
bool media_update(const app_model_t *m, bool hold);
// The piece is over: its time is up, or something was pressed since the last
// look at the buttons. For cover_fetch().
bool media_enough(void);
bool media_can_slow(const app_model_t *m);
// Refills the audio buffer if it runs low.
void media_pump_audio(void);

#endif // MEDIA_H__
