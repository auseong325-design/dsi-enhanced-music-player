// 3D cover flow for the file browser: the entries of the current folder as
// album covers, the one under the cursor facing the viewer, the others
// turned towards it on both sides, with a fading floor reflection. Drawn by
// the DS 3D engine on the bottom screen (main engine BG0) in front of the
// UI bitmap (BG2), which supplies the stage background and the text.
//
// 64x64 textures are reduced from the same 96x96 previews used by the top screen.
#ifndef FLOW_H__
#define FLOW_H__

#include <stdbool.h>
#include <stdint.h>

#include "browser.h"

#define FLOW_NO_DRAG (-0x40000000)

// After the video setup (main engine on the bottom screen, MODE_5_3D).
void flow_init(void);
// Placeholder covers (64x64 BGR555) for entries without art, the frame
// colour drawn around every cover, the brightness of the side covers
// (0..31) and the opacity of the gloss on the covers (0 = none, 1..31).
void flow_set_style(const uint16_t *note, const uint16_t *folder, uint16_t frame, int side_shade,
                    int gloss);
// The toys used the 3D circuit and its picture memory: everything of the
// covers again, in the style set last.
void flow_restore(void);
// Shows or hides the 3D layer.
void flow_show(bool on);
// Per frame while shown: moves toward the cursor and draws when anything
// changed. Returns true while moving.
bool flow_frame(const browser_t *br);
// The pictures may have changed: all covers again.
void flow_forget(void);
// Stylus drag: pos in 1/256 entries; FLOW_NO_DRAG ends the drag.
void flow_drag(int pos256);
int flow_pos(void);
// Entry under a touch, or -1.
int flow_hit(const browser_t *br, int px, int py);
// One idle task at a time, in the pieces of media_enough(). In economy mode only load the selected entry.
void flow_work(const browser_t *br, bool neighbors);
bool flow_moving(void);

#endif // FLOW_H__
